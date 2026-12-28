"""CLI regressions; set FUNKE_CLI_BIN to test a non-default build."""

import hashlib
import json
import os
from pathlib import Path
import platform
import stat
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
SYSTEM = {"Windows": "windows", "Darwin": "macosx", "Linux": "linux"}.get(platform.system(), "linux")
ARCH = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "x86_64"
CLI = Path(os.environ.get("FUNKE_CLI_BIN", ROOT / "bin" / f"Release-{SYSTEM}-{ARCH}" / "Funke-CLI" / ("funke.exe" if SYSTEM == "windows" else "funke")))


@unittest.skipUnless(CLI.is_file(), "Build Funke-CLI or set FUNKE_CLI_BIN")
class CliBacklogTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="Funke CLI backlog ")
        self.addCleanup(self.temp.cleanup)
        self.project = Path(self.temp.name) / "BacklogCheck"
        self.invoke("create", "BacklogCheck", "--path", self.temp.name,
                    "--no-git", "--no-compile", "--no-register")
        self.scene = next((self.project / "Assets").rglob("*.scene"))
        scene = json.loads(self.scene.read_text(encoding="utf-8"))
        scene["entities"] = [{"name": "Camera", "Transform2D": {
            "posX": 0, "posY": 0, "rotation": 0, "scaleX": 1, "scaleY": 1}, "Camera2D": {}}]
        self.scene.write_text(json.dumps(scene), encoding="utf-8")

    def invoke(self, *args, expected=0):
        result = subprocess.run([str(CLI), *map(str, args)], capture_output=True,
                                text=True, encoding="utf-8", errors="replace", timeout=90)
        if result.returncode < 0 and SYSTEM == "macosx" and os.environ.get("GITHUB_ACTIONS"):
            # Capture a stack trace in this temporary project before tearDown removes it.
            subprocess.run(["lldb", "--batch", "-o", "run", "-k", "bt", "--", *result.args], timeout=120)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def command(self, *args, expected=0):
        return self.invoke("--project", self.project, *args, expected=expected)

    def snapshot(self):
        return {str(path.relative_to(self.project)): (hashlib.sha256(path.read_bytes()).hexdigest(), path.stat().st_mtime_ns)
                for path in self.project.rglob("*") if path.is_file()}

    def test_create_preserves_invalid_launcher_registry(self):
        user = Path(self.temp.name) / "user"
        registry = user / "Funke" / "Launcher" / "launcher.json"
        registry.parent.mkdir(parents=True)
        original = b'[{"name":"old","path":"old"},'
        registry.write_bytes(original)
        result = subprocess.run([str(CLI), "create", "Second", "--path", self.temp.name,
                                 "--no-git", "--no-compile", "--no-agent-files"],
                                env=dict(os.environ, FUNKE_USER_DATA_ROOT=str(user)),
                                capture_output=True, timeout=90)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(b"not registered", result.stderr)
        self.assertEqual(registry.read_bytes(), original)
        self.assertTrue((Path(self.temp.name) / "Second" / "project.json").is_file())

    def test_sprite_numbers_are_complete_and_in_range_before_writing(self):
        texture = self.project / "Assets" / "Green.png"
        texture.write_bytes((ROOT / "Tests/AndroidSmoke/Assets/Textures/Green.png").read_bytes())
        meta = texture.with_suffix(".png.meta")
        self.command("sprite", "slice", texture, "--count", "5x1", "--pivot", "0,1")
        original = meta.read_bytes()
        self.assertEqual(len(json.loads(original)["sprites"]), 5)
        for option, bad in (("pivot", "2,3"), ("pivot", "nan,0.5"), ("pivot", "0,1,2"),
                            ("pivot", "0.5px"), ("count", "1x1junk"), ("grid", "1x2px"),
                            ("offset", "0,2px"), ("padding", "1px"), ("threshold", "1junk"),
                            ("threshold", "256"), ("min-size", "2px"), ("border", "1,2,3,4px")):
            with self.subTest(option=option, bad=bad):
                args = ["border" if option == "border" else "slice", texture, "--" + option, bad]
                if option not in ("border", "grid", "count"):
                    args.append("--alpha")
                self.command("sprite", *args, expected=2)
                self.assertEqual(original, meta.read_bytes())

    def test_sprite_grid_failure_preserves_existing_metadata(self):
        texture = self.project / "Assets" / "Green.png"
        texture.write_bytes((ROOT / "Tests/AndroidSmoke/Assets/Textures/Green.png").read_bytes())
        meta = texture.with_suffix(".png.meta")
        self.command("sprite", "slice", texture, "--grid", "8x8")
        original = meta.read_bytes()
        self.assertEqual(len(json.loads(original)["sprites"]), 1)
        for args in (("--grid", "4096x4096"), ("--grid", "4x4", "--offset", "5,0"),
                     ("--grid", "4x4", "--offset", "0,5", "--keep"),
                     ("--grid", "4x4", "--offset", "5,5", "--dry-run")):
            with self.subTest(args=args):
                result = self.command("sprite", "slice", texture, *args, expected=1)
                self.assertIn("no complete cell", result.stderr)
                self.assertEqual(meta.read_bytes(), original)
        self.command("sprite", "slice", texture, "--grid", "4x4", "--offset", "4,4")
        self.assertEqual(json.loads(meta.read_bytes())["sprites"][0]["rect"], [4, 4, 4, 4])

    def test_validate_preserves_files_on_success_usage_error_and_invalid_project(self):
        project_file = self.project / "project.json"
        settings = json.loads(project_file.read_text(encoding="utf-8"))
        settings["projectFormatVersion"] = 0
        project_file.write_text(json.dumps(settings), encoding="utf-8")
        for args, expected in ((["validate"], 0), (["validate", "--unknown"], 2)):
            with self.subTest(args=args):
                before = self.snapshot()
                self.command(*args, expected=expected)
                self.assertEqual(self.snapshot(), before)
        self.scene.unlink()
        before = self.snapshot()
        self.command("validate", expected=1)
        self.assertEqual(self.snapshot(), before)

    def test_validate_reports_missing_and_orphan_metas_in_file_order(self):
        assets = self.project / "Assets"
        nested = assets / "Nested"
        nested.mkdir(exist_ok=True)
        (nested / "A.txt").write_text("a", encoding="utf-8")
        (nested / "B.txt.meta").write_text('{"AssetGUID":"7281234567890"}', encoding="utf-8")
        (nested / "C.txt").write_text("c", encoding="utf-8")
        (nested / "C.txt.meta").write_text('{"AssetGUID":"7281234567891"}', encoding="utf-8")
        before = self.snapshot()
        normal = self.command("validate", "--json")
        strict = self.command("validate", "--json", "--strict", expected=1)
        self.assertEqual(normal.stdout, strict.stdout)
        issues = [i for i in json.loads(normal.stdout)["issues"] if "Nested/" in i["file"]]
        self.assertEqual([i["file"] for i in issues], ["Assets/Nested/A.txt", "Assets/Nested/B.txt.meta"])
        self.assertIn("no .meta", issues[0]["message"])
        self.assertIn("orphan .meta", issues[1]["message"])
        self.assertEqual(self.snapshot(), before)

    def test_validate_accepts_every_playable_clip_format(self):
        scene = json.loads(self.scene.read_text(encoding="utf-8"))
        for index, extension in enumerate(("wav", "mp3", "ogg", "flac", "png")):
            guid = str(7000000000000000001 + index)
            clip = self.project / "Assets" / f"Clip.{extension}"
            clip.write_bytes(b"")
            Path(f"{clip}.meta").write_text(json.dumps({"uuid": guid}), encoding="utf-8")
            scene["entities"][0]["AudioSource"] = {"clipAsset": guid}
            self.scene.write_text(json.dumps(scene), encoding="utf-8")
            with self.subTest(extension=extension):
                result = self.command("validate", expected=int(extension == "png"))
                self.assertEqual("is not a .anim or audio file" in result.stdout + result.stderr, extension == "png")

    def test_prefab_revert_accepts_both_option_forms_and_option_before_positionals(self):
        self.command("prefab", "create", "SampleScene", "Camera", "Assets/Camera.prefab")
        options = (
            ["revert", "SampleScene", "Camera", "--path", "Transform2D.posX"],
            ["revert", "SampleScene", "Camera", "--path=Transform2D.posX"],
            ["--path", "Transform2D.posX", "revert", "SampleScene", "Camera"],
        )
        for args in options:
            with self.subTest(args=args):
                scene = json.loads(self.scene.read_text(encoding="utf-8"))
                scene["entities"][0]["Overrides"] = {"Transform2D.posX": 42, "Transform2D.posY": 17}
                self.scene.write_text(json.dumps(scene), encoding="utf-8")
                self.command("prefab", *args)
                overrides = json.loads(self.scene.read_text(encoding="utf-8"))["entities"][0]["Overrides"]
                self.assertNotIn("Transform2D.posX", overrides)
                self.assertEqual(overrides["Transform2D.posY"], 17)
        before = self.snapshot()
        self.command("prefab", "revert", "SampleScene", "Camera", "--path", expected=2)
        self.assertEqual(self.snapshot(), before)

    def test_conversion_failure_keeps_project_default_and_reports_progress(self):
        manifest = self.project / "project.json"
        bad = self.project / "Assets/broken.prefab"
        for target in ("binary", "json"):
            original = manifest.read_bytes()
            bad.write_bytes(b"{")
            result = self.command("convert", "--format", target, expected=1)
            self.assertIn(self.scene.name, result.stderr)
            self.assertEqual(original, manifest.read_bytes())
            self.assertEqual(bad.read_bytes(), b"{")
            bad.unlink()
            self.command("convert", "--format", target)
            self.assertEqual(json.loads(manifest.read_bytes())["assetSerializationFormat"].lower(), target)
        original = manifest.read_bytes()
        self.command("convert", "--format", "binary", self.scene)
        self.command("convert", "--format", "json", "--keep-setting")
        self.assertEqual(original, manifest.read_bytes())

    def test_package_reference_failures_and_exact_output_cleanup(self):
        packages = self.project / "Packages"
        for name in ("Probe.Demo", "Probe.Demo.Extra"):
            folder = packages / name
            (folder / "Source").mkdir(parents=True)
            (folder / "funke-package.lua").write_text(
                'return { name = "' + name + '", version = "0.1.0", layers = { csharp = { sources = { "Source/**.cs" } } } }')
            (folder / "Source/Probe.cs").write_text("namespace " + name + "; public class Probe {}")
        props = packages / "FunkePackages.props"
        manifest = self.project / "project.json"
        original = manifest.read_bytes()
        if props.is_file():
            props.unlink()
        props.mkdir()
        self.command("package", "refresh", expected=1)
        self.command("package", "add", "Probe.Demo", expected=1)
        self.assertEqual(manifest.read_bytes(), original)
        props.rmdir()
        self.command("package", "refresh")
        previous = props.read_bytes()
        project = next(self.project.glob("*.csproj"))
        xml = project.read_bytes()
        project.write_bytes(b"<Project>")
        self.command("package", "add", "Probe.Demo", expected=1)
        self.assertEqual(props.read_bytes(), previous)
        self.assertEqual(manifest.read_bytes(), original)
        project.write_bytes(xml)
        self.command("package", "add", "Probe.Demo")
        self.command("package", "add", "Probe.Demo.Extra")
        self.assertIn("Probe.Demo", props.read_text())
        output = self.project / "bin/test"
        output.mkdir(parents=True, exist_ok=True)
        kept = {"Pkg.Probe.Demo.Extra.dll", "Pkg.Probe.Demo.Extra.deps.json", "Pkg.Probe.Demo.txt"}
        removed = {"Pkg.Probe.Demo." + ext for ext in ("dll", "pdb", "deps.json", "runtimeconfig.json")}
        for name in kept | removed:
            (output / name).write_bytes(b"fixture")
        installed = manifest.read_bytes()
        props.unlink()
        props.mkdir()
        self.command("package", "remove", "Probe.Demo", expected=1)
        self.assertEqual(manifest.read_bytes(), installed)
        self.assertEqual({p.name for p in output.iterdir()}, kept | removed)
        props.rmdir()
        self.command("package", "remove", "Probe.Demo")
        self.assertEqual({p.name for p in output.iterdir()}, kept)
        self.assertIn("Probe.Demo.Extra", props.read_text())

    def test_prefab_numeric_name_and_orphan_metadata(self):
        name = "18446744073709551616"
        scene = json.loads(self.scene.read_text(encoding="utf-8"))
        scene["entities"][0]["name"] = name
        self.scene.write_text(json.dumps(scene), encoding="utf-8")
        output = self.project / "Assets/Camera.prefab"
        sidecar = output.with_suffix(".prefab.meta")
        sidecar.write_bytes(b'{"AssetGUID":"998877"}')
        self.command("prefab", "create", "SampleScene", name, "Assets/Camera.prefab", expected=1)
        self.assertFalse(output.exists())
        self.assertEqual(sidecar.read_bytes(), b'{"AssetGUID":"998877"}')
        sidecar.unlink()
        self.command("prefab", "create", "SampleScene", name, "Assets/Camera.prefab")
        self.assertTrue(output.is_file())
        self.assertIn(name, self.command("prefab", "list", "SampleScene").stdout)

    @unittest.skipUnless(SYSTEM == "windows", "Windows sharing semantics")
    def test_prefab_creation_and_apply_restore_files_when_scene_is_locked(self):
        output = self.project / "Assets/Camera.prefab"
        sidecar = output.with_suffix(".prefab.meta")
        create = ("prefab", "--force", "create", "SampleScene", "Camera", "Assets/Camera.prefab")
        original = self.scene.read_bytes()
        with self.scene.open("rb"):
            self.command(*create, expected=1)
        self.assertFalse(output.exists())
        self.assertFalse(sidecar.exists())
        output.write_bytes(b'{"Entity":{"name":"Old","uuid":"701"}}')
        sidecar.write_bytes(b'{"AssetGUID":"998877"}')
        with self.scene.open("rb"):
            self.command(*create, expected=1)
        self.assertEqual(output.read_bytes(), b'{"Entity":{"name":"Old","uuid":"701"}}')
        self.assertEqual(sidecar.read_bytes(), b'{"AssetGUID":"998877"}')
        self.assertEqual(self.scene.read_bytes(), original)
        self.command(*create)
        scene = json.loads(self.scene.read_text(encoding="utf-8"))
        self.assertEqual(str(scene["entities"][0]["PrefabGUID"]), "998877")
        scene["entities"][0]["Overrides"] = {"Camera2D.zoom": 3}
        self.scene.write_text(json.dumps(scene), encoding="utf-8")
        files = [self.scene, output, sidecar]
        before = [p.read_bytes() for p in files]
        with self.scene.open("rb"):
            self.command("prefab", "apply", "SampleScene", "Camera", expected=1)
        self.assertEqual([p.read_bytes() for p in files], before)
        self.command("prefab", "apply", "SampleScene", "Camera")
        self.assertNotEqual(output.read_bytes(), before[1])

    def test_prefab_create_list_apply_and_usage_errors(self):
        self.command("prefab", "--force", "create", "SampleScene", "Camera", "Assets/Camera.prefab")
        listed = self.command("prefab", "list", "SampleScene")
        self.assertIn("Camera", listed.stdout)
        scene = json.loads(self.scene.read_text(encoding="utf-8"))
        # The root's position stays an override of the instance; its scale goes into the prefab.
        scene["entities"][0]["Overrides"] = {"Transform2D.posX": 42, "Transform2D.scaleX": 3}
        self.scene.write_text(json.dumps(scene), encoding="utf-8")
        self.command("prefab", "apply", "SampleScene", "Camera")
        overrides = json.loads(self.scene.read_text(encoding="utf-8"))["entities"][0].get("Overrides", {})
        self.assertNotIn("Transform2D.scaleX", overrides)
        self.assertEqual(overrides["Transform2D.posX"], 42)
        before = self.snapshot()
        self.command("prefab", "list", "SampleScene", "--unknown", expected=2)
        self.command("prefab", "--", "list", "SampleScene")
        self.assertEqual(self.snapshot(), before)

    def test_validate_readonly_files(self):
        paths = [path for path in self.project.rglob("*") if path.is_file()]
        modes = {path: path.stat().st_mode for path in paths}
        try:
            for path in paths:
                path.chmod(stat.S_IREAD)
            before = self.snapshot()
            self.command("validate")
            self.assertEqual(self.snapshot(), before)
        finally:
            for path, mode in modes.items():
                path.chmod(mode)


if __name__ == "__main__":
    unittest.main()
