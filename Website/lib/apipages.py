"""One page per C# type, and the API index."""

import html
import re
from collections import OrderedDict

from . import layout, markdown
from .categories import bare
from .highlight import block, highlight

GROUPS = [("value", "Values"), ("constructor", "Constructors"), ("field", "Fields"), ("property", "Properties"), ("method", "Methods"),
    ("event", "Events"), ("operator", "Operators")]
KINDS = {"class": "class", "struct": "struct", "enum": "enum", "interface": "interface"}
STANDARD = {
    "Equals": "Whether two values are equal.",
    "CompareTo": "Orders two values for sorting: negative when this one comes first, 0 when they are equal.",
    "Dispose": "Frees what this object holds. A `using` statement calls it for you.",
    "GetEnumerator": "Lets `foreach` walk over the elements.",
    "Deconstruct": "Splits the value into variables, as in `var (a, b) = value;`.",
    "MoveNext": "Goes to the next element. `foreach` calls it.",
    "Current": "The element `foreach` is at.",
}


class Linker:
    """Finds the page behind a type or member name used in code or text."""

    def __init__(self, types):
        self.types, self.targets = types, {}
        simple = {}
        for entry in types.values():
            if entry.is_enumerator:
                continue
            entry.page = f"api/{re.sub(r'^funke[.]', '', entry.slug)}.html"
            self.targets[entry.full] = self.targets[bare(entry.full)] = entry
            self.targets.setdefault(bare(entry.display), entry)
            self.targets.setdefault(entry.display, entry)
            simple.setdefault(bare(entry.display).split(".")[-1], []).append(entry)
        for name, entries in simple.items():
            if len(entries) == 1:
                self.targets.setdefault(name, entries[0])
        self.members = {entry.full: {m["name"] for m in entry.members} for entry in types.values()}
        self.extensions = {}        # type name -> {method: static class that adds it}
        for entry in types.values():
            for member in entry.members:
                receiver = re.search(r"\(this ([\w.]+)", member["signature"])
                if receiver:
                    self.extensions.setdefault(receiver.group(1), {}).setdefault(member["name"], entry)

    def find(self, name):
        """(type, member or '') for 'Rigidbody2D', 'Input.GetKey(KeyCode.A)', 'Ref<T>', or None."""
        name = re.sub(r"\(.*$", "", name.strip(), flags=re.S)
        if name in self.targets:
            return self.targets[name], ""
        if not re.fullmatch(r"[A-Z][\w.]*(<[\w, ]*>)?[\w.]*", name):
            return None
        plain = bare(name)
        if plain in self.targets:
            return self.targets[plain], ""
        owner, _, member = plain.rpartition(".")
        entry = self.targets.get(owner)
        while entry:
            if member in self.members[entry.full]:
                return entry, member
            extension = self.extensions.get(bare(entry.display), {}).get(member)
            if extension:
                return extension, member
            entry = self.types.get(entry.base) if entry.base else None
        return None

    def from_page(self, path, own=None):
        """link functions as seen from one page: (for running text, for C# code)."""
        def text(name):
            found = self.find(name)
            if not found or (found[0] is own and not found[1]):
                return None
            return layout.relative(path, found[0].page + (f"#{found[1]}" if found[1] else ""))

        def code(name):
            entry = self.targets.get(name)
            return layout.relative(path, entry.page) if entry and entry is not own else None

        return text, code


def badge(entry):
    return f'<span class="kind {entry.kind}">{KINDS[entry.kind]}</span>'


def shown_signature(member):
    """Everything here is public, so the word only costs room."""
    signature = re.sub(r"^public (override |virtual |sealed )*", "", member["signature"])
    return re.sub(r"\breadonly (?=.*\{ get)", "", signature)


def paragraphs(renderer, text):
    return "".join(f"<p>{renderer.inline(part)}</p>" for part in re.split(r"\n\s*\n", text) if part.strip())


