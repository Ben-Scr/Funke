"""Evidence: unit_mock. How the Web threads lane judges a run; no build and no browser."""

import json
import unittest

import web_threads_lane as lane


def log(parallel: bool, warning: bool, *, broken: str = "", result: str = "7") -> str:
    records = [{"kind": "start", "workers": 6 if parallel else 0, "parallel": parallel}]
    records += [{"kind": "check", "key": key, "ok": key != broken} for key in sorted(lane.CHECKS)]
    records += [{"kind": "spread", "workersUsed": 6 if parallel else 0},
                {"kind": "workload", "name": "light", "plainMs": 4.0, "jobsMs": 1.0, "result": result}, {"kind": "done"}]
    return ("Funke: jobs run sequentially: ...\n" if warning else "") + "\n".join("[log] WEBTHREADS " + json.dumps(r) for r in records)


class WebThreadsLaneTests(unittest.TestCase):
    def test_both_modes_pass_and_compare(self):
        runs = [lane.evaluate("isolated", log(True, False)), lane.evaluate("plain", log(False, True))]
        self.assertEqual(lane.compare(runs)["light"]["isolated"]["jobsMs"]["median"], 1.0)

    def test_a_silent_fallback_fails(self):
        for mode, text in (("isolated", log(False, True)), ("plain", log(False, False)), ("plain", log(True, False))):
            with self.subTest(mode=mode), self.assertRaises(lane.bench.BenchError):
                lane.evaluate(mode, text)

    def test_failed_checks_and_different_results_fail(self):
        with self.assertRaisesRegex(lane.bench.BenchError, "nested"):
            lane.evaluate("isolated", log(True, False, broken="nested"))
        with self.assertRaisesRegex(lane.bench.BenchError, "different results"):
            lane.compare([lane.evaluate("isolated", log(True, False)), lane.evaluate("plain", log(False, True, result="8"))])


if __name__ == "__main__":
    unittest.main()
