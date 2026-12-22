using System.Diagnostics;
using System.Text;
using System.Text.Json;

namespace Funke.ScriptCompiler;

// What dotnet build would hand csc, captured once from MSBuild (targets run, compiler skipped) and reused
// for every edit until a project file changes or .cs files are added/removed.
sealed class ProjectEvaluation
{
    public const string ProjectFilesChanged = "project files changed";
    public const string SourcesAddedOrRemoved = "source files added or removed";

    // Exactly as FunkeProjectScaffold.cpp writes them.
    const string k_TemplateGlob = "<Compile Include=\"Assets\\**\\*.cs\" />";
    const string k_TemplateNoDefaultItems = "<EnableDefaultCompileItems>false</EnableDefaultCompileItems>";

    static readonly string[] s_SkippedDirectories = ["bin", "bin-int", "obj", "build", "builds", "out", ".git", ".vs", ".idea", ".funke", "node_modules"];

    public required string ProjectDirectory { get; init; }
    public required string TargetPath { get; init; }
    public required string RoslynDirectory { get; init; }
    public required IReadOnlyList<string> CscArguments { get; init; }
    public required IReadOnlyList<(string Source, string Destination)> CopyLocal { get; init; }
    public required Dictionary<string, DateTime> ProjectFiles { get; init; }
    public required HashSet<string> SourceFiles { get; init; }
    public string BuildDiagnostics { get; init; } = "";

    public static ProjectEvaluation Run(string projectPath, CompileRequest request, bool fullBuild = false)
    {
        string projectDirectory = Path.GetDirectoryName(projectPath)!;
        // Snapshot before MSBuild runs so an edit made during evaluation still marks it stale.
        var projectFiles = SnapshotProjectFiles(projectDirectory);
        var sourceFiles = DiscoverSourceFiles(projectDirectory);

        var start = new ProcessStartInfo(request.Dotnet)
        {
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            UseShellExecute = false,
            CreateNoWindow = true,
            WorkingDirectory = projectDirectory,
            StandardOutputEncoding = Encoding.UTF8,
        };
        foreach (string arg in new[]
        {
            "msbuild", projectPath, "-restore", "-nologo", "-v:q", fullBuild ? "-t:Build" : "-t:Compile",
            "-p:Configuration=" + request.Configuration,
            // Run every target up to csc and report its arguments; NonExistentFile defeats CoreCompile's up-to-date check.
            "-p:ProvideCommandLineArgs=true",
            "-p:SkipCompilerExecution=" + (fullBuild ? "false" : "true"),
            @"-p:NonExistentFile=__NonExistentSubDir__\__NonExistentFile__",
        }.Concat(request.Properties).Concat(new[]
        {
            "-getItem:CscCommandLineArgs",
            "-getItem:ReferenceCopyLocalPaths",
            "-getProperty:RoslynTargetsPath",
            "-getProperty:TargetPath",
        }))
        {
            start.ArgumentList.Add(arg);
        }

        using var process = Process.Start(start) ?? throw new FallbackException("could not start dotnet msbuild");
        var stdout = process.StandardOutput.ReadToEndAsync();
        var stderr = process.StandardError.ReadToEndAsync();
        if (!process.WaitForExit(TimeSpan.FromMinutes(5)))
        {
            try { process.Kill(entireProcessTree: true); } catch { }
            throw new FallbackException("MSBuild evaluation timed out");
        }
        string output = stdout.Result;
        if (process.ExitCode != 0)
        {
            if (fullBuild)
                throw new CompilationFailedException(Tail(output + stderr.Result, 16000));
            throw new FallbackException("MSBuild evaluation failed:\n" + Tail(output + stderr.Result, 4000));
        }

        using var json = ParseJson(output);
        JsonElement root = json.RootElement;
        JsonElement properties = root.GetProperty("Properties");
        JsonElement items = root.GetProperty("Items");

        var cscArguments = items.TryGetProperty("CscCommandLineArgs", out var csc)
            ? csc.EnumerateArray().Select(i => i.GetProperty("Identity").GetString() ?? "").ToList()
            : [];
        if (cscArguments.Count == 0)
        {
            throw new FallbackException("MSBuild reported no compiler arguments");
        }

        string targetPath = Path.GetFullPath(properties.GetProperty("TargetPath").GetString() ?? "", projectDirectory);
        string outputDirectory = Path.GetDirectoryName(targetPath)!;
        var copyLocal = new List<(string, string)>();
        if (items.TryGetProperty("ReferenceCopyLocalPaths", out var references))
        {
            foreach (JsonElement item in references.EnumerateArray())
            {
                string source = Metadata(item, "FullPath") ?? Path.GetFullPath(Metadata(item, "Identity") ?? "", projectDirectory);
                string destination = Path.Combine(outputDirectory, Metadata(item, "DestinationSubDirectory") ?? "", Path.GetFileName(source));
                copyLocal.Add((source, destination));
            }
        }

        string roslynTargets = properties.GetProperty("RoslynTargetsPath").GetString() ?? "";
        return new ProjectEvaluation
        {
            ProjectDirectory = projectDirectory,
            TargetPath = targetPath,
            RoslynDirectory = Path.Combine(Path.GetFullPath(roslynTargets), "bincore"),
            CscArguments = cscArguments,
            CopyLocal = copyLocal,
            ProjectFiles = projectFiles,
            SourceFiles = sourceFiles,
            BuildDiagnostics = fullBuild ? output[..output.IndexOf('{')] + stderr.Result : "",
        };
    }