def member_group(entry, kind, title, members, renderer, code_link):
    anchor = title.lower()
    if kind == "value":
        described = any(m.get("summary") for m in members)
        rows = []
        for member in members:
            name, _, number = member["signature"].partition(" = ")
            text = f"<td>{renderer.inline(member.get('summary', ''))}</td>" if described else ""
            rows.append(f'<tr id="{member["name"]}"><td><code>{html.escape(name)}</code></td><td class="number">{html.escape(number)}</td>{text}</tr>')
        head = "<tr><th>Name</th><th>Number</th>" + ("<th>Meaning</th>" if described else "") + "</tr>"
        content = f'<div class="table values"><table><thead>{head}</thead><tbody>{"".join(rows)}</tbody></table></div>'
        names = members
    else:
        names, rows = OrderedDict(), []
        for member in members:
            names.setdefault(member["name"], []).append(member)
        for name, overloads in names.items():
            identifier = f' id="{name}"' if kind not in ("constructor", "operator") else ""
            parts, last = [], None
            for member in overloads:
                text = member.get("summary") or (STANDARD.get(name, "") if kind == "method" or name == "Current" else "")
                parts.append(f'<pre class="signature"><code>{highlight(shown_signature(member), "csharp", code_link)}</code></pre>')
                notes = []
                if text and text != last:
                    notes.append(paragraphs(renderer, text))
                    last = text
                if member.get("obsolete"):
                    notes.append(f'<p class="obsolete">Obsolete: {renderer.inline(member["obsolete"])}</p>')
                for parameter, meaning in (member.get("params") or {}).items():
                    notes.append(f'<p><code>{html.escape(parameter)}</code>: {renderer.inline(meaning)}</p>')
                if member.get("returns"):
                    notes.append(f'<p>Returns {renderer.inline(member["returns"][0].lower() + member["returns"][1:])}</p>')
                if member.get("remarks"):
                    notes.append(paragraphs(renderer, member["remarks"]))
                if notes:
                    parts.append(f'<div class="says">{"".join(notes)}</div>')
            rows.append(f'<div class="member"{identifier}>{"".join(parts)}</div>')
        content = "".join(rows)
    return (f'<details class="members" id="{anchor}" open><summary><h2>{title}</h2><span>{len(names)}</span></summary>{content}</details>',
        (2, title, anchor), [(3, m, m) for m in (dict.fromkeys(m["name"] for m in members)) if kind not in ("constructor", "operator")])


def mentions(types):
    """full name -> types whose signatures use it, for 'Used by'."""
    names = {}
    for entry in types.values():
        if not entry.is_enumerator:
            names.setdefault(bare(entry.display).split(".")[-1], entry)
    used = {}
    for entry in types.values():
        words = set(re.findall(r"\b[A-Z]\w+", " ".join(m["signature"] for m in entry.members if m["kind"] not in ("constructor", "value"))))
        for word in words:
            target = names.get(word)
            if target and target is not entry and not entry.is_enumerator:
                used.setdefault(target.full, []).append(entry)
    return used


