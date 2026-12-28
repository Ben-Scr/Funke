"""Smoke-test log discovery must match Platform::GetUserDataRoot()."""

from __future__ import annotations

import tempfile
import io
import contextlib
import os
import shlex
import subprocess
import unicodedata
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from scripts.ci import application_smoke_test, runtime_smoke_test, with_openbox


class OpenboxStartupTests(unittest.TestCase):
    def test_waits_for_startup_then_propagates_editor_status(self) -> None:
        command = ["editor with spaces", "--ci-smoke-test"]
        with patch.object(subprocess, "Popen") as start, patch.object(subprocess, "run") as client, \
                patch.object(with_openbox.time, "sleep") as pause:
            wm = start.return_value.__enter__.return_value
            wm.poll.return_value = None
            client.return_value.returncode = 17

            def signal_ready(_):
                client.assert_not_called()
                args = start.call_args.args[0]
                tool, marker = shlex.split(args[args.index("--startup") + 1])
                self.assertEqual(tool, "touch")
                Path(marker).touch()

            pause.side_effect = signal_ready
            self.assertEqual(with_openbox.run("openbox", command), 17)
            pause.assert_called_once()
            client.assert_called_once_with(command)
            wm.terminate.assert_called_once()

    def test_failed_or_stalled_openbox_never_launches_editor(self) -> None:
        for status in (0, 1, None):
            with self.subTest(status=status), patch.object(subprocess, "Popen") as start, \
                    patch.object(subprocess, "run") as client, contextlib.redirect_stderr(io.StringIO()) as errors:
                wm = start.return_value.__enter__.return_value
                wm.poll.return_value = wm.returncode = status
                self.assertEqual(with_openbox.run("openbox", ["editor"], timeout=0), 1)
                self.assertIn("Openbox", errors.getvalue())
                client.assert_not_called()
                if status is None:
                    wm.terminate.assert_called_once()


