import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from scripts.split_linux_symbols import split


@unittest.skipUnless(sys.platform == "linux", "ELF tools required")
class LinuxSymbolsTests(unittest.TestCase):
    def test_split_preserves_build_id_and_execution(self):
        with tempfile.TemporaryDirectory(prefix="Funke symbols ") as directory:
            root = Path(directory)
            game = root / "Test Player"
            symbols = root / "private"
            subprocess.run(["cc", "-g", "-Wl,--build-id=sha1", "-o", game, "-x", "c", "-"],
                           input=b"int main(void) { return 0; }", check=True)
            env = {**os.environ, "LC_ALL": "C"}
            original = subprocess.check_output(["readelf", "-n", game], text=True, env=env)
            key = re.search(r"Build ID: ([a-f0-9]+)", original)[1]
            split(game, symbols)
            debug = symbols / ".build-id" / key[:2] / (key[2:] + ".debug")
            for path in (game, debug):
                header = subprocess.check_output(["readelf", "-WSn", path], text=True, env=env)
                self.assertIn("Build ID: " + key, header)
                self.assertEqual(".debug_info" in header, path == debug)
            self.assertIn(debug.name.encode(), game.read_bytes())
            before = game.read_bytes()
            split(game, symbols)
            self.assertEqual(before, game.read_bytes())
            subprocess.run([game], check=True)