def type_page(site, entry, categories, used):
    path = entry.page
    text_link, code_link = site.linker.from_page(path, entry)

    def own_or_other(name):
        """`Mass` on the Rigidbody2D page means its own member."""
        plain = re.sub(r"\(.*$", "", name.strip())
        if plain in site.linker.members[entry.full] and re.fullmatch(r"[A-Z]\w*", plain) and any(
                m["name"] == plain and m["kind"] not in ("constructor", "operator") for m in entry.members):
            return "#" + plain
        return text_link(name)

    renderer = markdown.Renderer(link=lambda target: site.content_link(path, target), code_link=own_or_other, type_link=code_link)
    title, category_title = html.escape(entry.display), next(c[1] for c in categories if c[0] == entry.category)
    head = [f'<p class="crumbs"><a href="index.html">C# API</a><a href="index.html#{entry.category}">{html.escape(category_title)}</a></p>',
        f'<h1 class="type-name">{title}{badge(entry)}</h1>', f'<p class="lead">{renderer.inline(entry.summary)}</p>']
    if entry.obsolete:
        head.append(f'<aside class="alert warning"><p class="alert-title">Obsolete</p><p>{renderer.inline(entry.obsolete)}</p></aside>')

    signature = entry.signature if not entry.variants else entry.signature
    head.append(f'<pre class="declaration"><code>{highlight(signature, "csharp", code_link)}</code></pre>')
    facts = [f"<dt>Namespace</dt><dd><code>{html.escape(entry.namespace)}</code></dd>"]
    if entry.base and entry.base in site.types:
        base = site.types[entry.base]
        facts.append(f'<dt>Inherits</dt><dd><a href="{layout.relative(path, base.page)}"><code>{html.escape(base.display)}</code></a></dd>')
    location = site.location(entry)
    if location:
        facts.append(f'<dt>Source</dt><dd><a href="{layout.GITHUB}/blob/master/{location[0]}#L{location[1]}">{html.escape(location[0].rsplit("/", 1)[1])}</a></dd>')
    if entry.variants:
        count = len(entry.variants)
        facts.append(f"<dt>Variants</dt><dd>{count}, from {html.escape(entry.variants[0].display)} to {html.escape(entry.variants[-1].display)}</dd>")
    head.append(f'<dl class="facts">{"".join(facts)}</dl>')

    body, toc = [], []
    if entry.body:
        body.append(renderer.render(entry.body))
        toc += [(level, text, anchor) for level, text, anchor in renderer.headings if level == 2]
    if entry.details:
        body.append(f'<p class="details"><b>Details.</b> {renderer.inline(entry.details)}</p>')
    if entry.remarks and not entry.body:
        body.append(paragraphs(renderer, entry.remarks))
    if entry.examples:
        many = len(entry.examples) > 1
        body.append(f'<h2 id="example"><a class="anchor" href="#example">Example{"s" if many else ""}</a></h2>')
        toc.append((2, "Examples" if many else "Example", "example"))
        for example, code, _, _ in entry.examples:
            body.append(block(code, "csharp", code_link, example))

    groups = []
    for kind, group_title in GROUPS:
        members = [m for m in entry.members if m["kind"] == kind]
        if kind == "constructor" and len(members) == 1 and members[0]["signature"].endswith("()") and not members[0].get("summary"):
            continue        # the default constructor says nothing
        if members:
            content, heading, names = member_group(entry, kind, group_title, members, renderer, code_link)
            groups.append(content)
            toc.append(heading)
            if kind in ("property", "method", "event", "field") and len(names) <= 40:
                toc += names
    if groups:
        body.append(f'<div class="inspector">{"".join(groups)}</div>')
    elif not entry.members:
        body.append("<p>This type has no public members of its own.</p>")

    inherited, base = [], site.types.get(entry.base) if entry.base else None
    while base:
        own = {m["name"] for m in entry.members}
        names = [n for n in dict.fromkeys(m["name"] for m in base.members if m["kind"] not in ("constructor", "operator")) if n not in own]
        if names:
            links = " ".join(f'<a href="{layout.relative(path, base.page)}#{n}"><code>{n}</code></a>' for n in names)
            inherited.append(f'<p>From <a href="{layout.relative(path, base.page)}"><code>{html.escape(base.display)}</code></a>: {links}</p>')
        base = site.types.get(base.base) if base.base else None
    if inherited:
        body.append(f'<h2 id="inherited"><a class="anchor" href="#inherited">Inherited members</a></h2><div class="name-list">{"".join(inherited)}</div>')
        toc.append((2, "Inherited members", "inherited"))
    extensions = site.linker.extensions.get(bare(entry.display), {})
    if extensions:
        links = " ".join(f'<a href="{layout.relative(path, owner.page)}#{name}"><code>{name}</code></a>' for name, owner in extensions.items())
        body.append(f'<h2 id="extensions"><a class="anchor" href="#extensions">Extension methods</a></h2>'
            f'<p>Defined in other classes, but called like members of <code>{html.escape(entry.display)}</code>.</p><p class="name-list">{links}</p>')
        toc.append((2, "Extension methods", "extensions"))
    users = sorted(used.get(entry.full, []), key=lambda e: (e.category != entry.category, e.display.lower()))
    if users:
        shown = "".join(f'<a href="{layout.relative(path, u.page)}"><code>{html.escape(u.display)}</code></a> ' for u in users[:16])
        rest = f"and {len(users) - 16} more" if len(users) > 16 else ""
        body.append(f'<h2 id="used-by"><a class="anchor" href="#used-by">Used by</a></h2><p class="name-list">{shown}{rest}</p>')
        toc.append((2, "Used by", "used-by"))

    site.write(path, entry.display, "".join(head) + "\n".join(body), section="api", side=side(path, categories, entry.category),
        side_title="C# API", toc=layout.contents(toc), description=plain(renderer, entry.summary))


