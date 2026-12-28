#!/usr/bin/env python3
"""Builds the Funke website into Website/dist. Needs Python 3.12+ and a built ScriptCore, nothing else.

  python Website/build.py            build and check every internal link
  python Website/build.py --serve    build, then serve it at http://localhost:8080
"""

import argparse
import functools
import html
import html.parser
import http.server
import json
import posixpath
import re
import socket
import threading
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from lib import apimodel, apipages, categories, examples, guides, layout, markdown  # noqa: E402
from lib.highlight import block  # noqa: E402

SITE = apimodel.SITE


class Site:
    def __init__(self, output):
        self.output, self.problems, self.pages = output, [], {}
        self.version, self.types = apimodel.load_types()
        self.problems += apimodel.apply_docs(self.types)
        self.problems += apimodel.missing_docs(self.types)
        self.locations = apimodel.source_locations()
        self.linker = apipages.Linker(self.types)
        self.links = guides.Links(self)

    def location(self, entry):
        bare = categories.bare
        for name in (bare(entry.display).split(".")[-1], bare(entry.display).split(".")[0], bare(entry.name) + "1"):
            if name in self.locations:
                return self.locations[name]
        return None

    def content_link(self, path, target):
        """Links in the API texts: '/learn/input.html' or a full address."""
        return layout.relative(path, target[1:]) if target.startswith("/") else target

    def write(self, path, title, body, **options):
        options.setdefault("version", f"Funke {self.version}")
        text = layout.page(path, title, body, **options)
        target = self.output / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text, "utf-8", newline="\n")
        self.pages[path] = text

    def fragment(self, name, page):
        """A piece of Markdown from content/pages."""
        guide = guides.read(guides.CONTENT / "pages" / name, page)
        return guides.render(self, guide)[0]


def home(site):
    text = (guides.CONTENT / "home.html").read_text("utf-8")
    _, code_link = site.linker.from_page("index.html")

    def code(match):
        attributes = dict(re.findall(r'(\w+)="([^"]*)"', match.group(1)))
        return block(match.group(2).strip("\n"), attributes["lang"], code_link, attributes.get("title", ""))

    text = re.sub(r"<code-block([^>]*)>(.*?)</code-block>", code, text, flags=re.S)
    text = re.sub(r"\{\{icon ([\w]+)\}\}", lambda m: layout.icon(m.group(1)), text)
    text = text.replace("{{types}}", str(sum(1 for t in site.types.values() if not t.is_enumerator)))
    site.write("index.html", "Funke: an open source engine for 2D and 3D games", text, layout="home", scripts=["static/home.js"],
        description="Funke is an open source engine for 2D and 3D games. Script it in C#, C++ or Bolt and export to desktop, mobile and the web.")


def single(site, folder, section):
    """Packages, news and community: one column pages without a side tree."""
    loaded = guides.load_folder(folder)
    for guide in loaded:
        site.links.add(guide)
    return loaded


def write_single(site, loaded, section):
    for guide in loaded:
        body, _ = guides.render(site, guide)
        date = f'<p class="date">{html.escape(guide.meta["date"])}</p>' if guide.meta.get("date") else ""
        wide = " wide" if guide.meta.get("wide") else ""
        site.write(guide.page, guide.title, f"<h1>{html.escape(guide.title)}</h1>{date}{body}", section=section, layout=f"docs single{wide}",
            description=guide.summary)


def search_index(site, types, pages):
    entries = {
        "types": [[t.display, t.page, t.kind, re.sub(r"[`\[\]*]", "", t.summary),
            "|".join(dict.fromkeys(m["name"] for m in t.members if m["kind"] not in ("constructor", "operator")))] for t in types],
        "pages": [[g.title, g.page, label, g.summary, [[h[1], h[2]] for h in g.headings]] for label, group in pages for g in group],
    }
    text = "window.funkeSearch=" + json.dumps(entries, ensure_ascii=False, separators=(",", ":")) + ";\n"
    (site.output / "static/search-index.js").write_text(text, "utf-8", newline="\n")


