"""Keep a private GNU build-ID debug file and publish the stripped ELF atomically."""

import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path


def split(binary: Path, symbols: Path) -> None:
    headers = subprocess.check_output(["readelf", "-W", "-S", "-n", binary], text=True,
                                      env={**os.environ, "LC_ALL": "C"})
    if ".symtab" not in headers and ".debug_info" not in headers:
        return
    identity = re.search(r"Build ID: ([0-9a-f]{4,})", headers)
    if not identity:
        raise ValueError(f"No GNU build ID in {binary}")
    key = identity[1]
    debug = symbols / ".build-id" / key[:2] / (key[2:] + ".debug")
    debug.parent.mkdir(parents=True, exist_ok=True)
    # Keep temporary files on their destination filesystems. A failed tool leaves the linked ELF intact.
    with tempfile.TemporaryDirectory(dir=debug.parent) as private, tempfile.TemporaryDirectory(dir=binary.parent) as stage:
        sidecar = Path(private) / debug.name
        stripped = Path(stage) / binary.name
        subprocess.run(["objcopy", "--only-keep-debug", binary, sidecar], check=True)
        subprocess.run(["strip", "--strip-unneeded", "-o", stripped, binary], check=True)
        subprocess.run(["objcopy", f"--add-gnu-debuglink={sidecar}", stripped], check=True)
        sidecar.replace(debug)
        stripped.replace(binary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("symbols", type=Path)
    args = parser.parse_args()
    split(args.binary, args.symbols)
