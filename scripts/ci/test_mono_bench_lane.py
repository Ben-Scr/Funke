"""QAL-021: the MonoBench lane parses the fixture's log lines and judges culture checks as documented.

No export or browser is involved; the records are shaped like the ones Tests/MonoBench logs.
"""
import json
import unittest

import mono_bench_lane as lane


def run(target: str, culture: dict, wall: list, dispatch: list) -> dict:
    records = [{"kind": "start", "processStartToFirstUpdateMs": 800.0, "framework": "x", "os": "y", "arch": "X64",
                "mono": target == "web", "dynamicCodeCompiled": target != "web", "processors": 24,
                "stopwatchHz": 1000, "platform": target}]
    records += [{"kind": "culture", "key": k, "value": v, "expected": e} for k, (v, e) in culture.items()]
    records.append({"kind": "spawn", "entities": 1000, "ms": 10.0})
    for name in ("compute", "interop", "alloc", "json", "savedata"):
        records.append({"kind": "workload", "name": name, "size": "s", "firstMs": 5.0, "wallMs": wall,
                        "cpuMs": None, "allocatedBytes": 0})
    for name in ("update-empty", "update-transform"):
        records.append({"kind": "dispatch", "name": name, "entities": 1000, "usPerEntity": dispatch, "discarded": 0})
    records.append({"kind": "memory", "gcHeapBytes": 1, "gc0": 1, "gc1": 0, "gc2": 0, "frames": 100})
    result = {"target": target, "records": records, "processSeconds": 3.0}
    if target == "web":
        result.update(runtime={"browser": "158"}, adapterClass="hardware", engineAdapter=None,
                      metrics={"markerSeenMs": {lane.START_MARKER: 1500}, "page": {"wasmMemoryBytes": 128}, "cdp": {}})
    if target in lane.ANDROID:
        result.update(device={"batteryPercent": 50, "batteryCelsius": 30.5, "thermalStatus": 0})
    return result


class MonoBenchLaneTests(unittest.TestCase):
    def test_parses_marker_lines_with_prefixes_and_trailing_text(self):
        line = '[log] [17:42:34] [APP] [info] [Script] MONOBENCH {"kind":"done","sink":0}'
        self.assertEqual(lane.parse_lines(line + "\nother\n" + line + " (main.js:1)"),
                         [{"kind": "done", "sink": 0}, {"kind": "done", "sink": 0}])

    def test_statistics_pool_samples_and_keep_run_spread(self):
        runs = [run("desktop", {}, [1.0, 2.0, 3.0], [0.1, 0.2]), run("desktop", {}, [3.0, 4.0, 5.0], [0.3, 0.4])]
        stats = lane.summarize(runs)["desktop"]
        compute = stats["workloads"]["compute"]
        self.assertEqual(compute["wallMs"]["n"], 6)
        self.assertEqual(compute["wallMs"]["min"], 1.0)
        self.assertEqual(compute["wallMsPerRun"], {"runs": 2, "min": 2.0, "median": 3.0, "max": 4.0})
        self.assertEqual(stats["dispatch"]["update-empty"]["usPerEntity"]["max"], 0.4)

    def test_expected_culture_values_must_match_on_every_target(self):
        good = {"invariant.number.N2": ("1,234,567.89", "1,234,567.89"), "current.culture": ("'de-DE'", None)}
        web = {"invariant.number.N2": ("1,234,567.89", "1,234,567.89"), "current.culture": ("''", None)}
        table = {row["key"]: row for row in lane.culture_table([run("desktop", good, [1.0], [0.1]),
                                                                run("web", web, [1.0], [0.1])])}
        self.assertTrue(table["invariant.number.N2"]["consistent"])
        # Observed values may differ between targets but must not change between runs of one target.
        self.assertTrue(table["current.culture"]["consistent"])
        bad = {"invariant.number.N2": ("1.234.567,89", "1,234,567.89")}
        table = {row["key"]: row for row in lane.culture_table([run("web", bad, [1.0], [0.1])])}
        self.assertFalse(table["invariant.number.N2"]["consistent"])

    def test_markdown_escapes_table_separators(self):
        runs = [run("desktop", {"playerprefs.float": ("0.1|x", "0.1|x")}, [1.0], [0.1]),
                run("web", {"playerprefs.float": ("0.1|x", "0.1|x")}, [2.0], [0.2])]
        summary = {"statistics": lane.summarize(runs), "culture": lane.culture_table(runs),
                   "environment": {"date": "d", "config": "release", "rounds": 1, "sourceCommit": "0" * 40,
                                   "workingTreeDirty": False, "host": "h"}}
        text = lane.markdown(summary)
        self.assertIn("`0.1\\|x`", text)
        self.assertIn("| compute | 1 (1-1) [1-1] | 2 (2-2) [2-2] | web 2.0x |", text)
        json.dumps(summary)  # summary.json must stay serializable

    def test_android_targets_are_compared_with_the_desktop(self):
        runs = [run("desktop", {}, [1.0], [0.1]), run("android", {}, [3.0], [0.2]), run("android-jit", {}, [5.0], [0.4])]
        stats = lane.summarize(runs)
        self.assertEqual(stats["android"]["coldStartMs"]["median"], 800.0)
        self.assertEqual(stats["android"]["batteryCelsius"]["median"], 30.5)
        text = lane.markdown({"statistics": stats, "culture": [],
                              "environment": {"date": "d", "config": "release", "rounds": 1, "sourceCommit": "0" * 40,
                                              "workingTreeDirty": False, "host": "h"}})
        self.assertIn("| android 3.0x, android-jit 5.0x |", text)
        with self.assertRaises(SystemExit):
            lane.main(["--work-dir", "unused", "--target", "android"])  # the device is never chosen implicitly


if __name__ == "__main__":
    unittest.main()
