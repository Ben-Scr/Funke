"""Generate a project package workspace through a UNC path (\\\\localhost\\<drive>$) with the vendored premake."""

from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
PREMAKE = ROOT / "vendor/bin/premake5.exe"


def admin_share_path(local: Path) -> Path | None:
    drive, rest = os.path.splitdrive(str(local.resolve()))
    if len(drive) != 2 or drive[1] != ":":
        return None
    unc = Path(rf"\\localhost\{drive[0]}${rest}")
    return unc if unc.is_dir() else None


@unittest.skipUnless(os.name == "nt", "Uses the Windows premake and an administrative share")
class PremakeUncPathTests(unittest.TestCase):
    def setUp(self):
        # Inside the repo, not %TEMP%: the share may not expose a redirected or RAM-disk temp folder.
        scratch = ROOT / "bin-int/_agent"
        scratch.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(prefix="unc-premake-", dir=scratch)
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.unc_root = admin_share_path(self.root)
        if self.unc_root is None:
            self.skipTest(r"\\localhost\<drive>$ is not reachable from this session")
        generator = self.root / "Engine/premake"
        generator.mkdir(parents=True)
        for name in ("project-packages.lua", "package-loader.lua", "compat.lua",
                     "fix_csharp_platforms.lua", "architecture.lua"):
            shutil.copy2(ROOT / "premake" / name, generator / name)
        project = self.root / "Project"
        package = project / "Packages/Probe.Unc"
        (package / "CSharp").mkdir(parents=True)
        (package / "funke-package.lua").write_text(
            'return { name = "Probe.Unc", version = "1.0.0", layers = { csharp = { sources = { "CSharp/**.cs" } } } }',
            encoding="utf-8")
        (package / "CSharp/Api.cs").write_text("namespace ProbeUnc { public static class Api { } }\n",
                                              encoding="utf-8")
        (project / "project.json").write_text(json.dumps({"packages": ["Probe.Unc"]}), encoding="utf-8")
        self.project = project
        drive = os.path.splitdrive(str(self.root.resolve()))[0]
        # premake 5.0.0-beta5's os.mkdir created \\host\share\x as <drive>:\host\share\x.
        self.misplaced = Path(drive + "\\localhost") / str(self.unc_root)[len(r"\\localhost") + 1:]

    def generate(self, project_argument: str):
        return subprocess.run(
            [str(PREMAKE), f"--file={self.root / 'Engine/premake/project-packages.lua'}",
             f"--funke-project={project_argument}", "vs2022"],
            capture_output=True, text=True, errors="replace", timeout=60)

    def assert_generated(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        build = self.project / ".funke/build/packages"
        self.assertTrue((build / "FunkeProjectPackages.sln").is_file())
        self.assertTrue((build / "generated/Pkg.Probe.Unc/Pkg.Probe.Unc.csproj").is_file())
        self.assertFalse(self.misplaced.exists(), f"folders were created under {self.misplaced}")

    def test_backslash_unc_project(self):
        self.assert_generated(self.generate(str(self.unc_root / "Project")))

    def test_forward_slash_unc_project(self):
        # ProjectTooling passes the generic (forward-slash) form.
        self.assert_generated(self.generate(str(self.unc_root / "Project").replace("\\", "/")))


if __name__ == "__main__":
    unittest.main()
