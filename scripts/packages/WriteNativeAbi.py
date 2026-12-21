#!/usr/bin/env python3
"""Write the .funkeabi sidecar next to a freshly linked native package library.

PackageHost refuses a native package whose sidecar is missing or names a different engine binary.
Windows project workspaces use the PowerShell equivalent in premake/package-loader.lua.

Usage:
    WriteNativeAbi.py <package library> standalone_c
    WriteNativeAbi.py <package library> engine_cpp <engine library> [<engine package directory> <entity bits>]
"""

from __future__ import annotations

import hashlib
import os
import sys
from pathlib import Path


def reuse_digest(library: Path, package: Path, entity_bits: int) -> str:
    # Match PackageBuildCache::ReuseDigest across source checkouts and staged SDKs.
    digest = hashlib.sha256(f"{entity_bits}\n{hashlib.sha256(library.read_bytes()).hexdigest()}".encode("ascii"))
    inputs = {}
    for directory, subdirs, files in os.walk(package):
        subdirs[:] = [name for name in subdirs if name not in {".git", "bin", "obj", "tests"}]
        for name in files:
            path = Path(directory) / name
            inputs[path.relative_to(package).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    for name in sorted(inputs):
        digest.update(name.encode("utf-8") + b"\0" + inputs[name].encode("ascii"))
    return digest.hexdigest()


def main() -> int:
    if len(sys.argv) < 3 or sys.argv[2] not in ("standalone_c", "engine_cpp"):
        print(__doc__, file=sys.stderr)
        return 2
    library = Path(sys.argv[1])
    boundary = sys.argv[2]
    lines = ["schema=1", f"boundary={boundary}"]
    if boundary == "engine_cpp":
        if len(sys.argv) not in (4, 6):
            print(__doc__, file=sys.stderr)
            return 2
        engine = Path(sys.argv[3])
        if not engine.is_file():
            print(f"WriteNativeAbi: matching engine library was not built: {engine}", file=sys.stderr)
            return 1
        lines.append("engine_sha256=" + hashlib.sha256(engine.read_bytes()).hexdigest())
        if len(sys.argv) == 6:
            lines.append("reuse_sha256=" + reuse_digest(library, Path(sys.argv[4]), int(sys.argv[5])))
    Path(str(library) + ".funkeabi").write_text("\n".join(lines) + "\n", encoding="ascii")
    return 0


if __name__ == "__main__":
    sys.exit(main())
