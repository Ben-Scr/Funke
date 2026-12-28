"""The C# API as the website sees it: Funke-ScriptCore.api.json plus the hand-written texts in content/api."""

import json
import re
from collections import OrderedDict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SITE = ROOT / "Website"
# Written by the ScriptCore build; the folder name depends on the system.
API_JSON = next(iter(sorted(ROOT.glob("bin/Release-*/Funke-ScriptCore/Funke-ScriptCore.api.json"), reverse=True)), None)
if not API_JSON:
    raise SystemExit("Funke-ScriptCore.api.json is missing. Build it first: scripts\\dev\\Build.ps1 ScriptCore")
SCRIPTCORE_DLL = API_JSON.with_name("Funke-ScriptCore.dll")

# Generated arity variants (QueryBuilder<T1> ... <T1..T8>) share one page.
FAMILIES = OrderedDict([
    ("Funke.QueryBuilder", re.compile(r"^Funke\.QueryBuilder<")),
    ("Funke.EntityQueryResult", re.compile(r"^Funke\.EntityQueryResult<")),
    ("Funke.QueryRefBuilder", re.compile(r"^Funke\.QueryRefBuilder\d")),
    ("Funke.QueryRefEntityBuilder", re.compile(r"^Funke\.QueryRefEntityBuilder\d")),
])

# The compiler marks every ref struct obsolete for old compilers; that is not a deprecation.
REF_STRUCT_MARKER = "Types with embedded references"


class ApiType:
    def __init__(self, data):
        self.name = data["name"]
        self.full = data["fullName"]
        self.namespace = data["namespace"]
        self.kind = data["kind"]
        self.signature = data["signature"]
        self.summary = data.get("summary", "")
        self.remarks = data.get("remarks", "")
        self.base = data.get("base")
        obsolete = data.get("obsolete", "")
        self.obsolete = "" if obsolete.startswith(REF_STRUCT_MARKER) else obsolete
        self.members = data["members"]
        self.variants = []          # other arities on a family page
        self.body = ""              # hand-written explanation
        self.details = ""           # the source comment, when the summary was replaced and it says more
        self.examples = []          # (title, code, source file, line)

    @property
    def display(self):
        """Name with its declaring type, without the namespace: PostProcessing2D.BloomSettings."""
        return self.full[len(self.namespace) + 1:] if self.namespace else self.full

    @property
    def slug(self):
        name = re.sub(r"<([^<>]*)>", lambda m: "-" + str(m.group(1).count(",") + 1), self.full)
        return re.sub(r"[^A-Za-z0-9.\-]", "-", name).lower()

    @property
    def is_enumerator(self):
        return self.full.endswith(".Enumerator")


class DocEntry:
    def __init__(self, name, path, line):
        self.name, self.path, self.line = name, path, line
        self.summary, self.body, self.examples, self.members = "", "", [], OrderedDict()
        self.keep_source = False    # ">+ summary": the source comment stays on the page as a note


STRUCTURE = {"name", "fullName", "namespace", "kind", "signature", "base", "obsolete"}


def escape_comments(value, key=""):
    """Source comments are plain text: `<Code>` in one is a placeholder, not HTML."""
    if isinstance(value, dict):
        return {name: escape_comments(item, name) for name, item in value.items()}
    if isinstance(value, list):
        return [escape_comments(item, key) for item in value]
    return re.sub(r"<(?=[A-Za-z/!])", r"\\<", value) if isinstance(value, str) and key not in STRUCTURE else value


def load_types(path=API_JSON):
    data = escape_comments(json.loads(Path(path).read_text("utf-8-sig")))
    types, families = OrderedDict(), {}
    for item in data["types"]:
        entry = ApiType(item)
        family = next((name for name, pattern in FAMILIES.items() if pattern.match(entry.full)), None)
        if not family:
            types[entry.full] = entry
            continue
        if family not in families:
            lead = ApiType(dict(item))
            lead.full, lead.name = family, family.rsplit(".", 1)[1]
            lead.members = []
            families[family] = types[family] = lead
        families[family].variants.append(entry)
    for lead in families.values():
        lead.variants.sort(key=lambda t: (t.full.count(","), t.full))
        # The widest arity shows nothing the narrowest does not, so its members stand for all.
        lead.members = lead.variants[0].members
        lead.signature = lead.variants[0].signature
    return data["version"], types