class Balance(html.parser.HTMLParser):
    """Finds the first tag that is closed in the wrong place."""
    VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}
    OPTIONAL = {"p", "li", "td", "th", "tr", "dt", "dd"}
    SVG = {"path", "circle", "rect", "line", "polyline", "use", "ellipse"}

    def __init__(self):
        super().__init__()
        self.open, self.problem = [], ""

    def handle_starttag(self, tag, attributes):
        if tag not in self.VOID and tag not in self.SVG:
            self.open.append((tag, self.getpos()[0]))

    def handle_startendtag(self, tag, attributes):
        pass

    def handle_endtag(self, tag):
        if self.problem or tag in self.SVG:
            return
        while self.open and self.open[-1][0] != tag and self.open[-1][0] in self.OPTIONAL:
            self.open.pop()
        if self.open and self.open[-1][0] == tag:
            self.open.pop()
        else:
            self.problem = f"</{tag}> in line {self.getpos()[0]} while <{self.open[-1][0]}> from line {self.open[-1][1]} is open" if self.open else f"</{tag}> without a start"


def check_markup(site):
    problems = []
    for path, text in site.pages.items():
        balance = Balance()
        balance.feed(text)
        if balance.problem:
            problems.append(f"{path}: {balance.problem}")
    return problems


def check_links(site):
    """Every internal link, picture and anchor must exist."""
    anchors = {path: set(re.findall(r'\sid="([^"]+)"', text)) | set(re.findall(r'<a\s+(?:id|name)="([^"]+)"', text)) for path, text in site.pages.items()}
    files = {file.relative_to(site.output).as_posix() for file in site.output.rglob("*") if file.is_file()}
    problems = set()
    for path, text in site.pages.items():
        folder = posixpath.dirname(path)
        for target in re.findall(r'\s(?:href|src|poster|data-src)="([^"]*)"', text):
            target = html.unescape(target)
            if re.match(r"^(https?:|mailto:|data:)", target):
                continue
            address, _, anchor = target.partition("#")
            full = posixpath.normpath(posixpath.join(folder, address)) if address else path
            if full not in site.pages:
                if full not in files:
                    problems.add(f"{path}: no such file: {target}")
            elif anchor and anchor not in anchors[full]:
                problems.add(f"{path}: no such anchor: {target}")
    return sorted(problems)


def build(output):
    # Only ever clears a folder this script made.
    if output.exists():
        if output.name != "dist":
            raise SystemExit(f"{output} exists and is not a 'dist' folder; delete it yourself first")
        shutil.rmtree(output)
    shutil.copytree(SITE / "static", output / "static")

    site = Site(output)
    listed = categories.assign(site.types, site.locations)
    learn, manual = guides.load_folder("learn"), guides.load_manual()
    recipes = guides.load_folder("examples")
    for guide in learn + recipes + [g for _, group in manual for g in group]:
        site.links.add(guide)
    singles = [(section, single(site, section, section)) for section in ("packages", "news", "community")]

    home(site)
    guides.write_all(site, learn, manual)
    examples.write_all(site, recipes)
    for section, loaded in singles:
        write_single(site, loaded, section)
    used = apipages.mentions(site.types)
    pages = [entry for _, _, _, groups in listed for _, entries in groups for entry in entries]
    for entry in pages:
        apipages.type_page(site, entry, listed, used)
    apipages.index_page(site, listed, (guides.CONTENT / "pages/api-index.md").read_text("utf-8"))
    search_index(site, pages, [("Guide", learn), ("Example", recipes), ("Manual", [g for _, group in manual for g in group])]
        + [(section.capitalize(), loaded) for section, loaded in singles])

    problems = site.problems + check_markup(site) + check_links(site)
    size = sum(f.stat().st_size for f in output.rglob("*") if f.is_file()) / 1e6
    print(f"{len(site.pages)} pages ({len(pages)} API types), {size:.1f} MB in {output}")
    for problem in problems[:60]:
        print(problem)
    print(f"{len(problems)} problem(s)" if problems else "Links OK")
    return problems


class LocalServer(http.server.ThreadingHTTPServer):
    request_queue_size = 128


class LocalServer6(LocalServer):
    address_family = socket.AF_INET6


def serve(output, port):
    """Listens on both local addresses: browsers try the IPv6 one first for "localhost"."""
    http.server.SimpleHTTPRequestHandler.protocol_version = "HTTP/1.1"
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(output))
    try:
        second = LocalServer6(("::1", port), handler)
        threading.Thread(target=second.serve_forever, daemon=True).start()
    except OSError:
        pass        # no IPv6 on this computer
    print(f"http://localhost:{port}", flush=True)
    LocalServer(("127.0.0.1", port), handler).serve_forever()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--serve", action="store_true")
    parser.add_argument("--port", type=int, default=8080)
    options = parser.parse_args()
    output = SITE / "dist"
    problems = build(output)
    if options.serve:
        serve(output, options.port)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