def plain(renderer, text):
    return html.unescape(re.sub(r"<[^>]+>", "", renderer.inline(text)))


def side(path, categories, current):
    out = [f'<a class="side-home" href="{layout.relative(path, "api/index.html")}"{" aria-current=\"page\"" if path == "api/index.html" else ""}>All types</a>']
    for identifier, title, _, groups in categories:
        if identifier != current:
            out.append(f'<a class="side-link" href="{layout.relative(path, "api/index.html")}#{identifier}">{html.escape(title)}</a>')
            continue
        rows = []
        for group, entries in groups:
            if len(groups) > 1:
                rows.append(f'<li class="side-group">{html.escape(group)}</li>')
            rows += [f'<li><a href="{layout.relative(path, e.page)}"{" aria-current=\"page\"" if e.page == path else ""}>{html.escape(e.display)}</a></li>' for e in entries]
        out.append(f'<details open><summary>{html.escape(title)}</summary><ul>{"".join(rows)}</ul></details>')
    return "".join(out)


def index_page(site, categories, intro):
    path = "api/index.html"
    text_link, code_link = site.linker.from_page(path)
    renderer = markdown.Renderer(link=lambda target: site.content_link(path, target), code_link=text_link, type_link=code_link)
    body = [renderer.render(intro),
        '<label class="field filter"><span class="visually-hidden">Filter types</span>' + layout.icon("search")
        + '<input id="api-filter" type="search" placeholder="Filter types by name or purpose" autocomplete="off"></label>'
        '<p id="api-none" hidden>No type matches. The search in the header also looks through members and guides.</p>']
    toc = []
    for identifier, title, summary, groups in categories:
        toc.append((2, title, identifier))
        lists = []
        for group, entries in groups:
            heading = f"<h3>{html.escape(group)}</h3>" if len(groups) > 1 else ""
            rows = "".join(f'<li><a href="{layout.relative(path, e.page)}"><code class="{e.kind}">{html.escape(e.display)}</code></a>'
                f"<span>{re.sub(r'</?a[^>]*>', '', renderer.inline(e.summary))}</span></li>" for e in entries)
            lists.append(f'<div class="api-group">{heading}<ul class="api-list">{rows}</ul></div>')
        body.append(f'<section class="api-category" id="{identifier}"><h2><a class="anchor" href="#{identifier}">{html.escape(title)}</a></h2>'
            f"<p>{html.escape(summary)}</p>{''.join(lists)}</section>")
    site.write(path, "C# API", "\n".join(body), section="api", side=side(path, categories, None), side_title="C# API",
        toc=layout.contents(toc), description="Every class, struct, enum and interface of the Funke C# API, with explanations and examples.")
