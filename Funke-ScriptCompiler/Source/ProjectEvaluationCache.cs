using System.Text.Json;

namespace Funke.ScriptCompiler;

// Keeps a project's MSBuild evaluation in obj/ so the first compile of an editor session skips it (3-10 s).
// Read back only when everything MSBuild looked at is unchanged; any doubt means a normal evaluation.
static class ProjectEvaluationCache
{
    const int k_Version = 4;
    static readonly string[] s_InheritedFiles =
    [
        "Directory.Build.props", "Directory.Build.targets", "Directory.Build.rsp", "Directory.Packages.props",
        "MSBuild.rsp", "global.json", "NuGet.config", "packages.lock.json",
    ];

    sealed class Entry
    {
        public int Version { get; set; }
        public string Compiler { get; set; } = "";
        public string Fingerprint { get; set; } = "";
        public string TargetPath { get; set; } = "";
        public string RoslynDirectory { get; set; } = "";
        public List<string> CscArguments { get; set; } = [];
        public List<string[]> CopyLocal { get; set; } = [];
        public Dictionary<string, long> ProjectFiles { get; set; } = [];
        public Dictionary<string, string?>? Imports { get; set; }
        public Dictionary<string, bool>? ImportConditions { get; set; }
        public List<string> SourceFiles { get; set; } = [];
        public List<string> Inputs { get; set; } = [];
    }

    static string CachePath(string projectPath) =>
        Path.Combine(Path.GetDirectoryName(projectPath)!, "obj", Path.GetFileNameWithoutExtension(projectPath) + ".funke-evaluation.json");

    static string CompilerIdentity => typeof(ProjectEvaluationCache).Module.ModuleVersionId.ToString();

    // Taken before MSBuild runs, so an edit made meanwhile invalidates the entry. Null: not cacheable.
    public static List<string>? SnapshotInputs(string projectPath)
    {
        try { return CollectInputs(Path.GetDirectoryName(projectPath)!); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return null; }
    }