    public string? FindStaleReason(IReadOnlyList<string>? changedPaths = null)
    {
        var current = SnapshotProjectFiles(ProjectDirectory);
        foreach (var (path, stamp) in current)
        {
            if (!ProjectFiles.TryGetValue(path, out DateTime previous) || previous != stamp)
            {
                return $"{ProjectFilesChanged}: {Path.GetFileName(path)}";
            }
        }
        if (current.Count != ProjectFiles.Count)
        {
            return $"{ProjectFilesChanged}: a project file was removed";
        }
        if (changedPaths == null)
            return DiscoverSourceFiles(ProjectDirectory).SetEquals(SourceFiles) ? null : SourcesAddedOrRemoved;

        foreach (string changedPath in changedPaths)
        {
            string path = Path.GetFullPath(changedPath, ProjectDirectory);
            string extension = Path.GetExtension(path);
            if (extension.Equals(".csproj", StringComparison.OrdinalIgnoreCase)
                || extension.Equals(".props", StringComparison.OrdinalIgnoreCase)
                || extension.Equals(".targets", StringComparison.OrdinalIgnoreCase)
                || Path.GetFileName(path).Equals("global.json", StringComparison.OrdinalIgnoreCase))
                return $"{ProjectFilesChanged}: {Path.GetFileName(path)}";
            if (extension.Equals(".cs", StringComparison.OrdinalIgnoreCase) && SourceFiles.Contains(path) != File.Exists(path))
                return SourcesAddedOrRemoved;
        }
        return null;
    }

