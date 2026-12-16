# Changelog fragments

One file per change instead of edits to the shared `CHANGELOG.md`, so parallel sessions never touch the same lines.

Write `changes/<Section>/<short-name>.md` with the entry exactly as it will appear in the changelog:

```markdown
- **What changed for the user.** Why it matters and how to use it. [Doc](Github-Docs/Documentation/...)
```

Sections: `Added`, `Changed`, `Performance`, `Fixed`, `Agent development`, `Documentation`. File names are lowercase with dashes.

```powershell
python scripts/dev/Changelog.py check      # validate every fragment
python scripts/dev/Changelog.py preview    # [Unreleased] with the fragments merged
python scripts/dev/Changelog.py assemble   # merge into CHANGELOG.md and delete the fragments (before a release)
```

A release build refuses a tag while fragments are left here.