    public static void Save(string projectPath, string fingerprint, ProjectEvaluation evaluation, List<string>? inputs)
    {
        if (inputs == null) return;
        string path = CachePath(projectPath);
        try
        {
            // A referenced project's own files are not tracked here.
            if (evaluation.Imports == null || evaluation.Imports.Any(p => p.Value != null &&
                    File.ReadAllText(p.Key).Contains("<ProjectReference", StringComparison.OrdinalIgnoreCase)))
            {
                File.Delete(path);
                return;
            }
            var entry = new Entry
            {
                Version = k_Version,
                Compiler = CompilerIdentity,
                Fingerprint = fingerprint,
                TargetPath = evaluation.TargetPath,
                RoslynDirectory = evaluation.RoslynDirectory,
                CscArguments = [.. evaluation.CscArguments],
                CopyLocal = evaluation.CopyLocal.Select(c => new[] { c.Source, c.Destination }).ToList(),
                ProjectFiles = evaluation.ProjectFiles.ToDictionary(p => p.Key, p => p.Value.Ticks),
                Imports = evaluation.Imports,
                ImportConditions = evaluation.ImportConditions,
                SourceFiles = [.. evaluation.SourceFiles],
                // Restore and SDK are results of the run, so they are read afterwards.
                Inputs = [.. inputs, .. CollectResults(Path.GetDirectoryName(projectPath)!, evaluation.RoslynDirectory)],
            };
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            CompilerOutput.WriteAtomically(path, file => JsonSerializer.Serialize(file, entry, CompilerHost.JsonOptions));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }

    public static ProjectEvaluation? Load(string projectPath, string fingerprint)
    {
        try
        {
            string path = CachePath(projectPath);
            if (!File.Exists(path)) return null;
            var entry = JsonSerializer.Deserialize<Entry>(File.ReadAllText(path), CompilerHost.JsonOptions);
            if (entry == null || entry.Version != k_Version || entry.Compiler != CompilerIdentity || entry.Fingerprint != fingerprint
                || entry.CscArguments.Count == 0 || !File.Exists(Path.Combine(entry.RoslynDirectory, "Microsoft.CodeAnalysis.CSharp.dll")))
                return null;

            string directory = Path.GetDirectoryName(projectPath)!;
            var inputs = CollectInputs(directory);
            inputs.AddRange(CollectResults(directory, entry.RoslynDirectory));
            if (!inputs.SequenceEqual(entry.Inputs) || !ProjectEvaluation.ImportsCurrent(entry.Imports, entry.ImportConditions)) return null;

            var comparer = OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal;
            var sources = new HashSet<string>(entry.SourceFiles, comparer);
            if (!entry.CscArguments.All(a => ArgumentFileExists(a, directory, sources))) return null;
            return new ProjectEvaluation
            {
                ProjectDirectory = directory,
                TargetPath = entry.TargetPath,
                RoslynDirectory = entry.RoslynDirectory,
                CscArguments = entry.CscArguments,
                CopyLocal = entry.CopyLocal.Select(c => (c[0], c[1])).ToList(),
                ProjectFiles = entry.ProjectFiles.ToDictionary(p => p.Key, p => new DateTime(p.Value, DateTimeKind.Utc), comparer),
                Imports = entry.Imports,
                ImportConditions = entry.ImportConditions!,
                SourceFiles = sources,
            };
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or IndexOutOfRangeException or ArgumentException)
        {
            return null;
        }
    }

    // A deleted script is handled as an ordinary source change; a missing reference or generated file is not.
    static bool ArgumentFileExists(string argument, string directory, HashSet<string> sources)
    {
        string file = argument;
        if (argument.StartsWith('/') || argument.StartsWith('-'))
        {
            int colon = argument.IndexOf(':');
            string option = colon > 0 ? argument[1..colon] : "";
            if (option is not ("reference" or "r" or "analyzer" or "a" or "analyzerconfig" or "additionalfile"))
                return OperatingSystem.IsWindows() || colon > 0 || !argument.EndsWith(".cs", StringComparison.Ordinal)
                    || sources.Contains(argument) || File.Exists(argument);
            file = argument[(colon + 1)..];
            int alias = file.IndexOf('=');
            if (alias > 0 && file.AsSpan(0, alias).IndexOfAny('/', '\\', '"') < 0) file = file[(alias + 1)..];
        }
        string path = Path.GetFullPath(file.Trim('"'), directory);
        return sources.Contains(path) || File.Exists(path);
    }

    static List<string> CollectInputs(string projectDirectory)
    {
        var inputs = new List<string>();
        for (var directory = new DirectoryInfo(projectDirectory); directory != null; directory = directory.Parent)
            foreach (string name in s_InheritedFiles)
                AddFile(inputs, Path.Combine(directory.FullName, name));
        foreach (string file in Directory.EnumerateFiles(projectDirectory).Where(IsProjectFile)) AddFile(inputs, file);

        // Generated package props pick references by which assemblies exist, so the set of them counts too.
        // Their contents don't: the compile and the copy step compare those themselves.
        AddTree(inputs, Path.Combine(projectDirectory, "Packages"));
        AddTree(inputs, Path.Combine(projectDirectory, ".funke", "build", "packages", "bin"));
        inputs.Sort(StringComparer.Ordinal);
        return inputs;
    }

    static List<string> CollectResults(string projectDirectory, string roslynDirectory)
    {
        var results = new List<string>();
        AddFile(results, Path.Combine(projectDirectory, "obj", "project.assets.json"));
        // <dotnet>/sdk/<version>/Roslyn/bincore: installing or removing an SDK can change which one is picked.
        if (Directory.GetParent(roslynDirectory)?.Parent?.Parent is { Exists: true } sdks)
            results.AddRange(sdks.EnumerateDirectories().Select(d => d.FullName).Order(StringComparer.Ordinal));
        return results;
    }

    static bool IsProjectFile(string file) => Path.GetExtension(file).ToLowerInvariant() is ".csproj" or ".props" or ".targets" or ".user";

    static void AddTree(List<string> inputs, string root)
    {
        if (!Directory.Exists(root)) return;
        var options = new EnumerationOptions { RecurseSubdirectories = true, IgnoreInaccessible = true };
        foreach (string file in Directory.EnumerateFiles(root, "*", options))
        {
            if (IsProjectFile(file)) AddFile(inputs, file);
            else if (file.EndsWith(".dll", StringComparison.OrdinalIgnoreCase)) inputs.Add(file);
        }
    }

    static void AddFile(List<string> inputs, string path)
    {
        var file = new FileInfo(path);
        if (file.Exists) inputs.Add($"{file.FullName}|{file.LastWriteTimeUtc.Ticks}|{file.Length}");
    }
}

// Evaluation runs before the SDK Roslyn assemblies are resolved.
static class CompilerOutput
{
    internal static void WriteAtomically(string path, Action<Stream> write)
    {
        string temporary = Path.Combine(Path.GetDirectoryName(path)!, $".fnk-{Guid.NewGuid():N}.tmp");
        var file = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        try
        {
            using (file) write(file);
            File.Move(temporary, path, overwrite: true);
        }
        catch
        {
            try { File.Delete(temporary); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            throw;
        }
    }
}
