#!/usr/bin/env python3
"""Validate the repository's own files against the schemas `funke schema` serves (Funke-CLI/schemas).

    python scripts/dev/CheckSchemas.py            every *.test.json, Tests/Input/*.json and *.material
    python scripts/dev/CheckSchemas.py <kind> <file.json> [...]

Needs the `jsonschema` package (pip install jsonschema). Exit code 1 when a file is rejected.
"""
import json
import os
import sys
from pathlib import Path

try:
    from jsonschema import Draft202012Validator
except ImportError:
    sys.exit("CheckSchemas needs the jsonschema package: pip install jsonschema")

ROOT = Path(__file__).resolve().parents[2]
KINDS = ("test-suite", "input-script", "editor-apply", "material")
SKIPPED_DIRS = {"bin", "bin-int", ".git", ".claude", "External", "vendor", "output", "tmp", "Builds", ".funke", "obj"}


def validator(kind: str) -> Draft202012Validator:
    schema = json.loads((ROOT / "Funke-CLI" / "schemas" / f"{kind}.schema.json").read_text(encoding="utf-8"))
    Draft202012Validator.check_schema(schema)
    return Draft202012Validator(schema)


def problems(check: Draft202012Validator, path: Path) -> list[str]:
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, ValueError) as error:
        return [f"unreadable: {error}"]
    errors = sorted(check.iter_errors(data), key=lambda error: list(error.absolute_path))
    return ["/".join(map(str, error.absolute_path)) + ": " + error.message for error in errors]


def repository_files() -> dict[str, list[Path]]:
    found: dict[str, list[Path]] = {"test-suite": [], "input-script": [], "material": []}
    for base, dirs, files in os.walk(ROOT):
        dirs[:] = [name for name in dirs if name not in SKIPPED_DIRS]
        for name in files:
            path = Path(base) / name
            if name.endswith(".test.json"):
                found["test-suite"].append(path)
            elif name.endswith(".material"):
                found["material"].append(path)
            elif name.endswith(".json") and path.parent.name == "Input" and path.parent.parent.name == "Tests":
                found["input-script"].append(path)
    return found


def main() -> int:
    if len(sys.argv) > 1:
        if sys.argv[1] not in KINDS or len(sys.argv) < 3:
            sys.exit(f"usage: CheckSchemas.py [<{'|'.join(KINDS)}> <file.json> ...]")
        files = {sys.argv[1]: [Path(argument) for argument in sys.argv[2:]]}
    else:
        files = repository_files()

    rejected = 0
    for kind, paths in files.items():
        check = validator(kind)
        failures = [(path, problems(check, path)) for path in paths]
        failures = [(path, found) for path, found in failures if found]
        rejected += len(failures)
        print(f"{kind}: {len(paths)} file(s), {len(failures)} rejected")
        for path, found in failures:
            print(f"  {path}")
            for line in found[:5]:
                print(f"    {line}")
    return 1 if rejected else 0


if __name__ == "__main__":
    sys.exit(main())
