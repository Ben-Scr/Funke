"""Pages written in Markdown: our own content/ and the engine manual from Github-Docs."""

import html
import posixpath
import re
import shutil

from . import layout, markdown
from .apimodel import ROOT, SITE

DOCS = ROOT / "Github-Docs/Documentation"
CONTENT = SITE / "content"

# The part of Github-Docs written for people who make games. Measurements and verification reports stay on GitHub.
MANUAL = [
    ("Editor", "Editor", ["Editor", "Building-and-Shipping", "Platform-Packages", "Command-Line", "Testing", "Editor-Bridge", "MCP-Server",
        "Prefab-Variants", "String-Tables", "Build-Asset-Validation", "View-Rendering", "Installer"]),
    ("Graphics", "Engine-Core", ["3D", "Custom-Shaders", "Lighting-2D", "Mesh-Renderer-2D", "Terrain-2D", "Graphics-Settings", "Web-Rendering"]),
    ("Engine", "Engine-Core", ["Engine-Modules", "Scenes", "Physics-2D", "Physics-3D", "Physics-Layers", "Animation", "Camera-Follow",
        "Spatial-Audio", "Navigation-and-Worlds", "Coordinate-Precision", "Cooperative-Loading", "Localization", "World-Space-UI",
        "Scroll-Views", "UI-Focus-Order", "Startup-Processes", "Platform-Layer", "Debug-Statistics"]),
    ("Scripting", "Scripting", ["Scripting", "Component-Access-Lifetimes", "Script-Analyzer", "Bolt"]),
    ("Entities and jobs", "Engine-Core", ["ECS", "Job-System", "Multithreading-Settings"]),
    ("Assets", "Assets", ["Assets", "Data-Assets", "Font-Fallbacks", "Resizable-UI-Images", "Text-Shaping"]),
    ("Packages", "Packages", ["Package-System", "Writing-Packages", "Funke-UI"]),
    ("Reference", "Reference", ["Third-Party-Libraries", "Release-Compatibility"]),
]


class Guide:
    def __init__(self, source, page, text, meta):
        self.source, self.page, self.text, self.meta = source, page, text, meta
        heading = re.search(r"^# (.+)$", text, re.M)
        self.title = meta.get("title") or (heading.group(1).strip() if heading else source.stem.replace("-", " "))
        self.summary = meta.get("summary", "")
        self.headings = []


def read(source, page):
    meta, text = markdown.front_matter(source.read_text("utf-8-sig").replace("\r\n", "\n"))
    return Guide(source, page, text, meta)


def load_folder(name):
    guides = [read(path, f"{name}/{path.stem}.html") for path in sorted((CONTENT / name).glob("*.md"))]
    return sorted(guides, key=lambda g: (int(g.meta.get("order", 999)), g.title))


def load_manual():
    groups, seen = [], {}
    for title, folder, names in MANUAL:
        guides = []
        for name in names:
            source = DOCS / folder / f"{name}.md"
            if not source.exists():
                raise SystemExit(f"{source.relative_to(ROOT).as_posix()} is missing, but MANUAL in Website/lib/guides.py lists it. Was it moved, or not committed?")
            page = f"manual/{name.lower()}.html"
            if page in seen:
                raise SystemExit(f"{source}: {page} is already used by {seen[page]}")
            seen[page] = source
            guides.append(read(source, page))
        groups.append((title, guides))
    limits = read(DOCS / "Known-Limitations.md", "manual/known-limitations.html")
    groups[-1][1].insert(0, limits)
    return groups


class Links:
    """Resolves links between Markdown files to pages of this site, or to the file on GitHub."""

    def __init__(self, site):
        self.site, self.pages = site, {}

    def add(self, guide):
        self.pages[guide.source.resolve().as_posix().lower()] = guide

    def resolve(self, guide, target):
        if re.match(r"^(https?:|mailto:|#)", target):
            return target
        address, mark, anchor = target.partition("#")
        if address.startswith("/"):
            return layout.relative(guide.page, address[1:] + mark + anchor)
        if address.startswith("repo:"):
            return f"{layout.GITHUB}/{'tree' if (ROOT / address[5:]).is_dir() else 'blob'}/master/{address[5:]}{mark}{anchor}"
        source = (guide.source.parent / address).resolve()
        found = self.pages.get(source.as_posix().lower())
        if found:
            return layout.relative(guide.page, found.page + mark + anchor)
        try:
            inside = source.relative_to(ROOT).as_posix()
        except ValueError:
            self.site.problems.append(f"{guide.source.name}: link leaves the repository: {target}")
            return target
        if not source.exists():
            self.site.problems.append(f"{guide.source.name}: link to a missing file: {target}")
        return f"{layout.GITHUB}/{'tree' if source.is_dir() else 'blob'}/master/{inside}{mark}{anchor}"

    def image(self, guide, target):
        if re.match(r"^https?:", target):
            return target
        if target.startswith("/"):
            return layout.relative(guide.page, target[1:])
        source = (guide.source.parent / target).resolve()
        if not source.exists():
            self.site.problems.append(f"{guide.source.name}: missing image: {target}")
            return target
        name = f"static/manual/{source.stem.lower()}{source.suffix.lower()}"
        (self.site.output / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, self.site.output / name)
        return layout.relative(guide.page, name)


