from __future__ import annotations

import base64
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path
from unittest import mock


SCRIPT_PATH = Path(__file__).resolve().parents[1] / "generate_build_metadata.py"
SPEC = importlib.util.spec_from_file_location("generate_build_metadata", SCRIPT_PATH)
assert SPEC and SPEC.loader
metadata_script = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(metadata_script)

SMOKE_SCRIPT_PATH = Path(__file__).resolve().parent / "runtime_smoke_test.py"
SMOKE_SPEC = importlib.util.spec_from_file_location("runtime_smoke_test", SMOKE_SCRIPT_PATH)
assert SMOKE_SPEC and SMOKE_SPEC.loader
runtime_smoke_test = importlib.util.module_from_spec(SMOKE_SPEC)
SMOKE_SPEC.loader.exec_module(runtime_smoke_test)
BUILD_WINDOWS_SCRIPT = Path(__file__).resolve().parents[1] / "BuildWindows.ps1"
VERIFY_RELEASE_SCRIPT = Path(__file__).resolve().parents[1] / "VerifyRelease.ps1"
REPO_ROOT = Path(__file__).resolve().parents[2]
ROOT_PREMAKE = REPO_ROOT / "premake5.lua"
ENGINE_PREMAKE = REPO_ROOT / "Funke-Engine/premake5.lua"
ENGINE_README = REPO_ROOT / "Funke-Engine/README.md"
SETUP_SCRIPT = REPO_ROOT / "scripts/Setup.py"
STORAGE_HEADER = REPO_ROOT / "Funke-Engine/src/Serialization/SceneSerializerStorage.hpp"
STORAGE_SOURCE = REPO_ROOT / "Funke-Engine/src/Serialization/SceneSerializerStorage.cpp"
FULL_SERIALIZER = REPO_ROOT / "Funke-Engine/src/Serialization/SceneSerializer.cpp"
DATA_ASSET_MANAGER = REPO_ROOT / "Funke-Engine/src/Scripting/DataAssetManager.cpp"
SCRIPT_SYSTEM = REPO_ROOT / "Funke-Engine/src/Scripting/ScriptSystem.cpp"
# The C# and native C++ hosts carry the build, watch and reload code ScriptSystem.cpp used to hold.
SCRIPT_BUILT_IN_HOSTS = [REPO_ROOT / "Funke-Engine/src/Scripting" / name for name in (
    "ManagedScriptHost.cpp", "NativeScriptLanguageHost.cpp", "NativeScriptBuild.cpp", "ScriptBuiltInHostsShared.cpp")]
MANAGED_SCRIPT_RUNTIME = REPO_ROOT / "Funke-Engine/src/Scripting/ManagedScriptRuntime.cpp"
SCRIPT_LANGUAGE_HOST = REPO_ROOT / "Funke-Engine/src/Scripting/ScriptLanguageHost.cpp"
BOLT_SCRIPT_HOST = REPO_ROOT / "Funke-Engine/src/Scripting/BoltScriptHost.cpp"
SCRIPT_ENGINE_HEADER = REPO_ROOT / "Funke-Engine/src/Scripting/ScriptEngine.hpp"
SCRIPT_ENGINE_SOURCE = REPO_ROOT / "Funke-Engine/src/Scripting/ScriptEngine.cpp"
FILE_WATCHER_SOURCE = REPO_ROOT / "Funke-Engine/src/Serialization/FileWatcher.cpp"


def script_built_in_host_source() -> str:
    return "\n".join(path.read_text(encoding="utf-8") for path in SCRIPT_BUILT_IN_HOSTS)