    // Adopts .cs files added or removed since the evaluation without running MSBuild again (that took 3-6 s).
    // Only for the SDK's default glob or the Assets glob of Funke's project template: every discovered file was a
    // csc source and no project file mentions other Compile items.
    public ProjectEvaluation? WithCurrentSourceFiles()
    {
        bool assetsOnly = false;
        foreach (string projectFile in ProjectFiles.Keys)
        {
            string text;
            try { text = File.ReadAllText(projectFile); }
            catch (IOException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
            if (text.Contains(k_TemplateGlob, StringComparison.Ordinal) && text.Contains(k_TemplateNoDefaultItems, StringComparison.Ordinal))
            {
                assetsOnly = true;
                text = text.Replace(k_TemplateGlob, "").Replace(k_TemplateNoDefaultItems, "");
            }
            if (text.Contains("<Compile", StringComparison.OrdinalIgnoreCase)
                || text.Contains("EnableDefaultCompileItems", StringComparison.OrdinalIgnoreCase)
                || text.Contains("DefaultItemExcludes", StringComparison.OrdinalIgnoreCase))
                return null;
        }

        var comparer = OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;
        // As Roslyn decides it: outside Windows "/home/me/A.cs" is a path, "/out:/home/me/A.dll" an option.
        static bool IsOption(string argument)
        {
            if (argument.StartsWith('-')) return true;
            if (!argument.StartsWith('/')) return false;
            if (OperatingSystem.IsWindows()) return true;
            int slash = argument.IndexOf('/', 1), colon = argument.IndexOf(':');
            return slash < 0 || (colon >= 0 && colon < slash);
        }
        string SourcePath(string argument) => Path.GetFullPath(argument.Trim('"'), ProjectDirectory);
        var evaluatedSources = new HashSet<string>(CscArguments.Where(a => !IsOption(a)).Select(SourcePath), comparer);
        string assets = Path.Combine(ProjectDirectory, "Assets") + Path.DirectorySeparatorChar;
        bool IsCompiled(string file) => !assetsOnly || file.StartsWith(assets, comparer == StringComparer.Ordinal
            ? StringComparison.Ordinal : StringComparison.OrdinalIgnoreCase);
        if (!SourceFiles.Where(IsCompiled).All(evaluatedSources.Contains)) return null;

        var current = DiscoverSourceFiles(ProjectDirectory);
        var arguments = CscArguments.Where(a => IsOption(a) || !SourceFiles.Contains(SourcePath(a)) || current.Contains(SourcePath(a))).ToList();
        foreach (string added in current.Where(f => IsCompiled(f) && !SourceFiles.Contains(f)).OrderBy(f => f, comparer))
            arguments.Add(added.Contains(' ') ? '"' + added + '"' : added);

        return new ProjectEvaluation
        {
            ProjectDirectory = ProjectDirectory,
            TargetPath = TargetPath,
            RoslynDirectory = RoslynDirectory,
            CscArguments = arguments,
            CopyLocal = CopyLocal,
            ProjectFiles = ProjectFiles,
            SourceFiles = current,
        };
    }

    // MSBuild copies these next to the output; a compile that skips that step must not run without them.
    public string? FindMissingDependency()
    {
        foreach (var (source, destination) in CopyLocal)
        {
            if (CopyDiffers(source, destination))
            {
                return Path.GetFileName(destination);
            }
        }
        return null;
    }

    // Does MSBuild's copy-local step itself (File.Copy keeps the write time). A stale Funke-ScriptCore.dll in bin
    // otherwise sent the first compile of most editor sessions through a full dotnet build (3-4 s).
    public bool TryDeployDependencies()
    {
        foreach (var (source, destination) in CopyLocal)
        {
            if (!CopyDiffers(source, destination)) continue;
            if (!File.Exists(source)) return false;
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
                File.Copy(source, destination, overwrite: true);
            }
            catch (IOException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }
        return FindMissingDependency() == null;
    }

    // Not "source newer": a package rebuilt from an older checkout, or restored, must still replace the copy.
    // File.Copy keeps the write time, so an up-to-date copy matches in both stamp and size.
    static bool CopyDiffers(string source, string destination)
    {
        var target = new FileInfo(destination);
        if (!target.Exists) return true;
        var origin = new FileInfo(source);
        return origin.Exists && (origin.LastWriteTimeUtc != target.LastWriteTimeUtc || origin.Length != target.Length);
    }

    static Dictionary<string, DateTime> SnapshotProjectFiles(string projectDirectory)
    {
        var files = new Dictionary<string, DateTime>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
        void Add(string directory)
        {
            if (!Directory.Exists(directory)) return;
            foreach (string file in Directory.EnumerateFiles(directory))
            {
                string extension = Path.GetExtension(file);
                if (extension.Equals(".csproj", StringComparison.OrdinalIgnoreCase)
                    || extension.Equals(".props", StringComparison.OrdinalIgnoreCase)
                    || extension.Equals(".targets", StringComparison.OrdinalIgnoreCase)
                    || Path.GetFileName(file).Equals("global.json", StringComparison.OrdinalIgnoreCase))
                {
                    files[file] = File.GetLastWriteTimeUtc(file);
                }
            }
        }
        Add(projectDirectory);
        Add(Path.Combine(projectDirectory, "Packages"));
        return files;
    }

    static HashSet<string> DiscoverSourceFiles(string projectDirectory)
    {
        var files = new HashSet<string>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
        var pending = new Stack<string>();
        pending.Push(projectDirectory);
        while (pending.Count > 0)
        {
            string directory = pending.Pop();
            try
            {
                foreach (string file in Directory.EnumerateFiles(directory, "*.cs"))
                {
                    files.Add(file);
                }
                foreach (string child in Directory.EnumerateDirectories(directory))
                {
                    if (!s_SkippedDirectories.Contains(Path.GetFileName(child), StringComparer.OrdinalIgnoreCase))
                    {
                        pending.Push(child);
                    }
                }
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
        return files;
    }

    static string? Metadata(JsonElement item, string name) =>
        item.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.String && value.GetString() is { Length: > 0 } text
            ? text
            : null;

    // -getItem prints JSON, but restore can still put a line of text in front of it.
    static JsonDocument ParseJson(string output)
    {
        int start = output.IndexOf('{');
        if (start < 0)
        {
            throw new FallbackException("MSBuild evaluation returned no JSON:\n" + Tail(output, 2000));
        }
        return JsonDocument.Parse(output.AsMemory(start));
    }

    static string Tail(string text, int length) => text.Length <= length ? text : text[^length..];
}