def raw_html_links(site, guide, body):
    """Links and pictures written as HTML inside Markdown."""
    def href(match):
        target = html.unescape(match.group(2))
        return match.group(0) if posixpath.isabs(target) else f'{match.group(1)}{html.escape(site.links.resolve(guide, target))}"'
    return re.sub(r'(<a\s+href=")((?!https?:|#|mailto:)[^"]+\.md[^"]*)"', href, body)


def render(site, guide):
    """(HTML without the first heading, headings) of a guide."""
    text_link, code_link = site.linker.from_page(guide.page)
    renderer = markdown.Renderer(link=lambda target: site.links.resolve(guide, target), image=lambda target: site.links.image(guide, target),
        code_link=text_link, type_link=code_link)
    text = re.sub(r"\A\s*# .+\n", "", guide.text) if not guide.meta.get("title") else guide.text
    body = raw_html_links(site, guide, renderer.render(text))
    guide.headings = [h for h in renderer.headings if h[0] in (2, 3)]
    if not guide.summary:
        first = re.search(r"<p>(.*?)</p>", body, re.S)
        guide.summary = html.unescape(re.sub(r"<[^>]+>", "", first.group(1))).strip()[:200] if first else ""
    return body, renderer


def write_all(site, learn, manual):
    """Learn and manual share one side tree."""
    parts = []
    for guide in learn:
        group = guide.meta.get("group", "Guides")
        if not parts or parts[-1][0] != group:
            parts.append((group, []))
        parts[-1][1].append(guide)
    chain = [guide for _, guides in parts for guide in guides]

    def side(page):
        rows = [f'<a class="side-home" href="{layout.relative(page, "learn/index.html")}"{" aria-current=\"page\"" if page == "learn/index.html" else ""}>Learn Funke</a>']
        rows.append(layout.tree(page, [(title, [(g.title, g.page) for g in guides], True) for title, guides in parts]))
        rows.append('<p class="side-label">Manual</p>')
        rows.append(layout.tree(page, [(title, [(g.title, g.page) for g in guides], any(g.page == page for g in guides)) for title, guides in manual]))
        return "".join(rows)

    for group, guides in parts + manual:
        for guide in guides:
            body, _ = render(site, guide)
            in_manual = guide.page.startswith("manual/")
            head = (f'<p class="crumbs"><a href="{layout.relative(guide.page, "learn/index.html")}">{"Manual" if in_manual else "Learn"}</a>'
                f"<span>{html.escape(group)}</span></p><h1>{html.escape(guide.title)}</h1>")
            foot = ""
            if in_manual:
                source = guide.source.relative_to(ROOT).as_posix()
                foot = f'<p class="edit"><a href="{layout.GITHUB}/blob/master/{source}">This page on GitHub</a></p>'
            else:
                place, links = chain.index(guide), []
                if place:
                    links.append(f'<a rel="prev" href="{layout.relative(guide.page, chain[place - 1].page)}"><span>Previous</span>{html.escape(chain[place - 1].title)}</a>')
                if place + 1 < len(chain):
                    links.append(f'<a rel="next" href="{layout.relative(guide.page, chain[place + 1].page)}"><span>Next</span>{html.escape(chain[place + 1].title)}</a>')
                foot = f'<nav class="chain" aria-label="Chapters">{"".join(links)}</nav>'
            headings = guide.headings if len(guide.headings) <= 40 else [h for h in guide.headings if h[0] == 2]
            site.write(guide.page, guide.title, head + body + foot, section="learn", side=side(guide.page), side_title="Contents",
                toc=layout.contents(headings), description=guide.summary)

    page = "learn/index.html"
    body = ["<h1>Learn Funke</h1>", site.fragment("learn-index.md", page)]
    for title, guides in parts:
        rows = "".join(f'<li><a href="{layout.relative(page, g.page)}">{html.escape(g.title)}</a><span>{html.escape(g.summary)}</span></li>' for g in guides)
        body.append(f'<h2>{html.escape(title)}</h2><ul class="guide-list">{rows}</ul>')
    body.append('<h2 id="manual"><a class="anchor" href="#manual">Manual</a></h2><p>The reference for every part of the engine, taken from the repository\'s own documentation.</p><div class="manual-list">')
    for title, guides in manual:
        rows = "".join(f'<li><a href="{layout.relative(page, g.page)}">{html.escape(g.title)}</a></li>' for g in guides)
        body.append(f"<div><h3>{html.escape(title)}</h3><ul>{rows}</ul></div>")
    body.append("</div>")
    site.write(page, "Learn Funke", "\n".join(body), section="learn", side=side(page), side_title="Contents",
        description="Guides for making games with Funke: installation, a first game, scripting in C#, physics, input, UI and shipping.")
