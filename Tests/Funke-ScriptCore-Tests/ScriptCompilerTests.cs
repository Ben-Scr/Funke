using System;
using System.Collections;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Threading.Tasks;
using Funke.ScriptCompiler;
using Xunit;

namespace Funke.Tests
{
    // End-to-end: real MSBuild evaluation + in-process Roslyn against throwaway projects in %TEMP%.
    public sealed class ScriptCompilerTests : IDisposable
    {
        const string k_Name = "TestScripts";
        readonly string m_Root = Path.Combine(Path.GetTempPath(), "FunkeScriptCompilerTests", Guid.NewGuid().ToString("N"));

        string ProjectPath => Path.Combine(m_Root, k_Name + ".csproj");
        string OutputPath => Path.Combine(m_Root, "bin", "Release", k_Name + ".dll");

        public void Dispose()
        {
            try { Directory.Delete(m_Root, recursive: true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }

        [Fact]
        public void CaseSensitiveSourceFilesRemainDistinct()
        {
            if (OperatingSystem.IsWindows()) return;
            CreateProject();
            WriteScript("Player.cs", "public class Upper {}");
            AssertStatus("compiled", Compile());
            WriteScript("player.cs", "public class Lower {}");
            if (!File.ReadAllText(Path.Combine(m_Root, "Assets", "Player.cs")).Contains("Upper")) return;
            AssertStatus("compiled", Compile());
            Assert.Contains("Upper", ReadTypeNames());
            Assert.Contains("Lower", ReadTypeNames());
            WriteScript("player.cs", "public class EditedLower {}");
            AssertStatus("compiled", Compile(changedPaths: new[] { Path.Combine(m_Root, "Assets", "player.cs") }));
            Assert.Contains("Upper", ReadTypeNames());
            Assert.Contains("EditedLower", ReadTypeNames());
            File.Delete(Path.Combine(m_Root, "Assets", "Player.cs"));
            AssertStatus("compiled", Compile(changedPaths: new[] { Path.Combine(m_Root, "Assets", "Player.cs") }));
            Assert.DoesNotContain("Upper", ReadTypeNames());
            Assert.Contains("EditedLower", ReadTypeNames());
            File.Move(Path.Combine(m_Root, "Assets", "player.cs"), Path.Combine(m_Root, "Assets", "PLAYER.cs"));
            AssertStatus("compiled", Compile());
            Assert.Contains("EditedLower", ReadTypeNames());
        }

        [Fact]
        public void EditedScriptRecompilesWithoutReevaluation()
        {
            CreateProject();
            WriteScript("Player.cs", "public class Player { public int Speed => 1; }");

            Directory.CreateDirectory(Path.GetDirectoryName(OutputPath)!);
            File.WriteAllText(OutputPath + ".tmp", "unrelated");
            var first = Compile();
            AssertStatus("compiled", first);
            Assert.True(first.Evaluated);
            Assert.Contains("Player", ReadTypeNames());
            Assert.Equal("unrelated", File.ReadAllText(OutputPath + ".tmp"));
            Assert.Empty(Directory.GetFiles(Path.GetDirectoryName(OutputPath)!, ".fnk-*.tmp"));

            WriteScript("Player.cs", "public class Player { public int Speed => 2; } public class Enemy { }");
            var second = Compile();
            AssertStatus("compiled", second);
            Assert.False(second.Evaluated);
            Assert.Contains("Enemy", ReadTypeNames());
        }

        [Fact]
        public void FileRenameMoveAndUndoKeepFullTypeNamesAndRefreshPdbPaths()
        {
            CreateProject();
            WriteScript("Player.cs", "namespace MyGame { public class Player { public int Value() => 7; } public class Other { public int Value() => 8; } }");
            AssertStatus("compiled", Compile());
            var original = Path.Combine(m_Root, "Assets", "Player.cs");
            var moved = Path.Combine(m_Root, "Assets", "Moved", "PlayerMovement.cs");
            Directory.CreateDirectory(Path.GetDirectoryName(moved)!);
            foreach (bool undo in new[] { false, true }) {
                File.Move(undo ? moved : original, undo ? original : moved);
                AssertStatus("compiled", Compile());
                using var dll = File.OpenRead(OutputPath);
                using var pe = new PEReader(dll);
                var metadata = pe.GetMetadataReader();
                var names = metadata.TypeDefinitions.Select(h => metadata.GetTypeDefinition(h))
                    .Select(t => metadata.GetString(t.Namespace) + "." + metadata.GetString(t.Name));
                Assert.Contains("MyGame.Player", names); Assert.Contains("MyGame.Other", names);
                using var pdb = File.OpenRead(Path.ChangeExtension(OutputPath, ".pdb"));
                using var provider = MetadataReaderProvider.FromPortablePdbStream(pdb);
                var symbols = provider.GetMetadataReader();
                var paths = symbols.Documents.Select(h => symbols.GetString(symbols.GetDocument(h).Name)).ToArray();
                Assert.Contains(undo ? original : moved, paths);
                Assert.DoesNotContain(undo ? moved : original, paths);
            }
        }

        [Fact]
        public void ComponentHelpersPreserveNullableFlowAndRefUsage()
        {
            CreateProject(extraProperties: "<TreatWarningsAsErrors>true</TreatWarningsAsErrors>",
                extraItems: $"<Reference Include=\"Funke-ScriptCore\"><HintPath>{typeof(Entity).Assembly.Location}</HintPath></Reference>");
            Directory.CreateDirectory(Path.GetDirectoryName(OutputPath)!);
            File.Copy(typeof(Entity).Assembly.Location, Path.Combine(Path.GetDirectoryName(OutputPath)!, "Funke-ScriptCore.dll"));
            WriteScript("Helpers.cs", """
                using Funke;
                using Funke.Native;
                public class Helpers : EntityScript
                {
                    public void Use(Scene scene)
                    {
                        if (TryGetComponent<NameComponent>(out var name)) Print(name.Name);
                        if (Entity.TryGetComponent<NameComponent>(out var other)) Print(other.Name);
                        if (scene.TryGetSingleton<NameComponent>(out var singleton)) Print(singleton.Name);
                        if (scene.TryGetSingletonEntity<NameComponent>(out var entity)) Print(entity.ID);
                        Print(HasComponent<NameComponent>());
                        if (Transform2D is { } two) two.LocalPosition = two.WorldPosition;
                        if (Transform3D is { } three) three.LocalPosition = three.WorldPosition;
                        if (HasNativeComponent<NativeTransform2D>())
                        {
                            var copy = Entity.TransformRef;
                            ref var transform = ref GetRefOrThrow<NativeTransform2D>();
                            transform = copy;
                            ref readonly var read = ref GetNativeComponentReadOnly<NativeTransform2D>();
                            Print(read.Position);
                        }
                        RemoveNativeComponent<NativeTransform2D>();
                    }
                }
                """);
            AssertStatus("compiled", Compile());

            WriteScript("UnsafeUse.cs", """
                using Funke;
                public class UnsafeUse : EntityScript
                {
                    public void Use()
                    {
                        TryGetComponent<NameComponent>(out var name);
                        Print(name.Name);
                    }
                }
                """);
            var failed = Compile();
            AssertStatus("failed", failed);
            Assert.Contains("CS8602", failed.Diagnostics);
        }

        [Fact]
        public void FastPathReportsFunkeAnalyzerWarnings()
        {
            string? analyzer = FindFunkeAnalyzer();
            Assert.True(analyzer != null, "Funke-ScriptCore.Analyzers.dll was not built next to Funke-ScriptCore.dll");
            CreateProject(extraItems: $"<Reference Include=\"Funke-ScriptCore\"><HintPath>{typeof(Entity).Assembly.Location}</HintPath></Reference>"
                + $"<Analyzer Include=\"{analyzer}\" />");
            WriteScript("Mover.cs", "public class Mover : Funke.EntityScript\n{\n    void Update() { }\n}");
            WriteScript("Other.cs", "public class Other : Funke.EntityScript { }");
            var warned = Compile();
            AssertStatus("compiled", warned);
            Assert.Contains("Mover.cs(3,10): warning FNK1001", warned.Diagnostics);

            // Only changed files are analyzed again; the unchanged file keeps its cached warning.
            WriteScript("Other.cs", "public class Other : Funke.EntityScript { public int Count; }");
            var cached = Compile(changedPaths: new[] { Path.Combine(m_Root, "Assets", "Other.cs") });
            AssertStatus("compiled", cached);
            Assert.Contains("Mover.cs(3,10): warning FNK1001", cached.Diagnostics);

            WriteScript("Mover.cs", "public class Mover : Funke.EntityScript\n{\n    public override void OnUpdate() { }\n}");
            var clean = Compile();
            AssertStatus("compiled", clean);
            Assert.DoesNotContain("FNK", clean.Diagnostics ?? "");
        }

        [Fact]
        public void AFailedCompileKeepsNoAnalyzerFindings()
        {
            string? analyzer = FindFunkeAnalyzer();
            Assert.True(analyzer != null, "Funke-ScriptCore.Analyzers.dll was not built next to Funke-ScriptCore.dll");
            CreateProject(extraItems: $"<Reference Include=\"Funke-ScriptCore\"><HintPath>{typeof(Entity).Assembly.Location}</HintPath></Reference>"
                + $"<Analyzer Include=\"{analyzer}\" />");
            // Mover's base type does not resolve until Base.cs is fixed, so its finding only exists afterwards.
            WriteScript("Mover.cs", "public class Mover : Base\n{\n    void Update() { }\n}");
            WriteScript("Base.cs", "public class Base : Funke.EntityScrip { }");
            AssertStatus("failed", Compile());

            WriteScript("Base.cs", "public class Base : Funke.EntityScript { }");
            var warned = Compile(changedPaths: new[] { Path.Combine(m_Root, "Assets", "Base.cs") });
            AssertStatus("compiled", warned);
            Assert.Contains("Mover.cs(3,10): warning FNK1001", warned.Diagnostics);
        }

        // The analyzer is built into ScriptCore's own output folder, not copied to this test's output.
        static string? FindFunkeAnalyzer()
        {
            for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory != null; directory = directory.Parent)
            {
                // Not Funke.sln: it is generated, and CI runs these tests without premake.
                if (!File.Exists(Path.Combine(directory.FullName, "premake5.lua"))
                    || !Directory.Exists(Path.Combine(directory.FullName, "Funke-ScriptCore.Analyzers"))) continue;
                foreach (string configuration in new[] { "Release", "Debug", "Dist" })
                {
                    string candidate = Path.Combine(directory.FullName, "bin", configuration + "-windows-x86_64", "Funke-ScriptCore", "Funke-ScriptCore.Analyzers.dll");
                    if (File.Exists(candidate)) return candidate;
                }
                return null;
            }
            return null;
        }

        [Fact]
        public void WarningsCarryLocationsAndAreClearedByACleanBuild()
        {
            CreateProject();
            WriteScript("Warning.cs", "#warning Visible compiler warning\npublic class Warning { }");
            var warning = Compile();
            AssertStatus("compiled", warning);
            Assert.Contains("Warning.cs(1,10): warning CS1030", warning.Diagnostics);

            WriteScript("Broken.cs", "public class Broken { int x = 1 }");
            var failed = Compile();
            AssertStatus("failed", failed);
            Assert.Contains("CS1002", failed.Diagnostics);
            Assert.Contains("warning CS1030", failed.Diagnostics);

            WriteScript("Warning.cs", "public class Warning { }");
            WriteScript("Broken.cs", "public class Fixed { }");
            var clean = Compile();
            AssertStatus("compiled", clean);
            Assert.True(string.IsNullOrEmpty(clean.Diagnostics));
        }

        [Fact]
        public void FullBuildPreservesWarningsAndDoesNotReplayThemOnTheFastPath()
        {
            CreateProject();
            WriteScript("A.cs", "public class A { }");
            AssertStatus("compiled", Compile());
            CreateProject(extraProperties: "<LangVersion>latest</LangVersion>");
            WriteScript("A.cs", "#warning Full build warning\npublic class A { }");
            var full = Compile();
            AssertStatus("compiled", full);
            Assert.True(full.FullBuild);
            Assert.Contains("CS1030", full.Diagnostics);
            WriteScript("A.cs", "public class A { }");
            var clean = Compile();
            AssertStatus("compiled", clean);
            Assert.False(clean.FullBuild);
            Assert.True(string.IsNullOrEmpty(clean.Diagnostics));
        }

        [Fact]
        public void DiagnosticLimitReportsOmittedCount()
        {
            CreateProject();
            WriteScript("Warnings.cs", string.Concat(Enumerable.Repeat("#warning bounded\n", 205)) + "public class Warnings { }");
            var result = Compile();
            AssertStatus("compiled", result);
            Assert.Equal(200, result.Diagnostics!.Split("warning CS1030").Length - 1);
            Assert.Contains("5 additional diagnostic(s) omitted.", result.Diagnostics);
        }

        [Fact]
        public void SyntaxErrorReportsCompilerDiagnostics()
        {
            CreateProject();
            WriteScript("Broken.cs", "public class Broken { int x = 1 }");

            var result = Compile();
            AssertStatus("failed", result);
            Assert.Contains("CS1002", result.Diagnostics);
            Assert.False(File.Exists(OutputPath));
        }

        [Fact]
        public void AddedScriptIsAdoptedWithoutReevaluation()
        {
            CreateProject();
            WriteScript("A.cs", "public class A { }");
            AssertStatus("compiled", Compile());

            WriteScript(Path.Combine("Sub", "B.cs"), "public class B { }");
            var result = Compile();
            AssertStatus("compiled", result);
            Assert.False(result.Evaluated);
            Assert.Contains("B", ReadTypeNames());

            // The template compiles Assets only; a file beside it stays out.
            File.WriteAllText(Path.Combine(m_Root, "Outside.cs"), "public class Outside { }");
            AssertStatus("compiled", Compile());
            Assert.DoesNotContain("Outside", ReadTypeNames());
        }

        [Fact]
        public void CustomCompileItemsStillReevaluateForAnAddedScript()
        {
            CreateProject(extraItems: "<Compile Remove=\"Assets\\Skip\\**\" />");
            WriteScript("A.cs", "public class A { }");
            AssertStatus("compiled", Compile());

            WriteScript(Path.Combine("Skip", "B.cs"), "public class B { }");
            var result = Compile();
            AssertStatus("compiled", result);
            Assert.True(result.Evaluated);
            Assert.DoesNotContain("B", ReadTypeNames());
        }

        [Theory]
        [InlineData(true)]
        [InlineData(false)]
        public void ConditionalPropertiesAndRestoredTimestampsInvalidateEvaluation(bool watcher)
        {
            string marker = Path.Combine(m_Root, "toggle");
            CreateProject(extraTargets: """<PropertyGroup Condition="Exists('toggle')"><DefineConstants>ACTIVE</DefineConstants></PropertyGroup>""");
            WriteScript("A.cs", """
                #if ACTIVE
                public class Enabled { }
                #else
                public class Disabled { }
                #endif
                """);
            void Check(string name)
            {
                AssertStatus("compiled", Compile(changedPaths: watcher ? [] : null));
                Assert.Contains(name, ReadTypeNames());
            }
            Check("Disabled");
            Directory.CreateDirectory(marker);
            Check("Enabled");
            Directory.Delete(marker);
            Check("Disabled");
            File.WriteAllText(marker, "");
            Check("Enabled");
            var project = Directory.GetFiles(m_Root, "*.csproj").Single();
            void Replace(string from, string to)
            {
                var stamp = File.GetLastWriteTimeUtc(project);
                File.WriteAllText(project, File.ReadAllText(project).Replace(from, to));
                File.SetLastWriteTimeUtc(project, stamp);
            }
            Replace("ACTIVE", "PAUSED");
            Check("Disabled");
            typeof(CompilerHost).GetMethod("ForgetProjects", BindingFlags.NonPublic | BindingFlags.Static)!.Invoke(null, null);
            Replace("PAUSED", "ACTIVE");
            Check("Enabled");
        }

        [Fact]
        public void SeparateImportConditionInvalidatesBothCaches()
        {
            string settings = Directory.CreateDirectory(Path.Combine(m_Root, "Settings")).FullName;
            string marker = Path.Combine(settings, "enable.flag");
            File.WriteAllText(Path.Combine(settings, "Game.props"),
                "<Project><PropertyGroup><DefineConstants>ACTIVE</DefineConstants></PropertyGroup></Project>");
            CreateProject(extraTargets: """<ImportGroup Condition="Exists('Settings/enable.flag')"><Import Project="Settings/Game.props" /></ImportGroup>""");
            WriteScript("A.cs", """
                #if ACTIVE
                public class Enabled { }
                #else
                public class Disabled { }
                #endif
                """);
            AssertStatus("compiled", Compile());
            Assert.Contains("Disabled", ReadTypeNames());
            File.WriteAllText(marker, "");
            AssertStatus("compiled", Compile(changedPaths: []));
            Assert.Contains("Enabled", ReadTypeNames());
            typeof(CompilerHost).GetMethod("ForgetProjects", BindingFlags.NonPublic | BindingFlags.Static)!.Invoke(null, null);
            File.Delete(marker);
            AssertStatus("compiled", Compile());
            Assert.Contains("Disabled", ReadTypeNames());
        }

        [Fact]
        public void NestedImportsInvalidateWarmAndPersistedEvaluations()
        {
            string settings = Directory.CreateDirectory(Path.Combine(m_Root, "Settings")).FullName;
            string flags = Path.Combine(settings, "Flags.props");
            string targets = Path.Combine(settings, "Game.targets");
            File.WriteAllText(targets,
                """<Project><Import Project="Flags.props" Condition="Exists('$(MSBuildThisFileDirectory)Flags.props')" /></Project>""");
            CreateProject(extraTargets: """<Import Project="Settings/Game.targets" Condition="Exists('Settings/Game.targets')" />""");
            WriteScript("A.cs", """
                #if FIRST
                public class One { }
                #elif SECOND
                public class Two { }
                #else
                public class None { }
                #endif
                """);
            void Check(string type, bool watcher = true)
            {
                AssertStatus("compiled", Compile(changedPaths: watcher ? [] : null));
                Assert.Contains(type, ReadTypeNames());
            }
            Check("None");
            File.WriteAllText(flags, "<Project><PropertyGroup><DefineConstants>FIRST</DefineConstants></PropertyGroup></Project>");
            Check("One");
            typeof(CompilerHost).GetMethod("ForgetProjects", BindingFlags.NonPublic | BindingFlags.Static)!.Invoke(null, null);
            File.WriteAllText(flags, "<Project><PropertyGroup><DefineConstants>SECOND</DefineConstants></PropertyGroup></Project>");
            File.SetLastWriteTimeUtc(flags, DateTime.UtcNow.AddSeconds(-5));
            Check("Two");
            File.Delete(flags);
            Check("None");
            File.WriteAllText(targets, "<Project><PropertyGroup><DefineConstants>FIRST</DefineConstants></PropertyGroup></Project>");
            File.SetLastWriteTimeUtc(targets, DateTime.UtcNow.AddSeconds(-10));
            Check("One", watcher: false);
            typeof(CompilerHost).GetMethod("ForgetProjects", BindingFlags.NonPublic | BindingFlags.Static)!.Invoke(null, null);
            File.Delete(targets);
            Check("None", watcher: false);
            File.WriteAllText(targets, "<Project><PropertyGroup><DefineConstants>SECOND</DefineConstants></PropertyGroup></Project>");
            Check("Two", watcher: false);
        }

        [Fact]
        public void NewSessionReusesTheEvaluationUntilTheProjectChanges()
        {
            string library = Path.Combine(m_Root, "Packages", "Lib", "Lib.dll");
            BuildLibrary(library);
            Directory.Delete(Path.Combine(m_Root, "LibSource"), recursive: true);
            CreateProject(extraItems: $"<Reference Include=\"Lib\"><HintPath>{library}</HintPath><Private>true</Private></Reference>");
            WriteScript("A.cs", "public class A { public object Value = new Lib.Thing(); }");
            WriteScript("Old.cs", "public class Old { }");
            Response NewSession(string? property = null)
            {
                typeof(CompilerHost).GetMethod("ForgetProjects", BindingFlags.NonPublic | BindingFlags.Static)!.Invoke(null, null);
                return Compile(property);
            }
            AssertStatus("compiled", Compile());

            // Scripts edited, added and removed while no editor was open.
            WriteScript("A.cs", "public class Edited { public object Value = new Lib.Thing(); }");
            WriteScript("New.cs", "public class New { }");
            File.Delete(Path.Combine(m_Root, "Assets", "Old.cs"));
            var reused = NewSession();
            AssertStatus("compiled", reused);
            Assert.False(reused.Evaluated);
            Assert.Contains("Edited", ReadTypeNames());
            Assert.Contains("New", ReadTypeNames());
            Assert.DoesNotContain("Old", ReadTypeNames());

            // Other build settings, an inherited props file, a new package assembly and an edited project each miss.
            Assert.True(NewSession("-p:DefineConstants=OTHER").Evaluated);
            Assert.True(NewSession().Evaluated);
            Assert.False(NewSession().Evaluated);
            File.WriteAllText(Path.Combine(m_Root, "Directory.Build.props"), "<Project><PropertyGroup><LangVersion>latest</LangVersion></PropertyGroup></Project>");
            Assert.True(NewSession().Evaluated);
            Assert.False(NewSession().Evaluated);
            File.Copy(library, Path.Combine(m_Root, "Packages", "Lib", "Second.dll"));
            Assert.True(NewSession().Evaluated);
            CreateProject(extraProperties: "<NoWarn>CS0169</NoWarn>", extraItems: $"<Reference Include=\"Lib\"><HintPath>{library}</HintPath><Private>true</Private></Reference>");
            Assert.True(NewSession().Evaluated);
            Assert.False(NewSession().Evaluated);

            // A broken entry is ignored, and an error is only reported after a fresh evaluation confirmed it.
            string cache = Directory.GetFiles(Path.Combine(m_Root, "obj"), "*.funke-evaluation.json").Single();
            File.WriteAllText(cache, "{ broken");
            var rebuilt = NewSession();
            AssertStatus("compiled", rebuilt);
            Assert.True(rebuilt.Evaluated);
            WriteScript("New.cs", "public class New { int x = 1 }");
            var failed = NewSession();
            AssertStatus("failed", failed);
            Assert.True(failed.Evaluated);
        }

        [Fact]
        public void ProjectFileEditRunsFullBuildAndCapturesEvaluationOnce()
        {
            CreateProject();
            WriteScript("A.cs", "public class A { }");
            AssertStatus("compiled", Compile());

            string buildMarker = Path.Combine(m_Root, "build-count.txt");
            CreateProject(extraProperties: "<LangVersion>latest</LangVersion>",
                extraTargets: $"<Target Name=\"RecordBuild\" AfterTargets=\"Build\"><WriteLinesToFile File=\"{buildMarker}\" Lines=\"built\" Overwrite=\"false\" /></Target>");
            var changed = Compile();
            AssertStatus("compiled", changed);
            Assert.True(changed.FullBuild);
            Assert.Single(File.ReadAllLines(buildMarker));

            var next = Compile();
            AssertStatus("compiled", next);
            Assert.False(next.Evaluated);
            Assert.False(next.FullBuild);
            Assert.Single(File.ReadAllLines(buildMarker));
        }

        [Fact]
        public void WatcherEditsPreserveCompilationAndHandleSameStampChangesAndStructuralEdits()
        {
            CreateProject();
            WriteScript("A.cs", "public class AAA { }");
            AssertStatus("compiled", Compile());
            string source = Path.Combine(m_Root, "Assets", "A.cs");
            DateTime stamp = File.GetLastWriteTimeUtc(source);
            WriteScript("A.cs", "public class BBB { }");
            File.SetLastWriteTimeUtc(source, stamp);
            var edited = Compile(changedPaths: new[] { source });
            AssertStatus("compiled", edited);
            Assert.False(edited.Evaluated);
            Assert.Contains("BBB", ReadTypeNames());
            Assert.DoesNotContain("AAA", ReadTypeNames());

            WriteScript("B.cs", "public class Added { }");
            string added = Path.Combine(m_Root, "Assets", "B.cs");
            var addition = Compile(changedPaths: new[] { added });
            AssertStatus("compiled", addition);
            Assert.False(addition.Evaluated);
            Assert.Contains("Added", ReadTypeNames());
            File.Delete(source);
            var removal = Compile(changedPaths: new[] { source });
            AssertStatus("compiled", removal);
            Assert.False(removal.Evaluated);
            Assert.DoesNotContain("BBB", ReadTypeNames());
        }

        [Fact]
        public void ProjectBuildFailureReturnsDiagnosticsWithoutRequestingAnotherBuild()
        {
            CreateProject();
            WriteScript("A.cs", "public class A { }");
            AssertStatus("compiled", Compile());
            CreateProject(extraProperties: "<LangVersion>latest</LangVersion>");
            WriteScript("A.cs", "public class A { int x = 1 }");
            var result = Compile();
            AssertStatus("failed", result);
            Assert.Contains("CS1002", result.Diagnostics);
        }

        [Fact]
        public void DefinesComeFromRequestProperties()
        {
            CreateProject();
            WriteScript("Gate.cs", "#if !FUNKE_EDITOR\n#error FUNKE_EDITOR missing\n#endif\npublic class Gate { }");

            AssertStatus("failed", Compile());
            AssertStatus("compiled", Compile("-p:DefineConstants=FUNKE_EDITOR%3BFUNKE_WINDOWS"));
        }

        [Fact]
        public void SourceGeneratorsRun()
        {
            CreateProject();
            // Without the regex generator this partial method has no implementation (CS8795).
            WriteScript("Patterns.cs", "using System.Text.RegularExpressions;\npublic static partial class Patterns { [GeneratedRegex(\"^[a-z]+$\")] public static partial Regex Word(); }");

            var result = Compile();
            AssertStatus("compiled", result);
            WriteScript("Patterns.cs", "using System.Text.RegularExpressions;\npublic static partial class Patterns { [GeneratedRegex(\"^[0-9]+$\")] public static partial Regex Number(); }");
            var edited = Compile(changedPaths: new[] { Path.Combine(m_Root, "Assets", "Patterns.cs") });
            AssertStatus("compiled", edited);
            Assert.False(edited.Evaluated);
            WriteScript("Patterns.cs", "public static partial class Patterns { public static int Number() => 1; }");
            AssertStatus("compiled", Compile());
        }

        [Fact]
        public void MissingCopyLocalDependencyIsDeployedByTheCompile()
        {
            string library = Path.Combine(m_Root, "Packages", "Lib", "Lib.dll");
            BuildLibrary(library);
            CreateProject(extraItems: $"<Reference Include=\"Lib\"><HintPath>{library}</HintPath><Private>true</Private></Reference>");
            WriteScript("UsesLib.cs", "public class UsesLib { public object Value = new Lib.Thing(); }");
            string deployed = Path.Combine(Path.GetDirectoryName(OutputPath)!, "Lib.dll");
            Assert.False(File.Exists(deployed));

            // The compiler does MSBuild's copy-local step itself instead of falling back to a full build.
            AssertStatus("compiled", Compile());
            Assert.True(File.Exists(deployed));
            Assert.Equal(File.ReadAllBytes(library), File.ReadAllBytes(deployed));
            AssertStatus("compiled", Compile());
        }

        [Fact]
        public void DependencyRebuiltBehindAnUnchangedProjectIsCompiledAgainst()
        {
            // A package update rebuilds its assembly at the same path; the project files stay the same.
            string library = Path.Combine(m_Root, "Packages", "Lib", "Lib.dll");
            BuildLibrary(library);
            CreateProject(extraItems: $"<Reference Include=\"Lib\"><HintPath>{library}</HintPath><Private>true</Private></Reference>");
            WriteScript("UsesLib.cs", "public class UsesLib { public object Value = new Lib.Thing(); }");
            AssertStatus("compiled", Compile());

            BuildLibrary(library, "namespace Lib { public class Thing { } public class AddedByUpdate { } }");
            WriteScript("UsesLib.cs", "public class UsesLib { public object Value = new Lib.AddedByUpdate(); }");
            var updated = Compile();
            AssertStatus("compiled", updated);
            Assert.False(updated.Evaluated);
        }

        [Fact]
        public void OutputPathMismatchFallsBack()
        {
            CreateProject();
            WriteScript("A.cs", "public class A { }");
            var result = Compile(outputPath: Path.Combine(m_Root, "elsewhere", "Other.dll"));
            AssertStatus("fallback", result);
        }

        [Fact]
        public void RebuiltDependencyMetadataIsReleasedAfterItsSessionsAreReleased()
        {
            InitializeCompiler();
            WeakReference[] versions = LoadDependencyVersions();
            CollectMetadata();
            Assert.All(versions.Take(versions.Length - 1), version => Assert.False(version.IsAlive));
            Assert.True(versions[^1].IsAlive);
        }

        [Fact]
        public void ReferenceCacheHandlesLengthChangesAliasesAndConcurrentSessions()
        {
            InitializeCompiler();
            string dependency = Path.Combine(m_Root, "ChangingDependency.dll");
            DateTime stamp = DateTime.UtcNow;
            ReplaceDependency(dependency, typeof(ScriptCompilerTests).Assembly.Location, stamp);
            object first = CreateReferenceSession(dependency);
            Assert.Equal(typeof(ScriptCompilerTests).Assembly.GetName().Name, ReferenceAssemblyName(SessionReference(first)));
            long originalLength = new FileInfo(dependency).Length;

            ReplaceDependency(dependency, typeof(Funke.Entity).Assembly.Location, stamp);
            Assert.NotEqual(originalLength, new FileInfo(dependency).Length);
            object aliased = SessionReference(CreateReferenceSession(dependency, "Library"));
            Assert.Equal(typeof(Funke.Entity).Assembly.GetName().Name, ReferenceAssemblyName(aliased));
            object properties = aliased.GetType().GetProperty("Properties")!.GetValue(aliased)!;
            var aliases = (IEnumerable)properties.GetType().GetProperty("Aliases")!.GetValue(properties)!;
            Assert.Equal(new[] { "Library" }, aliases.Cast<string>());

            var references = new object[24];
            Parallel.For(0, references.Length, i => references[i] = SessionReference(CreateReferenceSession(dependency)));
            Assert.All(references, reference => Assert.Same(references[0], reference));
            Assert.Equal(typeof(ScriptCompilerTests).Assembly.GetName().Name, ReferenceAssemblyName(SessionReference(first)));
            GC.KeepAlive(first);
        }

        void InitializeCompiler()
        {
            CreateProject();
            WriteScript("Bootstrap.cs", "public class Bootstrap { }");
            AssertStatus("compiled", Compile());
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        WeakReference[] LoadDependencyVersions()
        {
            string dependency = Path.Combine(m_Root, "RebuiltDependency.dll");
            DateTime stamp = DateTime.UtcNow;
            ReplaceDependency(dependency, typeof(ScriptCompilerTests).Assembly.Location, stamp);
            object first = CreateReferenceSession(dependency);
            Assert.Equal(typeof(ScriptCompilerTests).Assembly.GetName().Name, ReferenceAssemblyName(SessionReference(first)));
            var versions = new WeakReference[10];
            versions[0] = new WeakReference(SessionReference(first));
            for (int i = 1; i < versions.Length; ++i)
                versions[i] = LoadDependencyVersion(dependency, stamp.AddSeconds(i), i % 2 == 0);

            CollectMetadata();
            Assert.True(versions[0].IsAlive);
            Assert.All(versions.Skip(1).Take(versions.Length - 2), version => Assert.False(version.IsAlive));
            Assert.Equal(typeof(ScriptCompilerTests).Assembly.GetName().Name, ReferenceAssemblyName(SessionReference(first)));
            GC.KeepAlive(first);
            return versions;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        WeakReference LoadDependencyVersion(string dependency, DateTime stamp, bool useTestsAssembly)
        {
            Assembly assembly = useTestsAssembly ? typeof(ScriptCompilerTests).Assembly : typeof(Funke.Entity).Assembly;
            ReplaceDependency(dependency, assembly.Location, stamp);
            object reference = SessionReference(CreateReferenceSession(dependency));
            Assert.Equal(assembly.GetName().Name, ReferenceAssemblyName(reference));
            return new WeakReference(reference);
        }

        static void ReplaceDependency(string path, string source, DateTime stamp)
        {
            File.Copy(source, path + ".new", overwrite: true);
            File.SetLastWriteTimeUtc(path + ".new", stamp);
            File.Move(path + ".new", path, overwrite: true);
        }

        object CreateReferenceSession(string dependency, string? alias = null)
        {
            Assembly compiler = typeof(CompilerHost).Assembly;
            Type evaluationType = compiler.GetType("Funke.ScriptCompiler.ProjectEvaluation")!;
            object evaluation = Activator.CreateInstance(evaluationType, nonPublic: true)!;
            evaluationType.GetProperty("ProjectDirectory")!.SetValue(evaluation, m_Root);
            string reference = alias == null ? "" : alias + "=";
            evaluationType.GetProperty("CscArguments")!.SetValue(evaluation,
                new[] { "/nostdlib", "/target:library", "/out:unused.dll", "/reference:" + reference + "\"" + dependency + "\"" });
            return Activator.CreateInstance(compiler.GetType("Funke.ScriptCompiler.RoslynSession")!, new[] { evaluation })!;
        }

        static object SessionReference(object session)
            => ((IEnumerable)session.GetType().GetField("m_References", BindingFlags.NonPublic | BindingFlags.Instance)!
                .GetValue(session)!).Cast<object>().Single();

        static string ReferenceAssemblyName(object reference)
        {
            using var metadata = (IDisposable)reference.GetType().GetMethod("GetMetadata", Type.EmptyTypes)!.Invoke(reference, null)!;
            var modules = (IEnumerable)metadata.GetType().GetMethod("GetModules")!.Invoke(metadata, null)!;
            object module = modules.Cast<object>().First();
            var reader = (MetadataReader)module.GetType().GetMethod("GetMetadataReader")!.Invoke(module, null)!;
            return reader.GetString(reader.GetAssemblyDefinition().Name);
        }

        static void CollectMetadata()
        {
            for (int i = 0; i < 4; ++i)
            {
                GC.Collect();
                GC.WaitForPendingFinalizers();
                GC.Collect();
            }
        }

        void CreateProject(string extraProperties = "", string extraItems = "", string extraTargets = "")
        {
            Directory.CreateDirectory(m_Root);
            // Mirrors the user-project template in FunkeProject.cpp.
            File.WriteAllText(ProjectPath, $@"<Project Sdk=""Microsoft.NET.Sdk"">
  <PropertyGroup>
    <OutputType>Library</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <Configurations>Debug;Release;Dist</Configurations>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <EnableDynamicLoading>true</EnableDynamicLoading>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
    <EnableDefaultNoneItems>false</EnableDefaultNoneItems>
    <Nullable>enable</Nullable>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    {extraProperties}
  </PropertyGroup>
  <PropertyGroup Condition=""'$(Configuration)' == 'Release'"">
    <OutputPath>bin\Release\</OutputPath>
    <Optimize>true</Optimize>
  </PropertyGroup>
  <ItemGroup>
    <Compile Include=""Assets\**\*.cs"" />
    {extraItems}
  </ItemGroup>
  {extraTargets}
</Project>
");
        }

        void WriteScript(string relativePath, string source)
        {
            string path = Path.Combine(m_Root, "Assets", relativePath);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, source);
        }

        string[] ReadTypeNames()
        {
            using var stream = File.OpenRead(OutputPath);
            using var pe = new PEReader(stream);
            MetadataReader reader = pe.GetMetadataReader();
            return reader.TypeDefinitions.Select(h => reader.GetString(reader.GetTypeDefinition(h).Name)).ToArray();
        }

        void BuildLibrary(string outputPath, string source = "namespace Lib { public class Thing { } }")
        {
            string directory = Path.Combine(m_Root, "LibSource");
            Directory.CreateDirectory(directory);
            File.WriteAllText(Path.Combine(directory, "Lib.csproj"),
                "<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><TargetFramework>net10.0</TargetFramework></PropertyGroup></Project>");
            File.WriteAllText(Path.Combine(directory, "Thing.cs"), source);
            var start = new ProcessStartInfo("dotnet") { RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false };
            foreach (string arg in new[] { "build", Path.Combine(directory, "Lib.csproj"), "-c", "Release", "-o", Path.GetDirectoryName(outputPath)!, "--nologo", "-v", "q" })
            {
                start.ArgumentList.Add(arg);
            }
            using var process = Process.Start(start)!;
            string output = process.StandardOutput.ReadToEnd() + process.StandardError.ReadToEnd();
            process.WaitForExit();
            Assert.True(process.ExitCode == 0, output);
        }

        static void AssertStatus(string expected, Response response) =>
            Assert.True(response.Status == expected, $"expected {expected}, got {response.Status}: {response.Message}\n{response.Diagnostics}");

        Response Compile(string? property = null, string? outputPath = null, string[]? changedPaths = null)
        {
            string request = JsonSerializer.Serialize(new
            {
                project = ProjectPath,
                configuration = "Release",
                properties = property == null ? new[] { "-p:FunkeCodegenEnabled=false" } : new[] { "-p:FunkeCodegenEnabled=false", property },
                outputPath = outputPath ?? OutputPath,
                dotnet = "dotnet",
                changedPaths,
            });
            return Invoke(request);
        }

        static unsafe Response Invoke(string request)
        {
            byte[] utf8 = Encoding.UTF8.GetBytes(request + "\0");
            fixed (byte* input = utf8)
            {
                delegate* unmanaged<byte*, byte*> compile = &CompilerHost.Compile;
                delegate* unmanaged<byte*, void> free = &CompilerHost.FreeResult;
                byte* output = compile(input);
                string json = Marshal.PtrToStringUTF8((nint)output)!;
                free(output);
                return JsonSerializer.Deserialize<Response>(json, new JsonSerializerOptions { PropertyNameCaseInsensitive = true })!;
            }
        }

        sealed class Response
        {
            public string Status { get; set; } = "";
            public string? Message { get; set; }
            public string? Diagnostics { get; set; }
            public bool Evaluated { get; set; }
            public bool FullBuild { get; set; }
            public double ElapsedMs { get; set; }
        }
    }
}
