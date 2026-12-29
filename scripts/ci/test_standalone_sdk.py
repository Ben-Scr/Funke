"""Fast tests for the standalone gate; no engine, SDK or graphical session required."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from unittest.mock import Mock, patch

import standalone_sdk_test as gate


class TrimRestoreTests(unittest.TestCase):
    def test_only_the_trimmer_can_restore_the_required_runtime_packs(self):
        with tempfile.TemporaryDirectory() as root:
            project = Path(root)
            offline = project / "NuGet.Config"
            offline.write_text("<configuration><packageSources><clear/></packageSources></configuration>")
            gate.configure_trim_restore(project)
            config = project / ".funke/build/dotnet-trim/NuGet.Config"
            self.assertEqual(set(project.rglob("NuGet.Config")), {offline, config})
            self.assertIsNone(ET.parse(offline).find("packageSources/add"))
            policy = ET.parse(config)
            sources = policy.findall("packageSources/add")
            self.assertEqual([s.get("value") for s in sources], ["https://api.nuget.org/v3/index.json"])
            mapping = policy.find("packageSourceMapping/packageSource")
            self.assertEqual(mapping.get("key"), sources[0].get("key"))
            self.assertEqual({p.get("pattern") for p in mapping}, {
                "Microsoft.NET.ILLink.Tasks", "Microsoft.NETCore.App.Runtime.win-x64",
                "Microsoft.WindowsDesktop.App.Runtime.win-x64", "Microsoft.AspNetCore.App.Runtime.win-x64",
            })


class EditorReadinessTests(unittest.TestCase):
    def setUp(self):
        self.editor = Mock(pid=42)
        self.editor.poll.return_value = None
        self.now = 0.0
        self.clock = patch.object(gate.time, "monotonic", side_effect=lambda: self.now)
        self.sleep = patch.object(gate.time, "sleep", side_effect=self.advance)
        self.clock.start()
        self.sleep.start()
        self.addCleanup(self.clock.stop)
        self.addCleanup(self.sleep.stop)
        self.ready = {"pid": 42, "state": "edit", "busy": None, "frame": 12}

    def advance(self, seconds):
        self.now += seconds

    def test_waits_for_explicit_ready_state_after_slow_start(self):
        query = Mock(side_effect=[
            (0, self.ready | {"busy": "the editor is still loading"}),
            (3, {"busy": True, "code": "busy_or_timeout", "error": "busy: the editor is still loading"}),
            (0, self.ready)])
        self.assertEqual(self.ready, gate.wait_for_editor_ready(self.editor, query, 5))
        self.assertEqual(3, query.call_count)
        self.assertGreater(self.now, 0)

    def test_permanently_busy_editor_times_out_with_last_status(self):
        query = Mock(return_value=(0, self.ready | {"busy": "the editor is still loading"}))
        with self.assertRaisesRegex(RuntimeError, "readiness timeout.*still loading"):
            gate.wait_for_editor_ready(self.editor, query, 0.25)
        self.assertLessEqual(self.now, 0.25)
        self.assertLessEqual(query.call_count, 3)

    def test_process_exit_is_not_retried(self):
        query = Mock()
        self.editor.poll.return_value = 1
        with self.assertRaisesRegex(RuntimeError, "pid 42 exited"):
            gate.wait_for_editor_ready(self.editor, query, 5)
        query.assert_not_called()

    def test_failure_timeout_or_invalid_status_is_not_retried(self):
        cases = [(1, {"error": "compiler failed"}),
                 (3, {"busy": True, "code": "busy_or_timeout", "error": "timeout: request abandoned"}),
                 (0, self.ready | {"pid": 43}), (0, {"pid": 42, "state": "edit"}), (0, [])]
        for response in cases:
            with self.subTest(response=response):
                query = Mock(return_value=response)
                with self.assertRaises(RuntimeError):
                    gate.wait_for_editor_ready(self.editor, query, 5)
                query.assert_called_once()

    def test_status_after_deadline_cannot_pass(self):
        def query(budget):
            self.advance(budget)
            return 0, self.ready
        with self.assertRaisesRegex(RuntimeError, "readiness timeout"):
            gate.wait_for_editor_ready(self.editor, query, 0.25)


class StandaloneTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="Funke-Standalone-Unitprüfung-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def test_export_hash_binds_relative_paths_and_bytes_across_relocation(self):
        source = self.root / "Export"
        source.mkdir()
        (source / "ä").write_bytes(b"second")
        (source / "A").write_bytes(b"first")
        manifest = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n"
                           for name, data in [("A", b"first"), ("ä", b"second")])
        expected = hashlib.sha256(manifest.encode("utf-8")).hexdigest()
        self.assertEqual(gate.export_sha256(source), expected)
        moved = source.rename(self.root / "Moved Ü")
        self.assertEqual(gate.export_sha256(moved), expected)
        (moved / "A").write_bytes(b"other")
        self.assertNotEqual(gate.export_sha256(moved), expected)
        (moved / "A").write_bytes(b"first")
        (moved / "A").rename(moved / "B")
        self.assertNotEqual(gate.export_sha256(moved), expected)

    def install(self):
        install = self.root / "installation"
        manifest = {"schemaVersion": 1, "engineVersion": "1.0.0", "platform": "windows", "architecture": "x86_64",
                    "capabilities": {"managedProjects": True, "nativeDevelopment": False, "sourceBuild": False},
                    "runtimes": {"Development": "Runtime-Development", "Release": "Runtime-Dist"}}
        files = ["funke.exe", "Funke-Launcher.exe", "Funke-Editor.exe", "Funke-Engine.dll", "EngineSDK/premake5.exe"]
        files += ["EngineSDK/premake/" + name + ".lua" for name in
                  ("project-packages", "package-loader", "architecture", "compat", "fix_csharp_platforms")]
        managed = ("Funke-ScriptCore.dll", "Funke-ScriptCore.deps.json", "Funke-ScriptCore.runtimeconfig.json")
        files += ["EngineSDK/Funke-ScriptCore/" + name for name in managed]
        for folder in manifest["runtimes"].values():
            files += ["EngineSDK/" + folder + "/" + name for name in
                      ("Funke-Runtime.exe", "Funke-Engine.dll", "SDL3.dll", "nethost.dll", *managed)]
        for name in files:
            path = install / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("fixture", encoding="utf-8")
        (install / "EngineSDK/templates").mkdir()
        (install / "EngineSDK/FunkeSDK.json").write_text(json.dumps(manifest), encoding="utf-8")
        return install, manifest

    def test_valid_binary_payload_allows_managed_package_source_and_premake(self):
        install, manifest = self.install()
        source = install / "EngineSDK/packages/Fixture/Source/Probe.cs"
        source.parent.mkdir(parents=True)
        source.write_text("managed package source", encoding="utf-8")
        actual, inventory = gate.validate_installation(install)
        self.assertEqual(manifest, actual)
        self.assertIn("EngineSDK/premake5.exe", inventory)
        self.assertIn(source.relative_to(install).as_posix(), inventory)

    def test_manifest_rejects_invalid_schema_capability_and_runtime(self):
        install, manifest = self.install()
        cases = [[], manifest | {"schemaVersion": True}, manifest | {"schemaVersion": 2},
                 manifest | {"engineVersion": " "}, manifest | {"capabilities": []},
                 manifest | {"capabilities": manifest["capabilities"] | {"sourceBuild": True}},
                 manifest | {"capabilities": manifest["capabilities"] | {"nativeDevelopment": True}},
                 manifest | {"capabilities": manifest["capabilities"] | {"managedProjects": 1}},
                 manifest | {"runtimes": []}, manifest | {"runtimes": {"Release": "../escape"}}]
        for invalid in cases:
            with self.subTest(manifest=invalid):
                (install / "EngineSDK/FunkeSDK.json").write_text(json.dumps(invalid), encoding="utf-8")
                with self.assertRaises(ValueError):
                    gate.validate_installation(install)

    def test_runtime_missing_managed_host_metadata_is_rejected(self):
        install, _ = self.install()
        (install / "EngineSDK/Runtime-Dist/Funke-ScriptCore.runtimeconfig.json").unlink()
        with self.assertRaisesRegex(ValueError, "Incomplete runtime"):
            gate.validate_installation(install)

    def test_missing_launcher_is_rejected_before_running(self):
        install, _ = self.install()
        (install / "Funke-Launcher.exe").unlink()
        with self.assertRaisesRegex(ValueError, "Funke-Launcher.exe"):
            gate.validate_installation(install)

    def test_sdk_version_requires_stable_10_0_feature_band(self):
        for version in ("9.0.315", "10.0.99", "10.1.100", "11.0.100", "10.0.100-preview.1", "10.0.303-rc.2"):
            with self.subTest(version=version):
                self.assertIsNone(gate.stable_dotnet10_sdk(version + " [C:/dotnet/sdk]"))
        self.assertEqual("10.0.100", gate.stable_dotnet10_sdk("9.0.315 [C:/dotnet/sdk]\n10.0.100 [C:/dotnet/sdk]"))
        self.assertEqual("10.0.303", gate.stable_dotnet10_sdk("10.0.303 [C:/dotnet/sdk]\n10.0.203 [C:/dotnet/sdk]\n11.0.100 [C:/dotnet/sdk]"))

    def test_binary_payload_rejects_source_and_native_tools(self):
        install, _ = self.install()
        for relative in ("EngineSDK/Funke-Engine/src/A.cpp", "EngineSDK/External/entt/include.h",
                         "EngineSDK/Funke-ScriptCore/Source/A.cs", "EngineSDK/Funke-ScriptCore/Funke-ScriptCore.csproj",
                         "EngineSDK/bin/Debug/Funke-Engine.lib", "EngineSDK/premake5.lua", "Tools/MSBuild.exe", "git.cmd"):
            with self.subTest(path=relative):
                path = install / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("forbidden", encoding="utf-8")
                with self.assertRaises(ValueError):
                    gate.installation_inventory(install)
                path.unlink()
                parent = path.parent
                while parent != install and not list(parent.iterdir()):
                    parent.rmdir()
                    parent = parent.parent

    def test_payload_rejects_symlink_even_when_target_inside(self):
        install, _ = self.install()
        try:
            (install / "linked.exe").symlink_to(install / "funke.exe")
        except OSError as error:
            self.skipTest(f"Host does not permit symlinks: {error}")
        with self.assertRaisesRegex(ValueError, "Links/reparse"):
            gate.installation_inventory(install)

    def test_relative_runtime_paths_cannot_escape_or_alias_root(self):
        (self.root / "Runtime").mkdir()
        for value in (None, "", ".", "..", "../Runtime", "Runtime/../Runtime", "Runtime//child",
                      "Runtime/./child", "/Runtime", "C:/Runtime", "Runtime\\child", "Runtime:stream"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                gate.sdk_relative(self.root, value)
        self.assertEqual(self.root / "Runtime", gate.sdk_relative(self.root, "Runtime"))

    def test_work_directory_must_be_outside_repository_and_install(self):
        repository = self.root / "repository"
        with self.assertRaises(ValueError):
            gate.require_external(repository / ".." / "repository" / "tmp", [repository])
        gate.require_external(self.root / "repository-other", [repository])

    def test_environment_discards_ambient_roots_toolchains_and_user_profile(self):
        base = dict(os.environ) | {"FUNKE_ENGINE_ROOT": "old-engine", "FUNKE_HOME": "old-home",
            "MSBuildSDKsPath": "native-msbuild", "VSINSTALLDIR": "vs", "PATH": "inherited-tools",
            "NUGET_PACKAGES": "shared-cache", "USERPROFILE": "real-user", "DOTNET_ROOT": "wrong-dotnet",
            "ProgramFiles(x86)": "C:/Program Files (x86)", "ProgramData": "C:/ProgramData", "SystemDrive": "C:"}
        dotnet, guards = self.root / "sdk/dotnet.exe", self.root / "guards"
        env = gate.child_environment(base, self.root, dotnet, guards)
        self.assertEqual(["FUNKE_USER_DATA_ROOT"], [key for key in env if key.startswith("FUNKE_")])
        self.assertEqual(str(self.root / "funke-user-data"), env["FUNKE_USER_DATA_ROOT"])
        self.assertNotIn("MSBuildSDKsPath", env)
        self.assertNotIn("VSINSTALLDIR", env)
        self.assertNotIn("inherited-tools", env["PATH"])
        for key in ("ProgramFiles(x86)", "ProgramData", "SystemDrive"):
            self.assertEqual(base[key], env[key])
        self.assertEqual(str(self.root / "user"), env["USERPROFILE"])
        self.assertEqual(str(dotnet.parent), env["DOTNET_ROOT"])
        # Without this, the first dotnet run adds the temporary profile to the real user PATH.
        self.assertEqual("false", env["DOTNET_ADD_GLOBAL_TOOLS_TO_PATH"])
        player = gate.child_environment(base, self.root, dotnet, guards, player=True)
        self.assertNotIn(str(dotnet.parent), player["PATH"].split(os.pathsep))
        self.assertFalse(Path(player["DOTNET_ROOT"]).exists())

    def test_generated_project_rejects_source_project_and_absolute_repository_reference(self):
        project = self.root / "project"
        project.mkdir()
        generated = project / "Package.csproj"
        for text in ("<ProjectReference Include='Funke-ScriptCore.csproj' />",
                     "<HintPath>" + str(self.root / "repo/bin/Funke-ScriptCore.dll") + "</HintPath>"):
            generated.write_text(text, encoding="utf-8")
            with self.subTest(reference=text), self.assertRaises(ValueError):
                gate.check_references(project, [self.root / "repo"])
        generated.write_text("<HintPath>../../EngineSDK/Funke-ScriptCore/Funke-ScriptCore.dll</HintPath>", encoding="utf-8")
        gate.check_references(project, [self.root / "repo"])

    def test_generated_project_rejects_aliased_absolute_repository_reference(self):
        repository = self.root / "repository"
        repository.mkdir()
        alias = self.root / "alias"
        if os.name == "nt":
            result = subprocess.run([os.environ.get("COMSPEC", "cmd.exe"), "/d", "/c", "mklink", "/J",
                                     str(alias), str(repository)], capture_output=True, text=True, errors="replace",
                                    timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.addCleanup(os.rmdir, alias)
        else:
            alias.symlink_to(repository, target_is_directory=True)
            self.addCleanup(alias.unlink)
        project = self.root / "project"
        project.mkdir()
        generated = project / "Package.csproj"
        generated.write_text("<HintPath>" + str(alias / "bin/Funke-ScriptCore.dll") + "</HintPath>", encoding="utf-8")
        for forbidden in (repository, alias):
            with self.subTest(forbidden=forbidden), self.assertRaises(ValueError):
                gate.check_references(project, [forbidden])

    def harness(self):
        root = self.root / "work"
        root.mkdir()
        env = gate.child_environment(dict(os.environ), root, Path(sys.executable), root / "guards")
        return gate.Harness(root, root / "evidence.json", env, 30)

    def test_json_stdout_is_separate_from_native_diagnostics(self):
        harness = self.harness()
        diagnostic = "ERROR: SymInitialize FAILED with code 3221225476 (0xc0000004) | "
        command = [sys.executable, "-c", "import sys; print(" + repr(diagnostic)
                   + ", file=sys.stderr); print('{\"succeeded\":true}')"]
        result = harness.run("editor-recompile", command)
        self.assertEqual({"succeeded": True}, json.loads(result))
        phase = harness.evidence["phases"][-1]
        self.assertNotIn(diagnostic, Path(phase["log"]).read_text(encoding="utf-8"))
        self.assertIn(diagnostic, Path(phase["stderrLog"]).read_text(encoding="utf-8"))

    def test_every_json_command_rejects_stdout_noise_and_keeps_original_log(self):
        harness = self.harness()
        for output in ('diagnostic\n{}', '{}\ntrailing', ''):
            with self.subTest(output=output), self.assertRaisesRegex(RuntimeError, "pure JSON"):
                harness.run("editor-play", [sys.executable, "-c", "print(" + repr(output) + ")", "--json"])
            self.assertEqual(output + "\n", Path(harness.evidence["phases"][-1]["log"]).read_text(encoding="utf-8"))
        harness.run("editor-stop", [sys.executable, "-c", "print('{}')", "--json"])
        self.assertEqual("passed", harness.evidence["phases"][-1]["jsonStdout"])

    def test_fatal_stderr_is_still_rejected_with_successful_json_stdout(self):
        harness = self.harness()
        with self.assertRaisesRegex(RuntimeError, "error marker"):
            harness.run("editor-recompile", [sys.executable, "-c",
                "import sys; print('interop mismatch', file=sys.stderr); print('{\"succeeded\":true}')"])
        self.assertEqual(0, harness.evidence["phases"][-1]["exitCode"])

    def test_invalid_utf8_in_json_string_is_rejected(self):
        harness = self.harness()
        with self.assertRaisesRegex(RuntimeError, "invalid UTF-8"):
            harness.run("bad-json", [sys.executable, "-c",
                """import sys; sys.stdout.buffer.write(b'{"key":"' + bytes([255]) + b'"}')""", "--json"])

    def test_nonzero_child_and_timeout_preserve_structured_evidence(self):
        harness = self.harness()
        with self.assertRaisesRegex(RuntimeError, "failed"):
            harness.run("failure", [sys.executable, "-c", "raise SystemExit(7)"])
        evidence = json.loads(harness.report.read_text(encoding="utf-8"))
        self.assertEqual(7, evidence["phases"][0]["exitCode"])
        with self.assertRaisesRegex(RuntimeError, "timeout"):
            harness.run("timeout", [sys.executable, "-c", "import time; time.sleep(20)"], timeout=0.1)
        evidence = json.loads(harness.report.read_text(encoding="utf-8"))
        self.assertTrue(evidence["phases"][1]["timedOut"])
        self.assertTrue(Path(evidence["phases"][1]["log"]).is_file())

    def test_forbidden_tool_log_and_managed_marker_are_mandatory_evidence(self):
        harness = self.harness()
        harness.assert_no_tools()
        Path(harness.env["STANDALONE_TOOL_LOG"]).write_text('{"tool":"git.exe"}', encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "forbidden native tool"):
            harness.assert_no_tools()
        marker = self.root / "probe.txt"
        with self.assertRaises(RuntimeError):
            gate.require_marker(marker, "V2|Release|package-ok")
        marker.write_text("V1|Release|package-ok", encoding="utf-8")
        with self.assertRaises(RuntimeError):
            gate.require_marker(marker, "V2|Release|package-ok")
        marker.write_text("V2|Release|package-ok", encoding="utf-8")
        gate.require_marker(marker, "V2|Release|package-ok")

    def test_abi_mismatch_rejects_even_successful_process_exit(self):
        harness = self.harness()
        with self.assertRaisesRegex(RuntimeError, "error marker"):
            harness.run("abi-mismatch", [sys.executable, "-c", "print('Application was compiled against other engine headers')"])
        self.assertEqual(0, harness.evidence["phases"][-1]["exitCode"])

    def test_package_compilation_requires_generated_project_and_result(self):
        project = self.root / "project"
        harness = Mock()
        dotnet = self.root / "sdk/dotnet.exe"
        with self.assertRaisesRegex(RuntimeError, "did not generate"):
            gate.build_managed_packages(harness, dotnet, project)
        harness.run.assert_not_called()
        generated = project / ".funke/build/packages/generated/Pkg.Standalone.ManagedProbe/Pkg.Standalone.ManagedProbe.csproj"
        generated.parent.mkdir(parents=True)
        generated.write_text("<Project />", encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "produced no expected DLL"):
            gate.build_managed_packages(harness, dotnet, project)
        command = harness.run.call_args.args[1]
        self.assertEqual([str(dotnet), "build", str(generated)], command[:3])
        self.assertIn("Release", command)
        self.assertIn("-p:Platform=x64", command)

    def test_report_retries_windows_reader_conflicts_without_exposing_partial_json(self):
        report = self.root / "evidence.json"
        report.write_text('{"status":"old"}', encoding="utf-8")
        original_replace = Path.replace
        attempts = []

        def replace(source, destination):
            attempts.append(source)
            self.assertEqual({"status": "old"}, json.loads(report.read_text(encoding="utf-8")))
            if len(attempts) < 3:
                error = PermissionError("temporary Windows reader conflict")
                error.winerror = 32 if len(attempts) == 1 else 5
                raise error
            return original_replace(source, destination)

        with patch.object(Path, "replace", replace), patch.object(gate.time, "sleep") as sleep:
            gate.atomic_write_json(report, {"status": "new", "complete": [1, 2, 3]})
        self.assertEqual(3, len(attempts))
        self.assertEqual([0.025, 0.05], [call.args[0] for call in sleep.call_args_list])
        self.assertEqual({"status": "new", "complete": [1, 2, 3]}, json.loads(report.read_text(encoding="utf-8")))
        self.assertEqual([], list(self.root.glob("*.tmp")))

    def test_report_persistent_sharing_failure_has_bounded_retries_and_preserves_previous_report(self):
        report = self.root / "evidence.json"
        report.write_text('{"status":"old"}', encoding="utf-8")
        error = PermissionError("persistent Windows reader conflict")
        error.winerror = 33
        with patch.object(Path, "replace", side_effect=error) as replace, patch.object(gate.time, "sleep") as sleep:
            with self.assertRaises(PermissionError):
                gate.atomic_write_json(report, {"status": "new"})
        self.assertEqual(len(gate.REPORT_RETRY_DELAYS) + 1, replace.call_count)
        self.assertEqual(len(gate.REPORT_RETRY_DELAYS), sleep.call_count)
        self.assertLess(sum(call.args[0] for call in sleep.call_args_list), 2)
        self.assertEqual({"status": "old"}, json.loads(report.read_text(encoding="utf-8")))
        self.assertEqual([], list(self.root.glob("*.tmp")))

    def test_report_other_io_errors_fail_immediately(self):
        error = OSError("disk full")
        error.winerror = 112
        with patch.object(Path, "replace", side_effect=error) as replace, patch.object(gate.time, "sleep") as sleep:
            with self.assertRaises(OSError):
                gate.atomic_write_json(self.root / "evidence.json", {})
        replace.assert_called_once()
        sleep.assert_not_called()

    def test_editor_process_errors_fail_after_successful_bridge_and_both_script_revisions(self):
        harness = self.harness()
        project = self.root / "project"
        editor = Mock(pid=1234)
        editor.poll.return_value = None

        def bridge(label, command, **kwargs):
            harness.evidence["phases"].append({"name": label, "exitCode": 0})
            if command[2] == "status":
                return json.dumps({"pid": editor.pid, "state": "edit", "busy": None})
            if command[2] == "recompile":
                return '{"succeeded":true}'
            if command[2] == "play":
                script = (project / "Assets/Scripts/StandaloneProbe.cs").read_text(encoding="utf-8")
                revision = "V2" if '"V2|' in script else "V1"
                (harness.root / "editor-probe.txt").write_text(revision + "|editor|package-ok", encoding="utf-8")
            return "{}"

        for marker in ("WebGPU [Validation]", "interop mismatch", "was compiled against other engine headers"):
            def launch(*args, **kwargs):
                kwargs["stdout"].write((marker + "\n").encode("utf-8"))
                return editor
            with self.subTest(marker=marker), patch.object(gate.subprocess, "Popen", side_effect=launch), \
                    patch.object(harness, "run", side_effect=bridge), patch.object(gate, "kill_tree") as cleanup:
                with self.assertRaisesRegex(RuntimeError, "Editor emitted an error marker"):
                    gate.editor_roundtrip(harness, self.root / "install", project, False)
                cleanup.assert_called_once_with(editor)
                self.assertEqual("passed V1 and V2", harness.evidence["editor"]["editCompilePlay"])
                self.assertNotIn("processLog", harness.evidence["editor"])

    def test_process_log_scan_detects_marker_across_read_boundary(self):
        log = self.root / "editor.log"
        for marker in ("WebGPU [Validation]", "C# reload refused:"):
            with self.subTest(marker=marker):
                log.write_bytes(b"x" * (64 * 1024 - 8) + marker.encode("utf-8") + b"\n")
                with self.assertRaisesRegex(RuntimeError, "error marker"):
                    gate.require_clean_log(log, "Editor")
        log.write_text("V2|editor|package-ok\nNormal shutdown\n", encoding="utf-8")
        gate.require_clean_log(log, "Editor")

    def test_initial_bridge_query_cannot_exceed_shared_readiness_deadline(self):
        harness = self.harness()
        harness.timeout = 0.25
        editor = Mock(pid=42)
        editor.poll.return_value = None
        now = [0.0]
        budgets = []

        def query(label, command, **kwargs):
            budgets.append(kwargs["timeout"])
            now[0] += kwargs["timeout"]
            harness.evidence["phases"].append({"exitCode": 4})
            return '{}'

        with patch.object(gate.subprocess, "Popen", return_value=editor), \
                patch.object(gate.time, "monotonic", side_effect=lambda: now[0]), \
                patch.object(harness, "run", side_effect=query), patch.object(gate, "kill_tree") as cleanup:
            with self.assertRaisesRegex(RuntimeError, "bridge unavailable"):
                gate.editor_roundtrip(harness, self.root / "install", self.root / "project", False)
        self.assertEqual(budgets, [0.25])
        cleanup.assert_called_once_with(editor)


class SparseCheckoutTests(unittest.TestCase):
    def test_standalone_job_checks_out_every_repository_file_its_scripts_read(self):
        root = Path(__file__).resolve().parents[2]
        workflow = (root / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        job = workflow.split("\n  windows-standalone:\n", 1)[1]
        listed = job.split("sparse-checkout: |\n", 1)[1].split("sparse-checkout-cone-mode", 1)[0].split()
        for path in listed:
            self.assertTrue((root / path).exists(), path)
        needed = set()
        for script in (path for path in listed if path.endswith(".py")):
            text = (root / script).read_text(encoding="utf-8")
            needed.update(re.findall(r'parents\[2\] / "([^"]+)"', text))
            needed.update(f"scripts/ci/{name}.py" for name in re.findall(r"^(?:from|import) (\w+)", text, re.M)
                          if (root / f"scripts/ci/{name}.py").is_file())
        self.assertIn("Tests/Fixtures/PhysicsReflection", needed)
        self.assertEqual(set(), {path for path in needed if not any(path == entry or path.startswith(entry + "/") for entry in listed)})


if __name__ == "__main__":
    unittest.main()
