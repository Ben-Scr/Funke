#!/usr/bin/env python3
"""Changelog fragments: one file per change instead of edits to the shared CHANGELOG.md.

Parallel sessions all wrote into the [Unreleased] list of CHANGELOG.md, so every commit had to split other
sessions' entries out of the file by hand. Now each change writes its own file:

    changes/<Section>/<short-name>.md     Section: Added, Changed, Performance, Fixed, Agent development, Documentation

The file holds the entry exactly as it will appear in the changelog, starting with "- " (more lines may follow).

    python scripts/dev/Changelog.py new <short-name> --section Fixed   create a fragment to fill in
    python scripts/dev/Changelog.py check                               validate every fragment (exit 1 on problems)
    python scripts/dev/Changelog.py preview                             print [Unreleased] with the fragments merged
    python scripts/dev/Changelog.py assemble                            merge them into CHANGELOG.md and delete them

Run `assemble` before a release; scripts/generate_build_metadata.py refuses a release tag while fragments are left.
"""
from __future__ import annotations

import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CHANGELOG = ROOT / "CHANGELOG.md"
CHANGES = ROOT / "changes"
SECTIONS = ("Added", "Changed", "Performance", "Fixed", "Agent development", "Documentation")
NAME = re.compile(r"^[a-z0-9][a-z0-9-]*$")

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass


def fragments() -> list[tuple[str, Path]]:
    found = []
    if not CHANGES.is_dir():
        return found
    for path in sorted(CHANGES.rglob("*.md")):
        if path.name.lower() == "readme.md":
            continue
        found.append((path.parent.name if path.parent != CHANGES else "", path))
    return found


def problems() -> list[str]:
    issues = []
    for section, path in fragments():
        rel = path.relative_to(ROOT).as_posix()
        if section not in SECTIONS:
            issues.append(f"{rel}: folder must be one of {', '.join(SECTIONS)}")
        text = path.read_text(encoding="utf-8-sig").strip()
        if not text:
            issues.append(f"{rel}: empty")
        elif not text.startswith("- "):
            issues.append(f"{rel}: must start with \"- \" like a changelog list entry")
        if not NAME.match(path.stem):
            issues.append(f"{rel}: use a lowercase-dashed file name")
    return issues


def merged(changelog: str) -> str:
    """CHANGELOG.md text with every fragment added at the top of its [Unreleased] section."""
    nl = "\r\n" if "\r\n" in changelog else "\n"
    lines = changelog.split(nl)
    try:
        start = lines.index("## [Unreleased]")
    except ValueError:
        raise SystemExit("CHANGELOG.md has no '## [Unreleased]' heading")
    end = next((i for i in range(start + 1, len(lines)) if lines[i].startswith("## [")), len(lines))
    by_section: dict[str, list[str]] = {}
    for section, path in fragments():
        entry = path.read_text(encoding="utf-8-sig").strip().replace("\r\n", "\n").split("\n")
        by_section.setdefault(section, []).extend(entry)
    for section in SECTIONS:
        entries = by_section.get(section)
        if not entries:
            continue
        heading = f"### {section}"
        position = next((i for i in range(start + 1, end) if lines[i] == heading), None)
        if position is None:
            # A new section goes in the usual order, before the first section that follows it.
            later = [f"### {s}" for s in SECTIONS[SECTIONS.index(section) + 1:]]
            position = next((i for i in range(start + 1, end) if lines[i] in later), end)
            lines[position:position] = [heading, "", *entries, ""]
            end += len(entries) + 3
            continue
        insert = position + 1
        if insert < len(lines) and lines[insert] == "":
            insert += 1
        lines[insert:insert] = entries
        end += len(entries)
    return nl.join(lines)


def main() -> int:
    args = sys.argv[1:]
    command = args[0] if args else "check"
    if command == "new":
        if len(args) < 2:
            sys.exit("usage: Changelog.py new <short-name> --section <Section>")
        name = args[1]
        section = args[args.index("--section") + 1] if "--section" in args else "Fixed"
        if section not in SECTIONS or not NAME.match(name):
            sys.exit(f"section must be one of {', '.join(SECTIONS)}; name lowercase-dashed")
        path = CHANGES / section / f"{name}.md"
        if path.exists():
            sys.exit(f"{path.relative_to(ROOT).as_posix()} exists")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("- **What changed for the user.** Why it matters, how to use it. [Doc](Github-Docs/Documentation/...)\n", encoding="utf-8")
        print(path.relative_to(ROOT).as_posix())
        return 0
    if command == "check":
        issues = problems()
        for issue in issues:
            print(f"FAIL  {issue}")
        print(f"changes: {len(fragments())} fragment(s), {len(issues)} problem(s)")
        return 1 if issues else 0
    if command in ("preview", "assemble"):
        issues = problems()
        if issues:
            for issue in issues:
                print(f"FAIL  {issue}")
            return 1
        raw = CHANGELOG.read_bytes()
        text = merged(raw.decode("utf-8-sig"))
        if command == "preview":
            nl = "\r\n" if "\r\n" in text else "\n"
            lines = text.split(nl)
            start = lines.index("## [Unreleased]")
            end = next((i for i in range(start + 1, len(lines)) if lines[i].startswith("## [")), len(lines))
            print("\n".join(lines[start:end]))
            return 0
        count = len(fragments())
        temp = CHANGELOG.with_suffix(".md.tmp")
        temp.write_bytes(text.encode("utf-8"))
        os.replace(temp, CHANGELOG)  # atomic: other sessions may read it at the same time
        for _, path in fragments():
            path.unlink()
        print(f"merged {count} fragment(s) into CHANGELOG.md")
        return 0
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main())
