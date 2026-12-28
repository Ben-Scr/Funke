"""`funke validate` checks Data Asset and script field values, and the generator kit writes files it accepts.
Set FUNKE_CLI_BIN to test a non-default build."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from scripts.ci.test_cli_backlog import CLI, ROOT

KIT = ROOT / "Skills/funke/game/funke-make-a-game/templates/Tools/funke_kit.py"
SCRIPTS = """using System.Collections.Generic;
using Funke;
public struct Health : Funke.Components.IComponent { public int Value; }   // loading it fully would need a scene
public class Wave { public string Name = ""; public int Count; }
public class Skyline : DataAsset
{
    public float Step;
    public List<float> Heights = new();
    public List<Vector3> Points = new();
    public List<Wave> Waves = new();
    public Texture? Icon;
}
public class Mover : EntityScript { public float Speed = 1; public Skyline? Data; public Material? Paint; }
"""
GENERATOR = """from funke_kit import *
class float64(float):          # stands in for numpy's: a float subclass whose repr() is not a number
    def __repr__(self): return f"np.float64({float(self)})"
    def tolist(self): return float(self)
float64.__module__ = "numpy"
paint = material("Paint", baseColor="#FF8800", metallic=0.0, roughness=0.4)
glow = material("Glow", shader=gid("shader", "Glow"), speed=float64(1.5))
data = data_asset("Skyline", "Skyline", Step=float64(1.999558), Heights=[float64(1.5), 2], Points=[(1, float64(2.5), 3)],
                  Waves=[])