class ApplicationResourcePathTests(unittest.TestCase):
    def test_linux_launchers_use_xvfb_alone_and_editor_keeps_openbox(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "FunkeAssets").mkdir()
            for name in ("Funke-Launcher-Legacy", "Funke-Launcher", "Funke-Editor"):
                binary = root / name
                binary.touch()
                editor = name == "Funke-Editor"
                args = SimpleNamespace(binary=binary, working_directory=None, argument=[], editor_project=editor,
                                       timeout=1)
                process = Mock(returncode=0)
                process.communicate.return_value = (
                    f"{application_smoke_test.STABLE_MARKER}\n"
                    f"{application_smoke_test.RESOURCE_MARKER}'{root / 'FunkeAssets'}'\n"
                    "Editor CI smoke test opened project: CIEditorSmoke; scene: SampleScene", None)
                with self.subTest(name=name), \
                        patch.object(application_smoke_test, "parse_args", return_value=args), \
                        patch.object(application_smoke_test, "os", SimpleNamespace(name="posix", environ={})), \
                        patch.object(application_smoke_test.sys, "platform", "linux"), \
                        patch.object(application_smoke_test.shutil, "which", side_effect=lambda tool: tool), \
                        patch.object(application_smoke_test.subprocess, "Popen", return_value=process) as launch, \
                        contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as errors:
                    self.assertEqual(application_smoke_test.main(), 1 if editor else 0)
                    command = launch.call_args.args[0]
                    self.assertEqual(command[:2], ["xvfb-run", "-a"])
                    self.assertEqual("openbox" in command, editor)
                    if editor:
                        self.assertEqual(Path(command[3]).name, "with_openbox.py")
                        self.assertIn("Smoke test window is maximized", errors.getvalue())

    def test_timeout_reports_partial_output_and_only_new_installer_log_entries(self) -> None:
        with tempfile.TemporaryDirectory(prefix="Funke Prüfung ") as temporary:
            root = Path(temporary)
            binary = root / "Funke-Launcher-Legacy"
            binary.touch()
            (root / "FunkeAssets").mkdir()
            data = root / "Funke data"
            log = data / "Funke/Logs/Funke-Launcher-Legacy.log"
            log.parent.mkdir(parents=True)
            log.write_bytes(b"previous run\n")
            args = SimpleNamespace(binary=binary, working_directory=None, argument=[], editor_project=False, timeout=1)
            process = Mock()
            process.communicate.side_effect = subprocess.TimeoutExpired(str(binary), 1, output=b"startup\n")

            def stop(child):
                with log.open("ab") as stream:
                    stream.write(b"last native message\n")

            with patch.dict(os.environ, {"FUNKE_USER_DATA_ROOT": str(data), "FUNKE_LOG_FILE": ""}), \
                    patch.object(application_smoke_test, "parse_args", return_value=args), \
                    patch.object(application_smoke_test.subprocess, "Popen", return_value=process), \
                    patch.object(application_smoke_test, "terminate", side_effect=stop) as terminate, \
                    contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as errors:
                self.assertEqual(application_smoke_test.main(), 1)
                terminate.assert_called_once_with(process)
                self.assertIn("startup", errors.getvalue())
                self.assertIn("last native message", errors.getvalue())
                self.assertNotIn("previous run", errors.getvalue())

    def test_packaged_and_development_content_roots(self) -> None:
        with tempfile.TemporaryDirectory(prefix="Funke Prüfung ") as temporary:
            root = Path(temporary)
            binary = root / "Release/Funke-Editor/Funke-Editor"
            binary.parent.mkdir(parents=True)
            binary.touch()
            shared = root / "Release/FunkeAssets"
            shared.mkdir()
            self.assertEqual(application_smoke_test.resolve_assets(binary), shared.resolve())
            packed = binary.parent / "FunkeAssets"
            packed.mkdir()
            self.assertEqual(application_smoke_test.resolve_assets(binary), packed.resolve())

    def test_bundle_does_not_fall_back_to_assets_outside_resources(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            contents = Path(temporary) / "Funke.app/Contents"
            binary = contents / "MacOS/Funke-Launcher"
            binary.parent.mkdir(parents=True)
            binary.touch()
            (contents / "Info.plist").touch()
            (contents / "FunkeAssets").mkdir()
            (binary.parent / "FunkeAssets").mkdir()
            expected = contents / "Resources/FunkeAssets"
            with self.assertRaises(ValueError) as failure:
                application_smoke_test.resolve_assets(binary)
            self.assertIn(str(expected.resolve()), str(failure.exception))
            self.assertIn("missing", str(failure.exception))
            expected.parent.mkdir()
            expected.touch()
            with self.assertRaisesRegex(ValueError, "not a directory"):
                application_smoke_test.resolve_assets(binary)

    def test_missing_assets_stop_before_launch_and_report_locations(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            binary = Path(temporary) / "Tool/Funke-Launcher"
            binary.parent.mkdir()
            binary.touch()
            args = SimpleNamespace(binary=binary, working_directory=None, argument=[], editor_project=False, timeout=1)
            diagnostic = io.StringIO()
            with patch.object(application_smoke_test, "parse_args", return_value=args), \
                    patch.object(application_smoke_test.subprocess, "Popen") as launch, \
                    contextlib.redirect_stderr(diagnostic):
                self.assertEqual(application_smoke_test.main(), 1)
            launch.assert_not_called()
            for expected in application_smoke_test.asset_candidates(binary):
                self.assertIn(str(expected), diagnostic.getvalue())

    def test_smoke_requires_native_resolution_and_launches_from_foreign_cwd(self) -> None:
        with tempfile.TemporaryDirectory(prefix="Funke Prüfung ") as temporary:
            root = Path(temporary)
            binary = root / "Bundle/Funke-Launcher"
            assets = binary.parent / "FunkeAssets"
            assets.mkdir(parents=True)
            binary.touch()
            cwd = root / "Foreign working directory"
            cwd.mkdir()
            args = SimpleNamespace(binary=binary, working_directory=cwd, argument=[], editor_project=False, timeout=1)
            for resource_log, expected_exit in (
                    ("", 1),
                    (application_smoke_test.RESOURCE_MARKER + f"'{cwd}'", 1),
                    (application_smoke_test.RESOURCE_MARKER + f"'{root / 'missing'}'", 1),
                    (application_smoke_test.RESOURCE_MARKER + f"'{assets}'", 0)):
                process = Mock(returncode=0)
                process.communicate.return_value = (application_smoke_test.STABLE_MARKER + "\n" + resource_log, None)
                with patch.object(application_smoke_test, "parse_args", return_value=args), \
                        patch.object(application_smoke_test.subprocess, "Popen", return_value=process) as launch, \
                        patch.object(application_smoke_test, "log_snapshot", return_value=(None, 0)), \
                        contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                    self.assertEqual(application_smoke_test.main(), expected_exit)
                self.assertEqual(launch.call_args.kwargs["cwd"], cwd.resolve())

    def test_smoke_uses_filesystem_identity_for_unicode_resource_paths(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            binary = root / "Prüfung/Bundle/Funke-Launcher"
            assets = binary.parent / "FunkeAssets"
            assets.mkdir(parents=True)
            binary.touch()
            decomposed = Path(unicodedata.normalize("NFD", str(assets)))
            decomposed.mkdir(parents=True, exist_ok=True)
            expected_exit = 0 if assets.samefile(decomposed) else 1
            args = SimpleNamespace(binary=binary, working_directory=None, argument=[], editor_project=False, timeout=1)
            process = Mock(returncode=0)
            process.communicate.return_value = (
                application_smoke_test.STABLE_MARKER + "\n"
                + application_smoke_test.RESOURCE_MARKER + f"'{decomposed}'", None)
            with patch.object(application_smoke_test, "parse_args", return_value=args), \
                    patch.object(application_smoke_test.subprocess, "Popen", return_value=process), \
                    patch.object(application_smoke_test, "log_snapshot", return_value=(None, 0)), \
                    contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(application_smoke_test.main(), expected_exit)


class SmokeLogPathTests(unittest.TestCase):
    def test_explicit_log_file_takes_precedence_over_private_data_directory(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            log = Path(temporary) / "smoke.log"
            log.write_bytes(b"old")
            env = {"FUNKE_USER_DATA_ROOT": temporary, "FUNKE_LOG_FILE": str(log)}
            for module in (application_smoke_test, runtime_smoke_test):
                self.assertEqual(module.log_snapshot(Path("Funke-Runtime"), env), (log, 3))

    def test_platform_data_directories_and_existing_log_offsets(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            home = root / "home"
            data = root / "data"
            cases = (
                ("posix", "linux", {"FUNKE_USER_DATA_ROOT": str(data), "HOME": str(home)}, data),
                ("nt", "win32", {"LOCALAPPDATA": str(data)}, data),
                ("posix", "linux", {"XDG_DATA_HOME": str(data), "HOME": str(home)}, data),
                ("posix", "linux", {"XDG_DATA_HOME": "", "HOME": str(home)}, home / ".local/share"),
                ("posix", "linux", {"XDG_CONFIG_HOME": str(root / "config"), "HOME": str(home)},
                 home / ".local/share"),
                ("posix", "darwin", {"HOME": str(home), "XDG_DATA_HOME": str(data)},
                 home / "Library/Application Support"),
            )
            for module in (application_smoke_test, runtime_smoke_test):
                for os_name, platform, environment, expected_base in cases:
                    with self.subTest(module=module.__name__, platform=platform, environment=environment):
                        log = expected_base / "Funke/Logs/Funke-Runtime.log"
                        log.parent.mkdir(parents=True, exist_ok=True)
                        log.write_bytes(b"existing log\n")
                        with patch.object(module, "os", SimpleNamespace(name=os_name, environ=environment)), \
                                patch.object(module, "sys", SimpleNamespace(platform=platform)):
                            self.assertEqual(module.log_snapshot(Path("Funke-Runtime")),
                                             (log, len(b"existing log\n")))
                            self.assertEqual(module.log_snapshot(Path("Funke-Editor")),
                                             (expected_base / "Funke/Logs/Funke-Editor.log", 0))

    def test_missing_user_directory_disables_file_log_lookup(self) -> None:
        for module in (application_smoke_test, runtime_smoke_test):
            for os_name, platform in (("nt", "win32"), ("posix", "linux"), ("posix", "darwin")):
                with self.subTest(module=module.__name__, platform=platform), \
                        patch.object(module, "os", SimpleNamespace(name=os_name, environ={})), \
                        patch.object(module, "sys", SimpleNamespace(platform=platform)):
                    self.assertEqual(module.log_snapshot(Path("Funke-Runtime")), (None, 0))


if __name__ == "__main__":
    unittest.main()
