"""QAL-023: the bound cases of the Web and Android smoke lanes reach the harness's receipt check as intended.

No export, browser or device is involved: each case's arguments are parsed by platform_export_smoke.py and its build
receipt is checked against a stand-in artifact, which is the check the harness runs before it starts anything.
"""
import argparse
import json
from pathlib import Path
import tempfile
import unittest

import android_smoke_lane
import platform_export_smoke as smoke
import web_smoke_lane

COMMIT = "1" * 40
REJECTED = {"foreign-artifact", "wrong-commit", "wrong-target", "command-receipt", "mock-receipt"}


class BoundLaneCaseTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        # resolve(): Windows runners hand out 8.3 temp paths (RUNNER~1) that the harness expands.
        self.root = Path(temporary.name).resolve()

    def receipt(self, platform: str, artifact: dict) -> Path:
        path = self.root / "build-proof" / "build-evidence.json"
        path.parent.mkdir(parents=True)
        path.write_text(json.dumps({
            "formatVersion": 1, "platform": platform, "sourceCommit": COMMIT, "evidenceLevel": "real_build",
            "passed": True, "artifactSha256": artifact["sha256"], "buildToolchain": {"tool": "1.0"},
            "builder": {"mode": "builder-request", "builderSha256": "a" * 64,
                        "target": {"platform": platform, "configuration": "Development"}}}), encoding="utf-8")
        return path

    def check(self, cases: dict, ok: Path) -> None:
        bound = {name: value for name, value in cases.items() if name == "bound-pass" or name in REJECTED}
        self.assertEqual(set(bound), REJECTED | {"bound-pass"})
        for name, (expected, arguments) in bound.items():
            with self.subTest(case=name):
                args = smoke.parse_args(["--output", str(self.root / "runs" / name), *arguments])
                self.assertEqual(expected, 0 if name == "bound-pass" else 1)
                if name == "bound-pass":
                    self.assertTrue(args.require_builder_request)
                    self.assertEqual(smoke.artifact_identity(args)["root"], str(ok.parent if args.platform == "web" else ok))
                    self.assertEqual(smoke.build_provenance(args, smoke.artifact_identity(args))["sourceCommit"], COMMIT)
                else:
                    with self.assertRaises(ValueError):
                        smoke.build_provenance(args, smoke.artifact_identity(args))

    def test_web_lane_accepts_only_the_bound_export(self):
        ok = self.root / "exports" / "ok" / "WebSmoke" / "index.html"
        foreign = self.root / "exports" / "exception" / "WebSmoke" / "index.html"
        for entry, text in ((ok, "ok"), (foreign, "exception")):
            entry.parent.mkdir(parents=True)
            entry.write_text(text, encoding="utf-8")
        artifact = smoke.artifact_identity(argparse.Namespace(platform="web", entry=ok, output=self.root / "x"))
        receipt = self.receipt("web", artifact)
        lane = web_smoke_lane.Lane(argparse.Namespace(work_dir=self.root, funke=self.root / "funke", adapter="software",
                                                      browser_executable=None, browser_channel="chrome", browser_arg=[],
                                                      case=None, expected_commit=COMMIT))
        self.check(lane.cases({"ok": ok, "exception": foreign}, (ok, receipt, artifact["sha256"])), ok)

    def test_android_lane_accepts_only_the_bound_apk(self):
        ok = self.root / "exports" / "ok" / "AndroidSmoke.apk"
        foreign = self.root / "exports" / "exception" / "AndroidSmoke.apk"
        for apk, data in ((ok, b"ok"), (foreign, b"exception")):
            apk.parent.mkdir(parents=True)
            apk.write_bytes(data)
        artifact = smoke.artifact_identity(argparse.Namespace(platform="android", apk=ok, output=self.root / "x"))
        receipt = self.receipt("android", artifact)
        lane = android_smoke_lane.Lane(argparse.Namespace(work_dir=self.root, funke=self.root / "funke", serial="device",
                                                          case=None, expected_commit=COMMIT))
        lane.adb = ["adb", "-s", "device"]
        cases = lane.cases({"ok": ok, "exception": foreign}, (ok, receipt, artifact["sha256"]))
        # The bound pass runs every device step of the unbound pass.
        self.assertEqual(cases["bound-pass"][1][-len(android_smoke_lane.LIFECYCLE):], android_smoke_lane.LIFECYCLE)
        self.check(cases, ok)


if __name__ == "__main__":
    unittest.main()