wheel = Prefab("Wheel"); wheel.add("Wheel", T2D()); wheel.save()
car = Prefab("Car"); root = car.add("Car", T2D())
car.instance(wheel.guid, "Front", parent=root, overrides={"Transform2D.posX": 1.5})
car.script(root, "Mover", Speed=float64(2.25), Data=f_data("Skyline", data), Paint=f_material(paint))
car.save()
"""


@unittest.skipUnless(CLI.is_file() and shutil.which("dotnet"), "Build Funke-CLI or set FUNKE_CLI_BIN; needs dotnet")
class CliFieldValueTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix="Funke field values ")
        cls.addClassCleanup(cls.temp.cleanup)
        cls.project = Path(cls.temp.name) / "FieldCheck"
        cls.run_cli("create", "FieldCheck", "--path", cls.temp.name, "--no-git", "--no-compile", "--no-register")
        tools = cls.project / "Tools"
        tools.mkdir()
        shutil.copy(KIT, tools / "funke_kit.py")
        shader = cls.project / "Assets/Shaders/Glow.wgsl"
        shader.parent.mkdir(parents=True)
        shader.write_text("// @target Sprite2D\n// @property float speed = 1\n\n"
                          "fn surface(in: SurfaceInput) -> SurfaceOutput {\n\tvar out: SurfaceOutput;\n"
                          "\tout.color = in.texColor * in.color * material.speed;\n\treturn out;\n}\n", encoding="utf-8")
        (tools / "build_all.py").write_text(
            GENERATOR.replace("paint =", 'meta(ASSETS / "Shaders/Glow.wgsl", gid("shader", "Glow"))\npaint =', 1), encoding="utf-8")
        subprocess.run([sys.executable, "-B", str(tools / "build_all.py")], check=True, timeout=30)
        (cls.project / "Assets/FieldTypes.cs").write_text(SCRIPTS, encoding="utf-8")
        cls.run_cli("--project", cls.project, "assets", "refresh")

    @classmethod
    def run_cli(cls, *args, expected=0):
        result = subprocess.run([str(CLI), *map(str, args)], capture_output=True, text=True, encoding="utf-8",
                                errors="replace", timeout=90)
        assert expected is None or result.returncode == expected, result.stdout + result.stderr
        return result

    def validate(self, expected=0):
        result = self.run_cli("--project", self.project, "--json", "validate", expected=expected)
        return json.loads(result.stdout), result.stderr

    @classmethod
    def build(cls):
        result = subprocess.run(["dotnet", "build", str(cls.project / "FieldCheck.csproj"), "-c", "Release", "--nologo", "-v", "q",
                                 "-nodeReuse:false"], capture_output=True, text=True, errors="replace", timeout=120)
        assert result.returncode == 0, result.stdout

    def snapshot(self):
        return {str(path): (path.stat().st_mtime_ns, path.read_bytes()) for path in self.project.rglob("*") if path.is_file()}

    def test_values_are_checked_against_the_built_scripts(self):
        with self.subTest("without a build a note says so"):
            report, notes = self.validate()
            self.assertIn("not built", report["uncheckedFieldValues"])
            self.assertIn("stay unchecked", notes)
        self.build()

        with self.subTest("generated files pass"):
            before = self.snapshot()
            report, notes = self.validate()
            self.assertEqual((report["issues"], report["uncheckedFieldValues"]), ([], ""), notes)
            self.assertEqual(self.snapshot(), before)

        asset = self.project / "Assets/Data/Skyline.dataasset"
        good = json.loads(asset.read_text(encoding="utf-8"))
        cases = [
            ("error", "fields.Step", {"Step": "np.float64(1.999558)"}),
            ("error", "fields.Step", {"Step": "1,25"}),
            ("error", "fields.Step", {"Step": "abc"}),
            ("error", "fields.Heights[1]", {"Heights": "\n1\nnp.float64(2.0)"}),
            ("error", "fields.Points[0]", {"Points": "\n1,2"}),
            ("error", "fields.Waves[0].Count", {"Waves": "\n\\nSlime\\nmany"}),
            ("error", "fields.Icon", {"Icon": "np.int64(5)"}),
            ("warning", "fields.Icon", {"Icon": "123456789"}),
            ("warning", "fields.Stepp", {"Stepp": "1"}),
        ]
        for severity, where, fields in cases:
            with self.subTest(fields=fields):
                asset.write_text(json.dumps({**good, "fields": {**good["fields"], **fields}}), encoding="utf-8")
                report, _ = self.validate(1 if severity == "error" else 0)
                self.assertEqual([(i["severity"], i["file"], i["message"].split(":")[0]) for i in report["issues"]],
                                 [(severity, "Assets/Data/Skyline.dataasset", where)])
        for invalid, message in (([], "fields must be an object"), ({"Step": 12}, "fields.Step must be a string")):
            with self.subTest(invalid=invalid):
                asset.write_text(json.dumps({**good, "fields": invalid}), encoding="utf-8")
                report, _ = self.validate(1)
                self.assertIn(message, [issue["message"] for issue in report["issues"]])
        with self.subTest("unknown class"):
            asset.write_text(json.dumps({**good, "type": "Gone"}), encoding="utf-8")
            report, _ = self.validate()
            self.assertIn("no DataAsset class 'Gone'", report["issues"][0]["message"])
        asset.write_text(json.dumps(good), encoding="utf-8")

        prefab = self.project / "Assets/Prefabs/Car.prefab"
        text = prefab.read_text(encoding="utf-8")
        with self.subTest("script field and override"):
            broken = json.loads(text.replace('"2.25"', '"fast"'))
            broken["Entities"][1]["Overrides"]["Mover.Speed"] = "1,5"
            prefab.write_text(json.dumps(broken), encoding="utf-8")
            report, _ = self.validate(1)
            places = [i["message"].split(":")[0] for i in report["issues"] if i["severity"] == "error"]
            self.assertEqual(places, ["entity[0] ScriptFields.Mover.Speed", "entity[1] Overrides.Mover.Speed"])
        prefab.write_text(text, encoding="utf-8")

        with self.subTest("newer scripts"):
            script = self.project / "Assets/FieldTypes.cs"
            newer = max(p.stat().st_mtime for p in (self.project / "bin").rglob("FieldCheck.dll")) + 5
            os.utime(script, (newer, newer))
            report, _ = self.validate()
            self.assertIn("FieldTypes.cs changed", report["uncheckedFieldValues"])


if __name__ == "__main__":
    unittest.main()