def parse_docs(path):
    """content/api/*.md: '# Full.Name', '> summary' (or '>+ summary'), text, ```csharp Title``` examples, '## Members' with '- `Name`: text'."""
    entries, current, in_members, fence = [], None, False, None
    body = []

    def close():
        if current:
            current.body = "\n".join(body).strip()
        body.clear()

    for number, line in enumerate(Path(path).read_text("utf-8").splitlines(), 1):
        if fence is not None:
            if line.strip() == "```":
                title, start, code = fence
                current.examples.append((title, "\n".join(code), str(path), start))
                fence = None
            else:
                fence[2].append(line)
            continue
        opened = re.match(r"^```csharp\s*(.*)$", line)
        if opened and current:
            fence = (opened.group(1).strip(), number + 1, [])
        elif line.startswith("# "):
            close()
            current, in_members = DocEntry(line[2:].strip(), str(path), number), False
            entries.append(current)
        elif not current:
            continue
        elif line.strip() == "## Members":
            in_members = True
        elif in_members:
            member = re.match(r"^- `([^`]+)`:\s*(.+)$", line)
            if member:
                current.members[member.group(1)] = member.group(2).strip()
            elif line.strip():
                raise ValueError(f"{path}:{number}: expected '- `Name`: text' in the member list, got: {line}")
        elif line.startswith(("> ", ">+ ")) and not current.summary and not "".join(body).strip():
            mark, current.summary = line.split(" ", 1)
            current.keep_source = mark == ">+"
        else:
            body.append(line)
    if fence is not None:
        raise ValueError(f"{path}: unclosed code block")
    close()
    return entries


def needs_text(member):
    """Constructors, operators and object boilerplate explain themselves; everything else needs a sentence."""
    if member.get("summary") or member["kind"] in ("constructor", "operator", "value"):
        return False
    return member["name"] not in ("Equals", "CompareTo", "Dispose", "GetEnumerator", "MoveNext", "Current", "Deconstruct")


def apply_docs(types, paths=None):
    """Adds the hand-written texts to the types. Returns the problems found."""
    problems, seen = [], {}
    for path in sorted(paths or (SITE / "content/api").glob("*.md")):
        for entry in parse_docs(path):
            target = types.get(entry.name)
            where = f"{Path(path).name}:{entry.line}"
            if not target:
                problems.append(f"{where}: no such type: {entry.name}")
                continue
            if entry.name in seen:
                problems.append(f"{where}: {entry.name} is already described at {seen[entry.name]}")
                continue
            seen[entry.name] = where
            # A short source comment says no more than the summary that replaces it.
            target.details = target.summary if entry.keep_source and len(target.summary) > 90 else ""
            target.summary = entry.summary or target.summary
            target.body = entry.body
            target.examples = entry.examples
            names = {m["name"] for m in target.members}
            for name, text in entry.members.items():
                if name not in names:
                    problems.append(f"{where}: {entry.name} has no member {name}")
                for member in target.members:
                    if member["name"] == name:
                        member["summary"] = text
    return problems


def missing_docs(types, only=None):
    missing = []
    for full, entry in types.items():
        if only is not None and full not in only:
            continue
        if entry.is_enumerator:
            continue
        if not entry.summary:
            missing.append(f"{full}: no summary")
        for name in OrderedDict.fromkeys(m["name"] for m in entry.members if needs_text(m)):
            missing.append(f"{full}.{name}: no description")
    return missing


def source_locations():
    """Type name (without namespace and generics) -> (repository path, line) of its declaration."""
    found = {}
    declaration = re.compile(r"^\s*public\s[\w\s]*?\b(?:class|struct|enum|interface)\s+(\w+)")
    for path in sorted((ROOT / "Funke-ScriptCore/Source/Funke").rglob("*.cs")):
        if "Interop" in path.parts or "Internal" in path.parts:
            continue
        for number, line in enumerate(path.read_text("utf-8-sig").splitlines(), 1):
            match = declaration.match(line)
            if match:
                found.setdefault(match.group(1), (path.relative_to(ROOT).as_posix(), number))
    return found
