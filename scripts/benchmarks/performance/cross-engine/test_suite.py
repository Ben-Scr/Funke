"""Fast checks for the layout, rejection rules and statistics. No player required."""
import json
from pathlib import Path
import tempfile
import unittest

from PIL import Image, ImageDraw

from compare import pairs, record, summarize, validate_image
from scenes import CASES, W, H, layout, generate, funke, godot
from workloads import EXTENDED, MANAGED, counts


class SuiteTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_equal_coverage(self):
        for case in CASES:
            with self.subTest(case=case):
                data = layout(case)
                half = data["side"] // 2
                image = Image.new("L", (W, H))
                draw = ImageDraw.Draw(image)
                drop = 109 if case.startswith("fall") else 0
                for x, y in data["xy"]:
                    draw.rectangle((x-half, y+drop-half, x+half-1, y+drop+half-1), fill=255)
                self.assertEqual(image.histogram()[255], int(case.split("-")[1]) * data["side"]**2)
                path = self.root / "test.png"
                image.save(path)
                self.assertEqual(validate_image(path, case, 225), drop)
                if drop:
                    with self.assertRaises(ValueError):
                        validate_image(path, case, 1)
                image.putpixel((0,0), 255)
                image.save(path)
                with self.assertRaises(ValueError):
                    validate_image(path, case, 225)

    def test_native_scenes(self):
        out = self.root / "fixture"
        generate(out, ["sprites-1000","fall-1000","cubes-1000"])
        for kind in ("sprites","fall","cubes"):
            case = kind + "-1000"
            items = json.loads((out / f"funke/Assets/Scenes/{case}.scene").read_text())["entities"]
            nodes = (out / f"godot/{case}.tscn").read_text()
            self.assertEqual(len(items), 1001)
            self.assertEqual(nodes.count('[node name="Item'), 1000)
            if kind == "fall":
                self.assertEqual(sum("BoxCollider2D" in entity for entity in items), 1000)
                self.assertEqual(nodes.count('type="CollisionShape2D"'), 1000)
        with self.assertRaises(FileExistsError):
            generate(out, ["sprites-1000"])

    def test_extended_workloads(self):
        for case in EXTENDED + MANAGED:
            with self.subTest(case=case):
                data = layout(case)
                entities = funke(data)["entities"]
                nodes = list(godot(data))
                expected, triangles, sprites = counts(case)
                self.assertEqual(len(entities), expected + int(bool(sprites)))
                self.assertEqual(sum(' parent="."]' in node for node in nodes), expected)
                self.assertEqual(2*sum("SpriteRenderer" in e for e in entities) +
                                 12*sum("MeshRenderer" in e for e in entities), triangles)
                if "walls" in data:
                    self.assertEqual(sum("BoxCollider2D" in e for e in entities),518)
                    self.assertEqual(sum('type="CollisionShape2D"' in n for n in nodes),518)
                if "traffic" in data:
                    self.assertEqual(sum("Scripts" in e for e in entities),640)
                    self.assertEqual(nodes.count('script = ExtResource("2")'),640)
                if case.startswith("animation"):
                    self.assertEqual(sum("Animator" in e for e in entities),1000)
                    self.assertEqual(sum('autoplay = "pulse"' in n for n in nodes),1000)
                if "lights" in data:
                    self.assertEqual(sum("PointLight" in e for e in entities),8)
                    self.assertEqual(sum('type="OmniLight3D"' in n for n in nodes),8)

    def test_reject_inactive_workloads(self):
        for case in ("stack-512", "scripts-1000", "animation-1000", "lighting-1000"):
            data = layout(case)
            half = data["side"] // 2
            image = Image.new("L", (W, H))
            draw = ImageDraw.Draw(image)
            for x,y in data["xy"]:
                draw.rectangle((x-half, y-half, x+half-1, y+half-1), fill=255)
            path = self.root / "idle.png"
            image.save(path)
            with self.assertRaises(ValueError):
                validate_image(path,case,225)

    def test_managed_fixture_parity(self):
        from desktop import fixture_hashes
        case = "scripts-1000"
        project = self.root / "funke"
        for name in ("Assets/Scripts/Mover.cs", "Assets/Scenes/" + case + ".scene", "project.json",
                     "EngineComparison.csproj", "../" + case + ".json", "bin/Release/EngineComparison.dll"):
            path = project / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"fixture")
        before = fixture_hashes(self.root, [case])
        (project / "bin/Release/EngineComparison.dll").write_bytes(b"rebuilt")
        self.assertEqual(before, fixture_hashes(self.root, [case]))
        (project / "Assets/Scripts/Mover.cs").write_bytes(b"different")
        self.assertNotEqual(before, fixture_hashes(self.root, [case]))

    def test_long_capture_keeps_script_pose(self):
        from desktop import valid_capture
        cases = ["scripts-1000", "scripts-10000"]
        self.assertTrue(valid_capture(cases, 1180, 40))
        self.assertFalse(valid_capture(cases, 1181, 40))
        self.assertFalse(valid_capture(cases, 1180, 41))
        self.assertFalse(valid_capture(cases, 80, 40))
        self.assertFalse(valid_capture(cases + ["traffic-11520"], 1180, 40))
        self.assertTrue(valid_capture(cases + ["traffic-11520"], 180, 40))

    def test_three_player_order(self):
        players = ("baseline","funke","godot")
        orders = list(pairs(CASES, 6, players))
        for case in CASES:
            runs = [tuple(e for j,c,e in orders if c == case and j == i) for i in range(6)]
            self.assertEqual(len(set(runs)),6)
            for run in runs:
                self.assertEqual(set(run),set(players))

    def test_scope_export_checks_both_builds_and_excludes_warmup(self):
        import contextlib
        import csv
        import io
        from scopes import SCOPES, export
        cases, players = ["sprites-1000"], ["baseline", "funke", "godot"]
        meta = dict(driver="d3d12", warmup=1, frames=2, repeats=6, players=players)
        (self.root / "metadata.json").write_text(json.dumps(meta))
        results = []
        with contextlib.redirect_stdout(io.StringIO()):
            for i, case, engine in pairs(cases, 6, players):
                folder = self.root / f"{i}-{case}-{engine}"
                folder.mkdir()
                last = folder / ("frame.png" if engine == "godot" else "at-8f.png")
                last.write_bytes(b"final")
                (folder / "at-1f.png").write_bytes(b"first")
                with (folder / "trace.csv").open("w", newline="") as stream:
                    writer = csv.writer(stream)
                    writer.writerow([scope + ".sum" for scope in SCOPES])
                    writer.writerows([[value] * len(SCOPES) for value in (90, 1, 3, 80)])
                record(self.root, results, i, case, engine, [1., 3.], last, 0,
                       scripts_ms=2, acquire_ms=2)
            summarize(self.root, results, cases, 6, players)
            export(self.root)
            with (self.root / "scopes.csv").open(newline="") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual(len(rows), 12)
            self.assertTrue(all(float(row["Scripts.Snapshot"]) == 2 for row in rows))
            (self.root / "0-sprites-1000-baseline/at-1f.png").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "Reference image changed"):
                export(self.root)

    def test_paired_statistics(self):
        cases = ["sprites-1000"]
        results = []
        order = list(pairs(cases, 2))
        self.assertEqual([e for _,_,e in order], ["funke","godot","godot","funke"])
        for i, case, engine in order:
            record(self.root, results, i, case, engine, [1.0,2.0,3.0,18.0], __file__, 0)
        self.assertEqual(results[0]["p50"], 2.5)
        self.assertEqual(results[0]["mean"], 6)
        self.assertEqual(results[0]["over_60hz"], 1)
        self.assertEqual(results[0]["p99"], 18)
        with self.assertRaises(ValueError):
            summarize(self.root,results[:-1],cases,2)
        with self.assertRaises(ValueError):
            record(self.root,results,0,cases[0],"funke",[float("nan")],__file__,0)


if __name__ == "__main__":
    unittest.main()
