"""Exercise the real Windows Release runners, including their forced MSVC PCH."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET


BIN = Path(__file__).resolve().parents[2] / "bin/Release-windows-x86_64"


class NativeXmlTest(unittest.TestCase):
    def check_report(self, data, expected, show_skips=True):
        root = ET.fromstring(data)
        self.assertEqual(root.tag, "doctest")
        cases = root.findall("TestSuite/TestCase")
        ran = [c for c in cases if c.get("skipped") != "true"]
        self.assertEqual(len(ran), expected)
        totals = {"successes": str(expected), "failures": "0"}
        if show_skips:
            totals["skipped"] = str(len(cases) - expected)
        else:
            self.assertEqual(len(cases), expected)
        self.assertEqual(root.find("OverallResultsTestCases").attrib, totals)
        assertions = sum(int(c.find("OverallResultsAsserts").attrib["successes"]) for c in ran)
        self.assertEqual(root.find("OverallResultsAsserts").attrib,
                         {"successes": str(assertions), "failures": "0"})

    def test_native_runners(self):
        for target in ("Engine", "Editor"):
            name = f"Funke-{target}-Tests"
            binary = BIN / name / (name + ".exe")
            with tempfile.TemporaryDirectory() as work:
                def run(*args):
                    result = subprocess.run([binary, *args], cwd=binary.parent, timeout=90,
                                            env=dict(os.environ, FUNKE_USER_ROOT=work), capture_output=True)
                    self.assertEqual(result.returncode, 0, result.stderr[-1000:])
                    return result.stdout

                with self.subTest(target=target, reporter="console"):
                    self.assertIn(b"SUCCESS", run("--reporters=console", "--last=1"))
                for count in (1, 2):
                    args = ("--reporters=xml", f"--last={count}")
                    with self.subTest(target=target, count=count, output="stdout"):
                        self.check_report(run(*args), count)
                    with self.subTest(target=target, count=count, output="file"):
                        path = Path(work) / f"report-{count}.xml"
                        run(*args, f"--out={path}")
                        self.check_report(path.read_bytes(), count)

                if target == "Engine":
                    # The child process writes a second console report during the parent test.
                    with self.subTest(target=target, output="stdout with child"):
                        data = run("--reporters=xml", "--no-skipped-summary=true",
                                   "--test-case=Allocator lifecycle runs in an isolated process")
                        self.check_report(data, 1, show_skips=False)


if __name__ == "__main__":
    unittest.main()
