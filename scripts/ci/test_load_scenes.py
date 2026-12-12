"""PRF-002: the load-scene runner rejects empty, culled or misconfigured runs instead of reporting a time."""
import csv
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("load_scenes", ROOT / "scripts/benchmarks/performance/RunLoadScenes.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)

try:
    from PIL import Image
except ImportError:  # the screenshot checks need Pillow
    Image = None


@unittest.skipIf(Image is None, "Pillow is required")
class LoadSceneValidationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.out = Path(self.temp.name)

    def run_dir(self, scene="Lit3D", count=10, *, instances=None, triangles=None, rows=40, sprites=None,
                uniform=False, lights=8, shadows="Medium", animations=None, log=""):
        expected = {"scene": scene, "count": count, "warmup": 5, "frames": 30,
                    "trianglesPerInstance": {"Sprites2D": 2, "Lit3D": 12}.get(scene, 100)}
        base = 0 if scene == "Sprites2D" else 2
        checks = {"scene": scene, "instances": count if instances is None else instances,
                  "width": runner.WIDTH, "height": runner.HEIGHT, "pointLights": lights, "shadowQuality": shadows,
                  "triangles": count * expected["trianglesPerInstance"] + base if triangles is None else triangles,
                  "animationsPlaying": count if animations is None else animations}
        (self.out / "checks.json").write_text(json.dumps(checks))
        (self.out / "process.log").write_text(log)
        with (self.out / "frames.csv").open("w", newline="") as file:
            writer = csv.writer(file)
            writer.writerow(["frame", "interval_ms", "work_ms", "Rendered Sprites.sum", "Triangles.sum"])
            for frame in range(1, rows + 1):
                writer.writerow([frame, 1.0, .9, count if sprites is None else sprites, checks["triangles"]])
        image = Image.new("RGB", (64, 36), (40, 40, 40))
        if not uniform:
            for x in range(32):
                image.putpixel((x, 10), (250, 250, 250))
        image.save(self.out / "at-40f.png")
        return expected

    def problems(self, expected, context=None):
        return runner.validate_run(self.out, context or {"exitCode": 0}, expected)[2]

    def test_valid_run_passes(self):
        self.assertEqual(self.problems(self.run_dir()), [])
        self.assertEqual(self.problems(self.run_dir("Sprites2D", 50, lights=0, shadows="Off")), [])

    def test_missing_checkpoint_fails(self):
        expected = self.run_dir()
        (self.out / "checks.json").unlink()
        self.assertTrue(any("checkpoint" in p for p in self.problems(expected)))

    def test_wrong_or_empty_workload_fails(self):
        self.assertTrue(self.problems(self.run_dir(instances=0)))
        self.assertTrue(self.problems(self.run_dir(triangles=2)))  # every instance culled or missing mesh
        self.assertTrue(self.problems(self.run_dir("Sprites2D", 50, sprites=0, lights=0)))

    def test_changed_light_or_animation_configuration_fails(self):
        self.assertTrue(self.problems(self.run_dir(lights=0)))
        self.assertTrue(self.problems(self.run_dir(shadows="Off")))
        self.assertTrue(self.problems(self.run_dir("Animated3D", 4, animations=0)))

    def test_short_trace_uniform_image_and_errors_fail(self):
        self.assertTrue(self.problems(self.run_dir(rows=20)))
        self.assertTrue(self.problems(self.run_dir(uniform=True)))
        self.assertTrue(self.problems(self.run_dir(log="[12:00:00] [FUNKE] [Asset] [error] missing mesh\n")))
        self.assertTrue(self.problems(self.run_dir(), {"exitCode": 3}))
        self.assertTrue(self.problems(self.run_dir(), {"timedOut": True}))


class LoadSceneLimitTests(unittest.TestCase):
    def test_limit_uses_gpu_time_and_present_wait(self):
        self.assertEqual(runner.limit(10.0, 1.0, .1), "CPU (main thread)")
        self.assertEqual(runner.limit(10.0, 9.0, .1), "GPU / presentation")
        self.assertEqual(runner.limit(10.0, 3.0, 6.0), "GPU / presentation")
        self.assertEqual(runner.limit(10.0, 6.0, 1.0), "mixed")
        self.assertTrue(runner.limit(10.0, None, None).startswith("unknown"))


if __name__ == "__main__":
    unittest.main()