class EditorScriptToolingSourceTests(unittest.TestCase):
    def test_dist_editor_tooling_uses_the_runtime_host_gate(self) -> None:
        source = script_built_in_host_source()

        for tooling_source in (source, SCRIPT_SYSTEM.read_text(encoding="utf-8")):
            self.assertNotIn("kEnableHotReload", tooling_source)
            self.assertNotIn("#if FUNKE_WITH_EDITOR", tooling_source)
        self.assertIn("const bool canCompile = managedScripting && ScriptEngine::IsInitialized();", source)
        self.assertIn(
            "if (canCompile && Application::IsEditor() && std::filesystem::exists(csproj))",
            source,
        )
        self.assertIn(
            "if (canCompile && Application::IsEditor() && std::filesystem::exists(sandboxCsproj))",
            source,
        )
        self.assertEqual(
            source.count(
                "if (Application::IsEditor() && !m_NativeProjectDirectory.empty())"
            ),
            2,
        )

    def test_managed_reload_targets_the_just_built_configuration(self) -> None:
        source = script_built_in_host_source()

        self.assertIn(
            "m_ManagedBuildOutputPath = project->GetUserAssemblyOutputPath(buildConfig);",
            source,
        )
        self.assertIn(
            "const std::filesystem::path outputPath = "
            "Path::FromUtf8(m_ManagedBuildOutputPath);",
            source,
        )
        self.assertNotIn("ScriptEngine::ReloadAssemblies();", source)

    def test_managed_assembly_load_failure_is_observable(self) -> None:
        header = SCRIPT_ENGINE_HEADER.read_text(encoding="utf-8")
        engine = MANAGED_SCRIPT_RUNTIME.read_text(encoding="utf-8") + SCRIPT_ENGINE_SOURCE.read_text(encoding="utf-8")
        system = script_built_in_host_source()

        self.assertIn("static bool LoadUserAssembly(const std::string& path);", header)
        self.assertIn("bool ScriptEngine::LoadUserAssembly(const std::string& path)", engine)
        self.assertIn("return s_HasUserAssembly;", engine)
        self.assertIn("if (ScriptEngine::LoadUserAssembly(m_UserAssemblyPath))", system)
        self.assertRegex(
            system,
            r'if \(!ScriptEngine::PrepareUserAssembly\(m_UserAssemblyPath\)\)\s*\{\s*'
            r'm_ManagedRebuildError = "C# build succeeded, but hot reload was refused: " '
            r'\+ ScriptEngine::GetLastAssemblyError\(\);\s*'
            r'FNK_ERROR_TAG\("ScriptSystem", "\{\}", m_ManagedRebuildError\);',
        )
        self.assertRegex(
            system,
            r'else\s*\{\s*ScriptEngine::ClearReloadState\(\);\s*'
            r'm_ManagedRebuildError = "C# assembly exchange failed after teardown;[^"\n]+";'
            r'[^}]+\}\s*FNK_ERROR_TAG\("ScriptSystem", "\{\}", m_ManagedRebuildError\);',
        )

    def test_missing_managed_project_blocks_play_rebuild(self) -> None:
        source = script_built_in_host_source()

        self.assertIn(
            "Cannot rebuild C# scripts: managed project path is not configured.",
            source,
        )
        self.assertRegex(
            source,
            r'm_ManagedRebuildError = "Cannot rebuild C# scripts: managed project path is not configured\.";',
        )
        header = SCRIPT_SYSTEM.with_suffix(".hpp").read_text(encoding="utf-8")
        self.assertIn("return GetLastRebuildOutput().empty();", header)
        # Every language host reports its own rebuild error; the system joins them.
        system = SCRIPT_SYSTEM.read_text(encoding="utf-8")
        aggregate = system.split("ScriptSystem::GetLastRebuildOutput()", 1)[1].split("}", 1)[0]
        self.assertIn("return ScriptHosts::RebuildErrors();", aggregate)
        joined = SCRIPT_LANGUAGE_HOST.read_text(encoding="utf-8")
        joined = joined.split("std::string ScriptHosts::RebuildErrors()", 1)[1].split("return errors;", 1)[0]
        self.assertIn("for (ScriptLanguageHost* host : All())", joined)
        self.assertIn("host->RebuildErrors()", joined)
        for host_error in ("m_ManagedRebuildError", "m_NativeRebuildError"):
            self.assertIn(f"std::string RebuildErrors() override {{ return {host_error}; }}", source)
        self.assertIn(
            "std::string RebuildErrors() override { return BoltScriptHost::RebuildErrors(); }",
            BOLT_SCRIPT_HOST.read_text(encoding="utf-8"),
        )
        editor = (REPO_ROOT / "Funke-UIEditor/src/Shell.cpp").read_text(encoding="utf-8")
        self.assertRegex(
            editor,
            r"if \(!system->DidLastRebuildSucceed\(\)\) \{[\s\S]*?ShowDialog\(std::move\(dialog\)\);\s*return;",
        )

    def test_failed_dotnet_output_is_not_trace_only(self) -> None:
        source = script_built_in_host_source()
        start = source.index("if (TryTakeTaskResult(m_RebuildTask, result))")
        end = source.index("if (TryTakeTaskResult(m_NativeRebuildTask, result))", start)
        managed_completion = source[start:end]
        self.assertIn("std::istringstream compilerOutput(result.Output);", managed_completion)
        self.assertIn("while (std::getline(compilerOutput, diagnostic))", managed_completion)
        self.assertRegex(managed_completion,
                         r'else if \(!result\.Succeeded\(\)\)\s*\{\s*'
                         r'FNK_ERROR_TAG\("ScriptCompiler", "\{\}", diagnostic\);')
        self.assertNotRegex(
            managed_completion,
            r'FNK_TRACE_TAG\("(?:ScriptSystem|ScriptCompiler)", "(?:[^"\\]|\\.)*", (?:result\.Output|diagnostic)\);',
        )

    def test_file_watcher_decodes_utf8_targets(self) -> None:
        source = FILE_WATCHER_SOURCE.read_text(encoding="utf-8")

        self.assertIn("const std::filesystem::path path = Path::FromUtf8(pathString);", source)
        self.assertNotIn("const std::filesystem::path path(pathString);", source)


class DevelopmentRunnerTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "win32", "Windows window capture")
    def test_window_capture_compiles_in_available_powershell_hosts(self) -> None:
        source = (REPO_ROOT / "scripts/dev/Run.ps1").read_text(encoding="utf-8")
        start = source.index("Add-Type -AssemblyName System.Drawing")
        end = source.index("[void][FunkeAgent.WindowShot]::SetProcessDPIAware()", start)
        probe = "$ErrorActionPreference = 'Stop'\n" + source[start:end]
        probe += "\nif (-not ('FunkeAgent.WindowShot' -as [type])) { throw 'Capture helper missing' }\n"
        encoded = base64.b64encode(probe.encode("utf-16le")).decode("ascii")
        hosts = [path for name in ("powershell.exe", "pwsh.exe") if (path := shutil.which(name))]
        self.assertTrue(hosts, "No PowerShell host found")
        for host in hosts:
            with self.subTest(host=host):
                result = subprocess.run(
                    [host, "-NoProfile", "-NonInteractive", "-EncodedCommand", encoded],
                    capture_output=True, text=True, errors="replace", timeout=60,
                )
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class EnvironmentIsolationTests(unittest.TestCase):
    def test_metadata_environment_preserves_empty_git_config_for_later_children(self) -> None:
        # Windows must receive the empty value at process creation. Assigning "" via os.environ
        # can remove the variable from the native environment even though Python still sees it.
        environment = {**os.environ, "GIT_CONFIG_COUNT": "1", "GIT_CONFIG_KEY_0": "funke.empty",
                       "GIT_CONFIG_VALUE_0": ""}
        probe = "from test_release_scripts import EnvironmentIsolationTests; EnvironmentIsolationTests.check_inheritance()"
        result = subprocess.run([sys.executable, "-c", probe], cwd=Path(__file__).parent, env=environment,
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)

    @staticmethod
    def check_inheritance() -> None:
        def check_git() -> None:
            value = subprocess.check_output(["git", "config", "--get", "funke.empty"], text=True)
            if value != "\n":
                raise AssertionError(repr(value))

        original = os.environ
        check_git()
        with mock.patch.object(metadata_script, "main", side_effect=check_git) as main:
            BuildMetadataTests()._run(environment={"CI": "true"})
        main.assert_called_once()
        if os.environ is not original:
            raise AssertionError("The metadata test did not restore os.environ")
        check_git()


class BuildMetadataTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        (self.root / "Funke-Engine" / "src" / "Core").mkdir(parents=True)
        (self.root / "Version.props").write_text(
            "<Project><PropertyGroup><FunkeVersion>2026.1.0-rc.1</FunkeVersion>"
            "<Version>$(FunkeVersion)</Version>"
            "<AssemblyVersion>2026.1.0.0</AssemblyVersion>"
            "<FileVersion>2026.1.0.0</FileVersion>"
            "<Product>Funke</Product>"
            "</PropertyGroup></Project>\n",
            encoding="utf-8",
        )
        (self.root / "CHANGELOG.md").write_text(
            "# Changelog\n\n## [2026.1.0-rc.1]\n\n- Candidate.\n",
            encoding="utf-8",
        )
        (self.root / ".gitignore").write_text(
            "build/\n*.generated.hpp\n.*.generated.hpp.*\n*.vcxproj\n",
            encoding="utf-8",
        )
        for filename in (
            "Funke-Engine/src/Core/Example.cpp",
            "Funke-Engine/src/Core/Example.hpp",
            "Funke-Engine/premake5.lua",
            "Funke-UIEditor/src/Example.cpp",
            "Funke-Engine/README.md",
            "Funke-Runtime/FunkeAssets/example.txt",
            "External/example/header.hpp",
            "premake/patches/vendor/example.patch",
        ):
            path = self.root / filename
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("original\n", encoding="utf-8")
        self._git("init")
        self._git("config", "core.autocrlf", "false")
        self._git("config", "user.email", "ci@example.invalid")
        self._git("config", "user.name", "CI")
        self._git("add", ".")
        self._git("commit", "-m", "fixture")
        self._git("tag", "v2026.1.0-rc.1")

        self.original_paths = {
            name: getattr(metadata_script, name)
            for name in ("REPO_ROOT", "VERSION_PROPS", "NATIVE_HEADER", "BUILD_IDENTITY_HEADER", "ENGINE_ABI_HEADER", "ENGINE_SOURCE_ROOT", "MANAGED_PROPS", "MANAGED_RC", "METADATA_JSON", "CHANGELOG")
        }
        metadata_script.REPO_ROOT = self.root
        metadata_script.VERSION_PROPS = self.root / "Version.props"
        metadata_script.NATIVE_HEADER = self.root / "Funke-Engine/src/Core/BuildMetadata.generated.hpp"
        metadata_script.BUILD_IDENTITY_HEADER = self.root / "Funke-Engine/src/Core/BuildIdentity.generated.hpp"
        metadata_script.ENGINE_ABI_HEADER = self.root / "Funke-Engine/src/Core/EngineAbi.generated.hpp"
        metadata_script.ENGINE_SOURCE_ROOT = self.root / "Funke-Engine/src"
        metadata_script.MANAGED_PROPS = self.root / "build/BuildMetadata.props"
        metadata_script.MANAGED_RC = self.root / "build/ManagedVersion.rc"
        metadata_script.METADATA_JSON = self.root / "build/BuildMetadata.json"
        metadata_script.CHANGELOG = self.root / "CHANGELOG.md"

    def tearDown(self) -> None:
        for name, value in self.original_paths.items():
            setattr(metadata_script, name, value)
        self.temporary.cleanup()

    def _git(self, *arguments: str) -> None:
        subprocess.run(["git", *arguments], cwd=self.root, check=True, capture_output=True)

    def _run(self, *arguments: str, environment: dict[str, str] | None = None) -> int:
        environment = {"CI": "", "GITHUB_ACTIONS": "", "TF_BUILD": "", **(environment or {})}
        with (
            mock.patch.object(sys, "argv", [str(SCRIPT_PATH), *arguments]),
            mock.patch("os.environ", {**os.environ, **environment}),
            redirect_stdout(StringIO()),
            redirect_stderr(StringIO()),
        ):
            return metadata_script.main()

    def _metadata(self) -> dict:
        return json.loads(metadata_script.METADATA_JSON.read_text(encoding="utf-8"))

    def test_matching_prerelease_tag_generates_consistent_identity(self) -> None:
        with mock.patch.object(metadata_script.platform, "system", return_value="Windows"):
            self.assertEqual(self._run("--tag", "v2026.1.0-rc.1", "--require-clean"), 0)
        metadata = json.loads(metadata_script.METADATA_JSON.read_text(encoding="utf-8"))
        self.assertEqual(metadata["version"], "2026.1.0-rc.1")
        self.assertRegex(metadata["buildId"], r"^2026\.1\.0-rc\.1\+[0-9a-f]{12}$")
        self.assertEqual(metadata["archiveName"], "Funke-Editor-2026.1.0-rc.1-Windows-x64.zip")
        self.assertFalse(metadata["dirty"])
        managed_props = metadata_script.MANAGED_PROPS.read_text(encoding="utf-8")
        self.assertIn(
            "<IncludeSourceRevisionInInformationalVersion>false</IncludeSourceRevisionInInformationalVersion>",
            managed_props,
        )

    def test_posix_metadata_names_the_shipping_archive(self) -> None:
        output = self.root / "build/github-output.txt"
        for system, machine, label in (("Linux", "x86_64", "Linux-x64"), ("Darwin", "arm64", "macOS-arm64")):
            with (
                self.subTest(system=system),
                mock.patch.object(metadata_script.platform, "system", return_value=system),
                mock.patch.object(metadata_script.platform, "machine", return_value=machine),
            ):
                self.assertEqual(self._run("--require-clean", "--github-output", str(output)), 0)
                metadata = self._metadata()
                self.assertEqual(metadata["archiveName"], f"Funke-Editor-2026.1.0-rc.1-{label}.tar.gz")
                self.assertIsNone(metadata["symbolsArchiveName"])
                self.assertIn("symbols_archive_name=", output.read_text().splitlines())

    def test_final_tag_does_not_match_prerelease_version(self) -> None:
        self.assertEqual(self._run("--tag", "v2026.1.0"), 1)

    def test_release_gate_rejects_unmerged_changelog_fragments(self) -> None:
        fragment = self.root / "changes" / "Fixed" / "late-fix.md"
        fragment.parent.mkdir(parents=True)
        fragment.write_text("- **A fix that missed the changelog.**\n", encoding="utf-8")
        self.assertEqual(self._run("--tag", "v2026.1.0-rc.1"), 1)
        fragment.unlink()
        self.assertEqual(self._run("--tag", "v2026.1.0-rc.1"), 0)

    def test_release_gate_rejects_dirty_checkout(self) -> None:
        (self.root / "dirty.txt").write_text("dirty\n", encoding="utf-8")
        self.assertEqual(self._run("--tag", "v2026.1.0-rc.1", "--require-clean"), 1)

    def test_managed_version_cannot_drift_from_product_version(self) -> None:
        version_props = (self.root / "Version.props").read_text(encoding="utf-8")
        (self.root / "Version.props").write_text(
            version_props.replace("2026.1.0.0", "2025.9.0.0", 1),
            encoding="utf-8",
        )
        self.assertEqual(self._run(), 1)

    def test_release_tag_must_point_to_the_build_commit(self) -> None:
        (self.root / "later.txt").write_text("later\n", encoding="utf-8")
        self._git("add", "later.txt")
        self._git("commit", "-m", "later")
        self.assertEqual(self._run("--tag", "v2026.1.0-rc.1", "--require-clean"), 1)

    def test_patch_managed_submodules_do_not_dirty_release_metadata(self) -> None:
        output = self.root / "build/github-output.txt"
        self.assertEqual(self._run("--require-clean", "--github-output", str(output)), 0)
        original = self._metadata()
        git = metadata_script.run_git
        for code in (" m", " M"):
            status = "\n".join(f"{code} {path}" for path in (
                "External/ImGuizmo", "External/box2d", "External/entt", "External/imgui", "External/tracy",
            ))
            def patched_git(*arguments: str) -> str:
                return status if arguments[0] == "status" else git(*arguments)

            with self.subTest(code=code), mock.patch.object(metadata_script, "run_git", side_effect=patched_git):
                self.assertEqual(self._run("--tag", "v2026.1.0-rc.1", "--require-clean"), 0)
                self.assertEqual(self._metadata(), original)
                self.assertIn(f"symbols_archive_name={original['symbolsArchiveName'] or ''}", output.read_text())

    def test_unmanaged_or_staged_submodule_changes_still_block_releases(self) -> None:
        git = metadata_script.run_git
        for status in (" M External/other", "M  External/box2d", "?? External/box2d"):
            def patched_git(*arguments: str) -> str:
                return status if arguments[0] == "status" else git(*arguments)

            with self.subTest(status=status), mock.patch.object(metadata_script, "run_git", side_effect=patched_git):
                self.assertEqual(self._run("--require-clean"), 1)

    def test_git_status_keeps_the_leading_porcelain_column(self) -> None:
        with (self.root / "Version.props").open("a", encoding="utf-8") as stream:
            stream.write("\n")
        status = metadata_script.run_git("status", "--porcelain=v1")
        self.assertTrue(status.startswith(" M Version.props"), status)

    def test_engine_identity_ignores_editor_documentation_and_asset_edits(self) -> None:
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        identity = metadata_script.BUILD_IDENTITY_HEADER.read_bytes()
        for filename in (
            "Funke-UIEditor/src/Example.cpp",
            "Funke-Engine/README.md",
            "Funke-Runtime/FunkeAssets/example.txt",
            "new-notes.txt",
        ):
            with self.subTest(filename=filename):
                (self.root / filename).write_text("changed\n", encoding="utf-8")
                self.assertEqual(self._run("--identity-scope", "engine"), 0)
                self.assertEqual(metadata_script.BUILD_IDENTITY_HEADER.read_bytes(), identity)
                self.assertEqual(self._metadata()["identityScope"], "engine")
                self.assertIn(".dev.engine", self._metadata()["buildId"])

    def test_engine_identity_follows_source_vendor_and_build_input_edits(self) -> None:
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        previous = self._metadata()["buildId"]
        for filename in (
            "Funke-Engine/src/Core/Example.cpp",
            "External/example/header.hpp",
            "Funke-Engine/premake5.lua",
            "premake/patches/vendor/example.patch",
            "Funke-Engine/src/Core/New.cpp",
        ):
            for content in ("first edit\n", "second edit\n"):
                with self.subTest(filename=filename, content=content):
                    (self.root / filename).write_text(content, encoding="utf-8")
                    self.assertEqual(self._run("--identity-scope", "engine"), 0)
                    current = self._metadata()["buildId"]
                    self.assertNotEqual(current, previous)
                    self.assertTrue(self._metadata()["dirty"])
                    previous = current

    def test_engine_identity_survives_unrelated_commits(self) -> None:
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        original = self._metadata()
        identity = metadata_script.BUILD_IDENTITY_HEADER.read_bytes()
        (self.root / "Funke-Engine/README.md").write_text("documentation\n", encoding="utf-8")
        self._git("add", "Funke-Engine/README.md")
        self._git("commit", "-m", "documentation only")
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        self.assertEqual(metadata_script.BUILD_IDENTITY_HEADER.read_bytes(), identity)
        self.assertEqual(self._metadata()["commit"], original["commit"])
        self.assertNotEqual(self._metadata()["repositoryCommit"], original["repositoryCommit"])
        (self.root / "Funke-Engine/src/Core/Example.cpp").write_text("engine\n", encoding="utf-8")
        self._git("add", "Funke-Engine/src/Core/Example.cpp")
        self._git("commit", "-m", "engine change")
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        self.assertNotEqual(self._metadata()["buildId"], original["buildId"])
        self.assertEqual(self._metadata()["commit"], self._metadata()["repositoryCommit"])

    def test_ignored_outputs_do_not_change_engine_identity(self) -> None:
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        original = self._metadata()["buildId"]
        (self.root / "Funke-Engine/src/Core/Other.generated.hpp").write_text("generated\n", encoding="utf-8")
        (self.root / "Funke-Engine/Funke-Engine.vcxproj").write_text("generated\n", encoding="utf-8")
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        self.assertEqual(self._metadata()["buildId"], original)

    def test_engine_scope_preserves_header_abi_tracking(self) -> None:
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        original_abi = metadata_script.ENGINE_ABI_HEADER.read_bytes()
        (self.root / "Funke-Engine/src/Core/Example.hpp").write_text("changed layout\n", encoding="utf-8")
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        self.assertNotEqual(metadata_script.ENGINE_ABI_HEADER.read_bytes(), original_abi)

    def test_unchanged_generation_preserves_output_timestamps(self) -> None:
        for scope in ("repository", "engine"):
            with self.subTest(scope=scope):
                self.assertEqual(self._run("--identity-scope", scope), 0)
                paths = (
                    metadata_script.NATIVE_HEADER, metadata_script.BUILD_IDENTITY_HEADER,
                    metadata_script.ENGINE_ABI_HEADER, metadata_script.MANAGED_PROPS,
                    metadata_script.MANAGED_RC, metadata_script.METADATA_JSON,
                )
                for path in paths:
                    os.utime(path, ns=(1_500_000_000_000_000_000, 1_500_000_000_000_000_000))
                timestamps = {path: path.stat().st_mtime_ns for path in paths}
                self.assertEqual(self._run("--identity-scope", scope), 0)
                self.assertEqual({path: path.stat().st_mtime_ns for path in paths}, timestamps)

    def test_default_identity_still_tracks_the_whole_repository(self) -> None:
        self.assertEqual(self._run(), 0)
        previous = self._metadata()["buildId"]
        for filename in ("Funke-UIEditor/src/Example.cpp", "new-notes.txt"):
            for content in ("first edit\n", "second edit\n"):
                with self.subTest(filename=filename, content=content):
                    (self.root / filename).write_text(content, encoding="utf-8")
                    self.assertEqual(self._run(), 0)
                    self.assertEqual(self._metadata()["identityScope"], "repository")
                    current = self._metadata()["buildId"]
                    self.assertNotEqual(current, previous)
                    previous = current

    def test_ci_and_release_arguments_override_engine_scope(self) -> None:
        for arguments, environment in (
            (("--tag", "v2026.1.0-rc.1"), {}),
            (("--require-clean",), {}),
            (("--github-output", str(self.root / "build/github-output.txt")), {}),
            ((), {"CI": "true"}),
            ((), {"GITHUB_ACTIONS": "true"}),
            ((), {"TF_BUILD": "True"}),
        ):
            with self.subTest(arguments=arguments, environment=environment):
                self.assertEqual(self._run("--identity-scope", "engine", *arguments, environment=environment), 0)
                self.assertEqual(self._metadata()["identityScope"], "repository")
                self.assertNotIn(".dev.engine", self._metadata()["buildId"])
        (self.root / "new-notes.txt").write_text("dirty\n", encoding="utf-8")
        self.assertEqual(self._run("--identity-scope", "engine", "--require-clean"), 1)

    def test_switching_scope_replaces_the_previous_identity(self) -> None:
        (self.root / "new-notes.txt").write_text("dirty\n", encoding="utf-8")
        for scope in ("repository", "engine", "repository"):
            with self.subTest(scope=scope):
                self.assertEqual(self._run("--identity-scope", scope), 0)
                metadata = self._metadata()
                self.assertEqual(metadata["identityScope"], scope)
                self.assertIn(metadata["buildId"], metadata_script.BUILD_IDENTITY_HEADER.read_text(encoding="utf-8"))
                self.assertIn(metadata["buildId"], metadata_script.MANAGED_PROPS.read_text(encoding="utf-8"))
                self.assertEqual(".dev.engine" in metadata["buildId"], scope == "engine")

    @unittest.skipUnless(sys.platform == "win32", "Windows release verification")
    def test_release_verifier_rejects_clean_engine_scope(self) -> None:
        self.assertEqual(self._run("--identity-scope", "engine"), 0)
        self.assertFalse(self._metadata()["dirty"])
        result = subprocess.run(
            ["powershell.exe", "-NoProfile", "-NonInteractive", "-File",
             str(REPO_ROOT / "scripts/ci/verify_windows_release.ps1"),
             "-BundleDirectory", str(self.root), "-MetadataPath", str(metadata_script.METADATA_JSON),
             "-RequireReleaseIdentity"],
            capture_output=True, text=True, timeout=30,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("development-scoped build metadata", result.stderr)


class RuntimeSmokeStagingTests(unittest.TestCase):
    def test_bundle_staging_preserves_resources_frameworks_and_code_aliases(self) -> None:
        with tempfile.TemporaryDirectory(prefix="Funke Runtime Prüfung ") as temp_dir:
            root = Path(temp_dir).resolve()
            app = root / "Installed/Funke.app"
            contents = app / "Contents"
            binary = contents / "MacOS/Funke-Runtime"
            binary.parent.mkdir(parents=True)
            binary.write_bytes(b"runtime")
            (contents / "Info.plist").write_bytes(b"bundle metadata")
            resources = contents / "Resources"
            (resources / "FunkeAssets").mkdir(parents=True)
            (resources / "FunkeAssets/keep.txt").write_text("original", encoding="utf-8")
            frameworks = contents / "Frameworks"
            frameworks.mkdir()
            (frameworks / "libFunke-Engine.dylib").write_bytes(b"engine")
            alias = resources / binary.name
            alias.symlink_to(Path("../MacOS") / binary.name)
            for index, source in enumerate((binary, alias)):
                with self.subTest(source=source):
                    self.assertEqual(runtime_smoke_test.runtime_content_directory(source), resources)
                    staged_binary = runtime_smoke_test.stage_runtime_copy(source, root / f"stage-{index}")
                    staged_contents = staged_binary.parent.parent
                    self.assertEqual(staged_binary.read_bytes(), b"runtime")
                    self.assertEqual((staged_contents / "Frameworks/libFunke-Engine.dylib").read_bytes(), b"engine")
                    self.assertEqual((staged_contents / "Info.plist").read_bytes(), b"bundle metadata")
                    staged_resources = staged_contents / "Resources"
                    self.assertTrue((staged_resources / binary.name).is_symlink())
                    self.assertEqual((staged_resources / binary.name).resolve(), staged_binary)
                    self.assertTrue((staged_resources / "project.json").is_file())
                    self.assertTrue((staged_resources / "Assets/Scenes/SampleScene.scene").is_file())
                    self.assertEqual((staged_resources / "FunkeAssets/keep.txt").read_text(encoding="utf-8"), "original")
            self.assertFalse((resources / "project.json").exists())
            self.assertFalse((binary.parent / "project.json").exists())

            args = mock.Mock(binary=alias, require_scripting=True, expect_render_init_failure=False, timeout=1)
            output = "\n".join((*runtime_smoke_test.REQUIRED_MARKERS, "Core assembly loaded:"))
            with mock.patch.object(runtime_smoke_test, "parse_args", return_value=args), \
                    mock.patch.object(runtime_smoke_test, "run_runtime", return_value=(0, output)) as launch, \
                    mock.patch.object(runtime_smoke_test, "log_snapshot", return_value=(None, 0)), \
                    redirect_stdout(StringIO()), redirect_stderr(StringIO()):
                self.assertEqual(runtime_smoke_test.main(), 0)
            launch.assert_called_once()

    def test_runtime_harness_uses_a_unicode_staging_path(self) -> None:
        script = SMOKE_SCRIPT_PATH.read_text(encoding="utf-8")
        self.assertIn('prefix="Funke Runtime Smoke Prüfung "', script)

    def test_staging_never_mutates_the_supplied_runtime_payload(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            source = root / "source" / "Funke-Runtime"
            source_assets = source / "Assets"
            source_assets.mkdir(parents=True)
            binary = source / runtime_smoke_test.RUNTIME_NAME
            binary.write_bytes(b"runtime")
            sentinel = source_assets / "keep.txt"
            sentinel.write_text("original\n", encoding="utf-8")

            staged_binary = runtime_smoke_test.stage_runtime_copy(binary, root / "stage")

            self.assertEqual(binary.read_bytes(), b"runtime")
            self.assertEqual(sentinel.read_text(encoding="utf-8"), "original\n")
            self.assertTrue((staged_binary.parent / "project.json").is_file())
            self.assertTrue((staged_binary.parent / "Assets/Scenes/SampleScene.scene").is_file())
            project = json.loads((staged_binary.parent / "project.json").read_text(encoding="utf-8"))
            self.assertEqual(project["projectFormatVersion"], 1)
            self.assertEqual(project["assetSerializationFormat"], "Json")


class ReleaseSigningScriptTests(unittest.TestCase):
    def test_machine_certificate_store_is_forwarded_to_signtool(self) -> None:
        script = BUILD_WINDOWS_SCRIPT.read_text(encoding="utf-8")
        self.assertIn('@{ Path = "Cert:\\LocalMachine\\My"; UseMachineStore = $true }', script)
        self.assertIn('$arguments += "/sm"', script)
        self.assertIn('-UseMachineStore:$useMachineStore', script)

    def test_required_checksum_signature_validates_certificate_trust(self) -> None:
        script = VERIFY_RELEASE_SCRIPT.read_text(encoding="utf-8")
        self.assertIn(
            '$verifySignatureOnly = -not $RequireSignature -or [bool]$ExpectedSignerThumbprint',
            script,
        )
        self.assertIn('$signedCms.CheckSignature($verifySignatureOnly)', script)

    def test_ci_verifies_the_final_bundle_and_installer_against_the_pinned_publisher(self) -> None:
        workflow = (REPO_ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        self.assertIn("FUNKE_SIGNING_PUBLISHER variable", workflow)
        for step in ("Verify Release Checksum and Signature", "Verify Installer Checksum and Signature"):
            body = workflow[workflow.index(f"- name: {step}"):]
            body = body[:body.index("\n      - name:", 1)]
            self.assertIn("scripts/VerifyRelease.ps1 @arguments", body)
            self.assertIn("$arguments.RequireSignature = $true", body)
            self.assertIn("$arguments.ExpectedPublisher = '${{ vars.FUNKE_SIGNING_PUBLISHER }}'", body)
        # The installer check runs after the last step that could touch the setup and before its upload.
        self.assertLess(workflow.index("Verify Installer Selection, Upgrade and Uninstall"),
                        workflow.index("Verify Installer Checksum and Signature"))
        self.assertLess(workflow.index("Verify Installer Checksum and Signature"),
                        workflow.index("- name: Upload Windows Installer"))


# Throwaway, untrusted test signer: created in memory, never imported into a certificate store.
SIGNED_FIXTURE_SCRIPT = r"""
param([string]$Root, [string]$SignTool)
$ErrorActionPreference = 'Stop'
function Write-Checksum([string]$Path) {
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText("$Path.sha256", "$hash  $([IO.Path]::GetFileName($Path))`n", [Text.UTF8Encoding]::new($false))
}
$rsa = [System.Security.Cryptography.RSA]::Create(2048)
$request = [System.Security.Cryptography.X509Certificates.CertificateRequest]::new('CN=Funke Test Signer (untrusted)', $rsa,
    [System.Security.Cryptography.HashAlgorithmName]::SHA256, [System.Security.Cryptography.RSASignaturePadding]::Pkcs1)
$usage = [System.Security.Cryptography.OidCollection]::new()
[void]$usage.Add([System.Security.Cryptography.Oid]::new('1.3.6.1.5.5.7.3.3'))
$request.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension]::new($usage, $false))
$certificate = $request.CreateSelfSigned([DateTimeOffset]::UtcNow.AddMinutes(-5), [DateTimeOffset]::UtcNow.AddHours(2))
$password = [guid]::NewGuid().ToString('N')
$pfx = Join-Path $Root 'signer.pfx'
[IO.File]::WriteAllBytes($pfx, $certificate.Export([System.Security.Cryptography.X509Certificates.X509ContentType]::Pfx, $password))
$signer = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new($pfx, $password)
try {
    foreach ($name in 'unsigned', 'signed', 'tampered') {
        New-Item -ItemType Directory (Join-Path $Root $name) | Out-Null
    }
    $unsigned = Join-Path $Root 'unsigned\FunkeSetup-0.0.0-Windows-x64.exe'
    Add-Type -TypeDefinition 'public static class FixtureProgram { public static int Main() { return 0; } }' `
        -OutputAssembly $unsigned -OutputType ConsoleApplication
    $signed = Join-Path $Root 'signed\FunkeSetup-0.0.0-Windows-x64.exe'
    Copy-Item $unsigned $signed
    & $SignTool sign /q /fd SHA256 /f $pfx /p $password $signed | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "signtool failed: $LASTEXITCODE" }
    $tampered = Join-Path $Root 'tampered\FunkeSetup-0.0.0-Windows-x64.exe'
    $bytes = [IO.File]::ReadAllBytes($signed)
    $bytes[0x400] = $bytes[0x400] -bxor 0xFF
    [IO.File]::WriteAllBytes($tampered, $bytes)
    foreach ($path in $unsigned, $signed, $tampered) { Write-Checksum $path }

    $zip = Join-Path $Root 'Funke-Editor-0.0.0-Windows-x64.zip'
    [byte[]]$emptyZip = @(80, 75, 5, 6) + @(0) * 18
    [IO.File]::WriteAllBytes($zip, $emptyZip)
    Write-Checksum $zip
    try { Add-Type -AssemblyName System.Security.Cryptography.Pkcs -ErrorAction Stop } catch { Add-Type -AssemblyName System.Security }
    $cms = [System.Security.Cryptography.Pkcs.SignedCms]::new(
        [System.Security.Cryptography.Pkcs.ContentInfo]::new([IO.File]::ReadAllBytes("$zip.sha256")), $true)
    $cmsSigner = [System.Security.Cryptography.Pkcs.CmsSigner]::new($signer)
    $cmsSigner.IncludeOption = [System.Security.Cryptography.X509Certificates.X509IncludeOption]::EndCertOnly
    $cms.ComputeSignature($cmsSigner)
    [IO.File]::WriteAllBytes("$zip.sha256.p7s", $cms.Encode())
    $certificate.Thumbprint
}
finally {
    $signer.Dispose()
    Remove-Item -LiteralPath $pfx -Force
}
"""


def powershell_environment() -> dict[str, str]:
    # A pwsh 7 parent leaks its PSModulePath, so Windows PowerShell 5.1 cannot autoload Get-FileHash.
    return {key: value for key, value in os.environ.items() if key.upper() != "PSMODULEPATH"}


def find_signtool() -> Path | None:
    roots = [Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Windows Kits/10/bin"]
    candidates = sorted((path for root in roots if root.is_dir() for path in root.glob("*/x64/signtool.exe")), reverse=True)
    return candidates[0] if candidates else (Path(shutil.which("signtool")) if shutil.which("signtool") else None)


@unittest.skipUnless(sys.platform == "win32" and find_signtool(), "Authenticode checks need Windows and signtool")
class ReleaseSignatureVerificationTests(unittest.TestCase):
    """VerifyRelease.ps1 against real signatures from an untrusted test signer."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.temporary = tempfile.TemporaryDirectory(prefix="funke-release-signature-")
        cls.root = Path(cls.temporary.name)
        fixture = cls.root / "fixture.ps1"
        fixture.write_text(SIGNED_FIXTURE_SCRIPT, encoding="utf-8")
        result = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                                 "-File", str(fixture), "-Root", str(cls.root), "-SignTool", str(find_signtool())],
                                capture_output=True, text=True, errors="replace", timeout=120,
                                env=powershell_environment())
        if result.returncode:
            cls.temporary.cleanup()
            raise AssertionError(result.stdout + result.stderr)
        cls.thumbprint = result.stdout.strip().splitlines()[-1]
        cls.hosts = [host for host in ("powershell.exe", shutil.which("pwsh")) if host]

    @classmethod
    def tearDownClass(cls) -> None:
        cls.temporary.cleanup()

    def verify(self, artifact: str, *arguments: str, checksum: str | None = None) -> list[subprocess.CompletedProcess]:
        path = self.root / artifact
        results = []
        for host in self.hosts:
            results.append(subprocess.run(
                [host, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(VERIFY_RELEASE_SCRIPT),
                 "-ArchivePath", str(path), "-ChecksumPath", checksum or f"{path}.sha256", *arguments],
                capture_output=True, text=True, errors="replace", timeout=60, env=powershell_environment()))
        return results

    def assert_rejected(self, message: str, artifact: str, *arguments: str, checksum: str | None = None) -> None:
        for result in self.verify(artifact, *arguments, checksum=checksum):
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn(message, re.sub(r"\s+", " ", result.stdout + result.stderr))

    def assert_accepted(self, label: str, artifact: str, *arguments: str) -> None:
        for result in self.verify(artifact, *arguments):
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(label, result.stdout)

    def test_unsigned_installer_stays_visibly_unsigned(self) -> None:
        self.assert_accepted("UNSIGNED test artifact", "unsigned/FunkeSetup-0.0.0-Windows-x64.exe")

    def test_unsigned_installer_cannot_pass_as_signed_release(self) -> None:
        self.assert_rejected("release artifact is unsigned", "unsigned/FunkeSetup-0.0.0-Windows-x64.exe",
                             "-RequireSignature", "-ExpectedPublisher", "Funke Release")

    def test_public_release_check_must_pin_the_signer(self) -> None:
        # Otherwise any locally trusted test certificate would pass as the release signer.
        for artifact in ("signed/FunkeSetup-0.0.0-Windows-x64.exe", "Funke-Editor-0.0.0-Windows-x64.zip"):
            self.assert_rejected("Release signing is blocked", artifact, "-RequireSignature")

    def test_untrusted_test_signature_cannot_pass_as_public_release(self) -> None:
        installer = "signed/FunkeSetup-0.0.0-Windows-x64.exe"
        self.assert_rejected("not trusted for a public release", installer, "-RequireSignature",
                             "-ExpectedPublisher", "Funke Test Signer (untrusted)")
        self.assert_rejected("not trusted for a public release", installer, "-RequireSignature",
                             "-ExpectedSignerThumbprint", self.thumbprint)
        self.assert_accepted("untrusted Authenticode", installer)

    def test_unexpected_publisher_is_rejected(self) -> None:
        self.assert_rejected("is not the expected publisher", "signed/FunkeSetup-0.0.0-Windows-x64.exe",
                             "-ExpectedPublisher", "Funke Release")

    def test_modification_after_signing_is_detected(self) -> None:
        installer = "tampered/FunkeSetup-0.0.0-Windows-x64.exe"
        self.assert_rejected("modified after signing", installer)
        self.assert_rejected("SHA-256 mismatch", installer,
                             checksum=str(self.root / "signed/FunkeSetup-0.0.0-Windows-x64.exe.sha256"))

    def test_detached_checksum_signature_needs_trust_or_the_pinned_signer(self) -> None:
        archive = "Funke-Editor-0.0.0-Windows-x64.zip"
        self.assert_accepted("checksum signature by CN=Funke Test Signer", archive, "-RequireSignature",
                             "-ExpectedSignerThumbprint", self.thumbprint)
        for result in self.verify(archive, "-RequireSignature"):
            self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assert_rejected("does not match the expected release signer", archive,
                             "-ExpectedSignerThumbprint", "A" * 40)

    def test_rewritten_checksum_breaks_the_detached_signature(self) -> None:
        archive = self.root / "Funke-Editor-0.0.0-Windows-x64.zip"
        forged = self.root / "forged.sha256"
        copy = self.root / "forged" / archive.name
        copy.parent.mkdir(exist_ok=True)
        copy.write_bytes(archive.read_bytes() + b"tampered")
        forged.write_text(hashlib.sha256(copy.read_bytes()).hexdigest() + "  " + archive.name + "\n", encoding="utf-8")
        shutil.copyfile(f"{archive}.sha256.p7s", f"{forged}.p7s")
        for result in self.verify(f"forged/{archive.name}", "-ExpectedSignerThumbprint", self.thumbprint,
                                  checksum=str(forged)):
            self.assertNotEqual(result.returncode, 0, result.stdout)

    def test_required_detached_signature_must_exist(self) -> None:
        archive = self.root / "unsigned-zip" / "Funke-Editor-0.0.0-Windows-x64.zip"
        archive.parent.mkdir(exist_ok=True)
        shutil.copyfile(self.root / archive.name, archive)
        shutil.copyfile(self.root / (archive.name + ".sha256"), str(archive) + ".sha256")
        self.assert_rejected("Detached checksum signature is required but missing",
                             "unsigned-zip/Funke-Editor-0.0.0-Windows-x64.zip", "-RequireSignature",
                             "-ExpectedPublisher", "Funke Release")


class ModuleProfileSourceTests(unittest.TestCase):
    def test_custom_profiles_only_accept_core_or_complete_application_surface(self) -> None:
        premake = ROOT_PREMAKE.read_text(encoding="utf-8")
        readme = ENGINE_README.read_text(encoding="utf-8")
        setup = SETUP_SCRIPT.read_text(encoding="utf-8")
        editor_closure = premake.index("if modules.Editor then")
        dependency_gate = premake.index(
            'if profile == "custom" and modules.Scripting and not modules.Editor then'
        )
        partial_gate = premake.index(
            'if profile == "custom"\n'
            "        and (modules.Render or modules.Audio or modules.Physics or modules.Scripting)"
        )
        self.assertGreater(dependency_gate, editor_closure)
        self.assertGreater(partial_gate, dependency_gate)
        self.assertIn(
            "--with-scripting requires --with-editor in a custom module profile",
            premake,
        )
        self.assertIn(
            "Partial custom module profiles are not supported; use --module-profile=core or add --with-editor",
            premake,
        )
        self.assertIn(
            "--module-profile=custom --with-editor",
            readme,
        )
        self.assertNotIn(
            "--module-profile=custom --with-render --with-audio",
            readme,
        )
        self.assertIn(
            "Partial custom combinations fail during project generation.",
            readme,
        )
        self.assertIn(
            '"(core-equivalent) or --with-editor for the complete application surface."',
            setup,
        )


class ModularStorageSourceTests(unittest.TestCase):
    def test_storage_api_has_exactly_one_definition(self) -> None:
        header = STORAGE_HEADER.read_text(encoding="utf-8")
        storage = STORAGE_SOURCE.read_text(encoding="utf-8")
        full = FULL_SERIALIZER.read_text(encoding="utf-8")
        declared = set(re.findall(r"FUNKE_API\s+bool\s+(\w+)\s*\(", header))
        self.assertEqual(
            declared,
            {
                "BeginBinaryScene",
                "IsBinaryData",
                "ReadNextBinaryEntity",
                "ReadRootFromBytes",
                "ReadRootFromFile",
                "WriteRootToFile",
            },
        )
        for name in declared:
            definition = rf"(?m)^\s*(?:FUNKE_API\s+)?bool\s+{name}\s*\("
            self.assertRegex(storage, definition)
            # A second copy in the full serializer drifted before; keep the codec in one file.
            self.assertNotRegex(full, definition)
        self.assertNotIn("namespace SceneSerializerStorage", full)

    def test_storage_builds_in_every_profile(self) -> None:
        storage = STORAGE_SOURCE.read_text(encoding="utf-8")
        premake = ENGINE_PREMAKE.read_text(encoding="utf-8")
        self.assertNotRegex(storage, r"(?m)^#if\b")
        self.assertNotIn("SceneSerializerStorage.cpp", premake)
        gate = re.search(
            r'RemoveFilesUnlessModulesEnabled\(\{\s*"Render"\s*,\s*"Audio"\s*,\s*'
            r'"Scripting"\s*\}\s*,\s*\{(?P<files>.*?)\}\s*\)',
            premake,
            re.DOTALL,
        )
        self.assertIsNotNone(gate)
        self.assertIn('"src/Serialization/SceneSerializer.cpp"', gate.group("files"))

    def test_scripting_data_assets_use_only_the_storage_surface(self) -> None:
        source = DATA_ASSET_MANAGER.read_text(encoding="utf-8")
        storage = STORAGE_SOURCE.read_text(encoding="utf-8")
        self.assertIn('#include "Serialization/SceneSerializerStorage.hpp"', source)
        self.assertNotIn("SceneSerializerShared.hpp", source)
        self.assertRegex(
            source,
            r'(?s)#if FUNKE_WITH_APPLICATION\s+#include "Project/FunkeProject.hpp".*?'
            r'#include "Core/Application.hpp"\s+#endif',
        )
        self.assertRegex(
            source,
            r'#if !FUNKE_WITH_APPLICATION\s+return SceneSerializationFormat::Binary;\s+#else',
        )
        self.assertNotIn("SceneSerializerShared.hpp", storage)
        self.assertNotIn('#include "Audio/', storage)
        self.assertNotIn('#include "Graphics/', storage)


if __name__ == "__main__":
    unittest.main()
