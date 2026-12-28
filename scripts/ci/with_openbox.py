#!/usr/bin/env python3
"""Run an Xvfb client once Openbox has finished starting."""

import shlex
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def run(manager: str, command: list[str], timeout: float = 10.0) -> int:
    # SDL can hang mapping its first window if Openbox takes control mid-launch.
    with tempfile.TemporaryDirectory(prefix="funke-openbox-") as directory:
        ready = Path(directory) / "ready"
        startup = shlex.join(["touch", str(ready)])
        with subprocess.Popen([manager, "--sm-disable", "--startup", startup]) as wm:
            try:
                deadline = time.monotonic() + timeout
                while not ready.exists():
                    if wm.poll() is not None:
                        print(f"Openbox exited during startup (status {wm.returncode}).", file=sys.stderr)
                        return 1
                    if time.monotonic() >= deadline:
                        print(f"Openbox did not start within {timeout:g} seconds.", file=sys.stderr)
                        return 1
                    time.sleep(0.05)
                return subprocess.run(command).returncode
            finally:
                if wm.poll() is None:
                    wm.terminate()
                    try:
                        wm.wait(timeout=2)
                    except subprocess.TimeoutExpired:
                        wm.kill()


if __name__ == "__main__":
    raise SystemExit(run(sys.argv[1], sys.argv[2:]))
