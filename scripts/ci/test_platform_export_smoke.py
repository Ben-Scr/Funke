"""Check release-smoke verdicts without treating these unit tests as device validation."""

from __future__ import annotations

import argparse
import contextlib
import functools
import http.client
import http.server
import io
import json
import tempfile
import threading
import unittest
from pathlib import Path
from unittest.mock import patch

from scripts.ci import platform_export_smoke as smoke

try:
    from PIL import Image
except ImportError:
    Image = None


class PlatformExportSmokeTests(unittest.TestCase):
    def test_build_receipt_binds_commit_platform_hash_and_real_compiler_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            receipt = Path(temporary) / "build.json"
            args = argparse.Namespace(platform="web", build_evidence=receipt, expected_commit="a" * 40)
            valid = {"formatVersion": 1, "platform": "web", "sourceCommit": "a" * 40,
                     "artifactSha256": "b" * 64, "evidenceLevel": "real_build", "passed": True,
                     "buildToolchain": {"emcc": "4.0.0", "dotnet": "10.0.403"}}
            receipt.write_text(json.dumps(valid), encoding="utf-8")
            self.assertEqual(smoke.build_provenance(args, {"sha256": "b" * 64})["sourceCommit"], "a" * 40)
            for change in ({"sourceCommit": "c" * 40}, {"artifactSha256": "c" * 64},
                           {"evidenceLevel": "unit_mock"}, {"passed": False},
                           {"platform": "android"}, {"buildToolchain": {}},
                           {"buildToolchain": {"emcc": ""}}):
                receipt.write_text(json.dumps(valid | change), encoding="utf-8")
                with self.subTest(change=change), self.assertRaises(ValueError):
                    smoke.build_provenance(args, {"sha256": "b" * 64})

    @unittest.skipIf(Image is None, "Pillow is needed for rendered-pixel assertions")
    def test_smoke_without_build_receipt_does_not_attest_real_runtime(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk = root / "game.apk"
            apk.write_bytes(b"dummy compiler output")
            output = root / "evidence"
            def fake_runtime(args, evidence):
                Image.new("RGB", (2, 2), (0, 0, 0)).save(evidence / "game.png")
            with patch.object(smoke, "android", side_effect=fake_runtime), contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(0, smoke.main(["--output", str(output), "--expect-log", "OK",
                    "--expect-pixel", "0,0,0,0,0", "android", "--apk", str(apk),
                    "--serial", "fixture", "--package", "dev.funke.test"]))
            result = json.loads((output / "result.json").read_text(encoding="utf-8"))
            self.assertTrue(result["passed"])
            self.assertEqual("unverified", result["evidenceLevels"]["real_runtime"]["status"])
            self.assertEqual("unverified", result["evidenceLevels"]["real_build"]["status"])

    @unittest.skipIf(Image is None, "Pillow is needed for rendered-pixel assertions")
    def test_receipt_is_checked_before_runtime_and_propagated_on_success(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk = root / "game.apk"
            apk.write_bytes(b"fixture, not an actual compiled app")
            receipt = root / "receipt.json"
            artifact = smoke.artifact_identity(argparse.Namespace(platform="android", apk=apk, output=root / "evidence"))
            valid = {"formatVersion": 1, "platform": "android", "sourceCommit": "a" * 40,
                     "artifactSha256": artifact["sha256"], "evidenceLevel": "real_build", "passed": True,
                     "buildToolchain": {"clang": "fixture"}}
            def fake_runtime(args, evidence):
                Image.new("RGB", (2, 2), (0, 0, 0)).save(evidence / "game.png")
            for same_commit in (False, True):
                output = root / str(same_commit)
                receipt.write_text(json.dumps(valid | {"sourceCommit": ("a" if same_commit else "c") * 40}), encoding="utf-8")
                with patch.object(smoke, "android", side_effect=fake_runtime) as runtime, \
                        contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                    code = smoke.main(["--output", str(output), "--expect-log", "OK", "--expect-pixel", "0,0,0,0,0",
                        "--build-evidence", str(receipt), "--expected-commit", "a" * 40,
                        "android", "--apk", str(apk), "--serial", "fixture", "--package", "dev.funke.test"])
                self.assertEqual(code, 0 if same_commit else 1)
                self.assertEqual(runtime.call_count, int(same_commit))
                result = json.loads((output / "result.json").read_text(encoding="utf-8"))
                self.assertEqual(result["evidenceLevels"]["real_runtime"]["status"], "passed" if same_commit else "failed")
                if same_commit:
                    self.assertEqual(result["sourceCommit"], "a" * 40)
                    self.assertEqual(result["buildToolchain"], {"clang": "fixture"})
                    self.assertEqual(len(result["receiptSha256"]), 64)

    def test_artifact_digest_covers_web_resources_and_is_location_independent(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            first = root / "first"
            second = root / "second"
            for folder in (first, second):
                folder.mkdir()
                (folder / "index.html").write_text("game", encoding="utf-8")
                (folder / "game.wasm").write_bytes(b"wasm fixture")
            args = argparse.Namespace(platform="web", entry=first / "index.html", output=root / "evidence")
            original = smoke.artifact_identity(args)
            args.entry = second / "index.html"
            self.assertEqual(original["sha256"], smoke.artifact_identity(args)["sha256"])
            (second / "game.wasm").write_bytes(b"different build")
            self.assertNotEqual(original["sha256"], smoke.artifact_identity(args)["sha256"])
            args.output = second / "evidence"
            with self.assertRaisesRegex(ValueError, "outside"):
                smoke.artifact_identity(args)

    def test_missing_runtime_tool_records_blocked_without_claiming_build_or_device_pass(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk = root / "game.apk"
            apk.write_bytes(b"dummy compiler output")
            output = root / "evidence"
            with patch.object(smoke, "require_tool", side_effect=smoke.UnavailableToolError("No adb")), \
                    contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(1, smoke.main(["--output", str(output), "--expect-log", "SCRIPT_OK",
                    "--expect-pixel", "0,0,0,0,0", "android", "--apk", str(apk),
                    "--serial", "missing", "--package", "dev.funke.test"]))
            result = json.loads((output / "result.json").read_text(encoding="utf-8"))
            self.assertFalse(result["passed"])
            self.assertEqual("blocked", result["evidenceLevels"]["real_runtime"]["status"])
            for level in ("unit_mock", "real_build", "physical_device"):
                self.assertEqual("unverified", result["evidenceLevels"][level]["status"])
            self.assertEqual("unverified", result["qualification"])
            self.assertIsNone(result["sourceCommit"])

    @unittest.skipIf(Image is None, "Pillow is needed for rendered-pixel assertions")
    def test_changed_artifact_cannot_receive_runtime_pass(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            apk = root / "game.apk"
            apk.write_bytes(b"initial build")
            output = root / "evidence"

            def changed_export(args, evidence):
                apk.write_bytes(b"replaced build")
                Image.new("RGB", (2, 2), (0, 0, 0)).save(evidence / "game.png")

            with patch.object(smoke, "android", side_effect=changed_export), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(1, smoke.main(["--output", str(output), "--expect-log", "SCRIPT_OK",
                    "--expect-pixel", "0,0,0,0,0", "android", "--apk", str(apk),
                    "--serial", "fixture", "--package", "dev.funke.test"]))
            result = json.loads((output / "result.json").read_text(encoding="utf-8"))
            self.assertFalse(result["passed"])
            self.assertEqual("failed", result["evidenceLevels"]["real_runtime"]["status"])
            self.assertIn("changed", result["error"])

    def test_requires_all_markers_and_rejects_script_failure_even_after_success(self):
        self.assertFalse(smoke.check_log("SCRIPT_OK", ["SCRIPT_OK", "SAVE_OK"]))
        self.assertTrue(smoke.check_log("SCRIPT_OK\nSAVE_OK", ["SCRIPT_OK", "SAVE_OK"]))
        for error in ("[error] GPU validation failed", "Exception in OnStart(): MissingMethodException",
                      "FATAL EXCEPTION: main", "Funke-ScriptCore interop mismatch", "Unhandled exception"):
            with self.subTest(error=error), self.assertRaises(RuntimeError):
                smoke.check_log("SCRIPT_OK\n" + error, ["SCRIPT_OK"])

    def test_arguments_require_explicit_device_and_nonempty_evidence(self):
        common = ["--output", "evidence", "--expect-log", "SCRIPT_OK", "--expect-pixel", "0.5,0.5,255,0,255"]
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            smoke.parse_args(common + ["android", "--apk", "game.apk", "--package", "dev.funke.test"])
        args = smoke.parse_args(common + ["android", "--apk", "game.apk", "--package", "dev.funke.test", "--serial", "test-device"])
        self.assertEqual(args.serial, "test-device")
        self.assertFalse(args.replace)
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            smoke.parse_args(["--output", "evidence", "--expect-log", "", "--expect-pixel", "0,0,0,0,0",
                              "web", "--entry", "index.html"])

    def test_rejects_invalid_application_identifiers_and_pixel_values(self):
        for value in ("a; rm -rf /", "a/b", "missingdot", "com.app --user 0"):
            with self.subTest(value=value), self.assertRaises(argparse.ArgumentTypeError):
                smoke.identifier(value)
        for value in ("1.1,0,0,0,0", "0,0,256,0,0", "nan,0,0,0,0", "0,0,0"):
            with self.subTest(value=value), self.assertRaises(argparse.ArgumentTypeError):
                smoke.pixel(value)

    def test_android_lifecycle_steps_need_their_assertions(self):
        base = ["--output", "evidence", "--expect-log", "OK", "--expect-pixel", "0.5,0.5,255,0,255",
                "android", "--apk", "game.apk", "--package", "dev.funke.test", "--serial", "test-device"]
        tap = ["--tap", "0.5,0.25", "--expect-after-tap", "TOUCH", "--expect-pixel-after-tap", "0.5,0.25,0,255,255"]
        args = smoke.parse_args(base + tap + ["--expect-on-exit", "QUIT", "--expect-after-relaunch", "LOADED"])
        self.assertEqual(args.tap, (0.5, 0.25))
        for invalid in (["--tap", "0.5,0.25"], tap[2:], ["--tap", "0.5,0.25", "--expect-after-tap", "TOUCH"],
                        ["--expect-after-relaunch", "LOADED"], ["--expect-on-exit", " "], ["--tap", "2,0"]):
            with self.subTest(arguments=invalid), contextlib.redirect_stderr(io.StringIO()), \
                    self.assertRaises(SystemExit):
                smoke.parse_args(base + invalid)

    def test_android_exit_reason_is_read_for_the_quit_process_only(self):
        dump = """ACTIVITY MANAGER PROCESS EXIT INFO (dumpsys activity exit-info)
  package: dev.funke.test
    Historical Process Exit for uid=10522
        ApplicationExitInfo #0:
          timestamp=2026-12-11 18:47:19.451 pid=18210 realUid=10522 packageUid=10522 definingUid=10522 user=0
          process=dev.funke.test reason=1 (EXIT_SELF) subreason=0 (UNKNOWN) status=0
        ApplicationExitInfo #1:
          timestamp=2026-12-11 18:46:45.864 pid=17524 realUid=10522 packageUid=10522 definingUid=10522 user=0
          process=dev.funke.test reason=5 (CRASH_NATIVE) subreason=0 (UNKNOWN) status=11
"""
        with tempfile.TemporaryDirectory() as temporary:
            game = smoke.AndroidGame(argparse.Namespace(package="dev.funke.test"), ["adb"], "", Path(temporary))
            with patch.object(game, "shell", return_value=dump):
                self.assertEqual(game.exit_info("18210"), {"reason": "EXIT_SELF", "status": 0})
                self.assertEqual(game.exit_info("17524"), {"reason": "CRASH_NATIVE", "status": 11})
                self.assertEqual(game.exit_info("1821"), {"reason": None, "status": None})
        self.assertIn("CRASH_NATIVE", smoke.ANDROID_CRASH_EXITS)
        self.assertNotIn("EXIT_SELF", smoke.ANDROID_CRASH_EXITS)

    def test_android_install_only_replaces_when_explicitly_requested(self):
        with tempfile.TemporaryDirectory() as temporary:
            apk = Path(temporary) / "game.apk"
            apk.write_bytes(b"test")
            for replace in (False, True):
                args = argparse.Namespace(apk=apk, adb="adb", serial="test-device", package="dev.funke.test", replace=replace)
                commands = []

                def run(command, **kwargs):
                    commands.append(command)
                    if "install" in command:
                        raise RuntimeError("stop before installation")
                    return argparse.Namespace(stdout="device" if "get-state" in command else "")

                with self.subTest(replace=replace), patch.object(smoke, "require_tool", return_value="adb"), \
                        patch.object(smoke, "run", side_effect=run), self.assertRaisesRegex(RuntimeError, "stop before installation"):
                    smoke.android(args, Path(temporary))
                self.assertEqual(commands[-1], ["adb", "-s", "test-device", "install"]
                                 + (["-r"] if replace else []) + [str(apk.resolve())])

    @unittest.skipIf(Image is None, "Pillow is needed for rendered-pixel assertions")
    def test_render_assertions_reject_blank_or_wrong_images(self):
        with tempfile.TemporaryDirectory() as temporary:
            screenshot = Path(temporary) / "game.png"
            image = Image.new("RGB", (10, 10), (0, 0, 0))
            image.putpixel((9, 9), (255, 0, 255))
            image.save(screenshot)
            smoke.check_pixels(screenshot, [(1, 1, 255, 0, 255)], 0)
            with self.assertRaises(RuntimeError):
                smoke.check_pixels(screenshot, [(0.5, 0.5, 255, 0, 255)], 12)
            Image.new("RGB", (1, 1)).save(screenshot)
            with self.assertRaises(RuntimeError):
                smoke.check_pixels(screenshot, [(0, 0, 0, 0, 0)], 0)

    def test_receipt_must_name_this_target_and_may_be_required_from_the_production_builder(self):
        with tempfile.TemporaryDirectory() as temporary:
            receipt = Path(temporary) / "build.json"
            args = argparse.Namespace(platform="web", build_evidence=receipt, expected_commit="a" * 40,
                                      require_builder_request=True)
            builder = {"mode": "builder-request", "builder": "platforms/Funke.Platform.Web/Builder/build.py",
                       "builderSha256": "d" * 64, "requestSha256": "e" * 64,
                       "target": {"platform": "web", "configuration": "Development", "modules": ["Funke.2D"]}}
            valid = {"formatVersion": 1, "platform": "web", "sourceCommit": "a" * 40, "artifactSha256": "b" * 64,
                     "evidenceLevel": "real_build", "passed": True, "buildToolchain": {"emcc": "4.0.0"},
                     "builder": builder}
            receipt.write_text(json.dumps(valid), encoding="utf-8")
            bound = smoke.build_provenance(args, {"sha256": "b" * 64})
            self.assertEqual(bound["buildTarget"]["configuration"], "Development")
            for change in ({"builder": {"mode": "command"}}, {"builder": builder | {"builderSha256": "mock"}},
                           {"builder": builder | {"target": builder["target"] | {"platform": "android"}}}):
                receipt.write_text(json.dumps(valid | change), encoding="utf-8")
                with self.subTest(change=change), self.assertRaises(ValueError):
                    smoke.build_provenance(args, {"sha256": "b" * 64})
            args.require_builder_request = False
            receipt.write_text(json.dumps(valid | {"builder": builder | {"target": {"platform": "ios"}}}), encoding="utf-8")
            with self.assertRaises(ValueError):
                smoke.build_provenance(args, {"sha256": "b" * 64})

    def test_receipt_of_another_export_never_launches_the_browser(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            exports = {}
            for name in ("built", "foreign"):
                (root / name).mkdir()
                (root / name / "index.html").write_text(name, encoding="utf-8")
                exports[name] = smoke.artifact_identity(argparse.Namespace(
                    platform="web", entry=root / name / "index.html", output=root / "evidence"))
            receipt = root / "receipt.json"
            receipt.write_text(json.dumps({"formatVersion": 1, "platform": "web", "sourceCommit": "a" * 40,
                "artifactSha256": exports["built"]["sha256"], "evidenceLevel": "real_build", "passed": True,
                "buildToolchain": {"emcc": "fixture"}}), encoding="utf-8")
            with patch.object(smoke, "web") as web, contextlib.redirect_stderr(io.StringIO()):
                code = smoke.main(["--output", str(root / "evidence"), "--expect-log", "OK", "--expect-pixel",
                    "0,0,0,0,0", "--build-evidence", str(receipt), "--expected-commit", "a" * 40,
                    "web", "--entry", str(root / "foreign" / "index.html")])
            self.assertEqual(code, 1)
            web.assert_not_called()
            result = json.loads((root / "evidence" / "result.json").read_text(encoding="utf-8"))
            self.assertEqual(result["evidenceLevels"]["real_runtime"]["status"], "failed")
            self.assertIn("does not attest", result["error"])

    def test_adapter_classes_never_count_a_fallback_adapter_as_hardware(self):
        swiftshader = {"vendor": "google", "architecture": "swiftshader", "isFallbackAdapter": True}
        self.assertEqual(smoke.classify_adapter(swiftshader), "software")
        self.assertEqual(smoke.classify_adapter({"vendor": "amd", "isFallbackAdapter": True}), "software")
        self.assertEqual(smoke.classify_adapter({"vendor": "microsoft", "description": "Microsoft Basic Render Driver"}), "software")
        self.assertEqual(smoke.classify_adapter({"vendor": "mesa", "device": "llvmpipe (LLVM 17)"}), "software")
        self.assertEqual(smoke.classify_adapter({"vendor": "amd", "architecture": "rdna-3"}), "hardware")
        self.assertEqual(smoke.classify_adapter({"vendor": ""}), "unknown")
        self.assertEqual(smoke.classify_adapter(None), "none")
        software = {"browser": swiftshader, "class": "software", "engine": {"adapter": "", "vendor": "google"}}
        smoke.check_adapter(software, "software")
        smoke.check_adapter(software, "any")
        with self.assertRaisesRegex(RuntimeError, "Expected a hardware"):
            smoke.check_adapter(software, "hardware")
        with self.assertRaisesRegex(RuntimeError, "cannot be attributed"):
            smoke.check_adapter(software | {"engine": {"adapter": "", "vendor": "amd"}}, "any")

    @unittest.skipIf(Image is None, "Pillow is needed for rendered-pixel assertions")
    def test_web_software_adapter_pass_is_labelled_and_expected_class_enforced(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "game").mkdir()
            (root / "game" / "index.html").write_text("game", encoding="utf-8")

            def browser(command, input, **kwargs):
                options = json.loads(input)
                output = Path(options["output"])
                (output / "runtime.json").write_text(json.dumps({"browser": "158.0", "webgpuAdapter": {
                    "vendor": "google", "architecture": "swiftshader", "isFallbackAdapter": True}}), encoding="utf-8")
                (output / "game.log").write_text("[info] WebGPU initialized — adapter='' vendor='google' backend=WebGPU\n"
                                                 "[log] READY", encoding="utf-8")
                Image.new("RGB", (4, 4), (255, 0, 255)).save(output / "game.png")
                return argparse.Namespace(returncode=0, stdout="", stderr="")

            for expected, code in (("software", 0), ("hardware", 1)):
                output = root / expected
                with self.subTest(expected=expected), patch.object(smoke, "require_tool", return_value="node"), \
                        patch.object(smoke, "run", side_effect=browser), \
                        contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                    self.assertEqual(code, smoke.main(["--output", str(output), "--expect-log", "READY",
                        "--expect-pixel", "0.5,0.5,255,0,255", "--expect-adapter", expected,
                        "web", "--entry", str(root / "game" / "index.html")]))
                result = json.loads((output / "result.json").read_text(encoding="utf-8"))
                self.assertEqual(result["gpu"]["class"], "software")
                self.assertFalse(result["gpu"]["hardwareCompatibilityEvidence"])
                self.assertEqual(result["target"]["expectedAdapter"], expected)
                if code == 0:
                    self.assertIn("not evidence of hardware", result["evidenceLevels"]["real_runtime"]["reason"])
                    self.assertEqual(result["evidenceLevels"]["real_runtime"]["webgpuAdapterClass"], "software")
                else:
                    self.assertFalse(result["passed"])
                    self.assertIn("Expected a hardware", result["error"])

    def test_browser_server_uses_wasm_mime_and_isolated_local_origin(self):
        with tempfile.TemporaryDirectory() as temporary:
            (Path(temporary) / "game.wasm").write_bytes(b"\x00asm\x01\x00\x00\x00")
            handler = functools.partial(smoke.WebHandler, directory=temporary)
            with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
                thread = threading.Thread(target=server.serve_forever, daemon=True)
                thread.start()
                try:
                    with contextlib.closing(http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=5)) as client:
                        client.request("GET", "/game.wasm")
                        response = client.getresponse()
                        self.assertEqual(response.status, 200)
                        self.assertEqual(response.headers["Content-Type"], "application/wasm")
                        self.assertEqual(response.headers["Cross-Origin-Opener-Policy"], "same-origin")
                        self.assertEqual(response.headers["Cross-Origin-Embedder-Policy"], "require-corp")
                        response.read()
                        self.assertIsNotNone(client.sock)
                        connection = client.sock
                        client.request("GET", "/game.wasm")
                        self.assertEqual(client.getresponse().read(), b"\x00asm\x01\x00\x00\x00")
                        self.assertIs(client.sock, connection)
                finally:
                    server.shutdown()
                    thread.join(timeout=5)


if __name__ == "__main__":
    unittest.main()
