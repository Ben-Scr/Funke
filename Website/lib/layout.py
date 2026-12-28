"""The frame around every page: header, side tree, table of contents, footer."""

import html
import posixpath

GITHUB = "https://github.com/Ben-Scr/Funke"
NAV = [("learn", "Learn", "learn/index.html"), ("api", "C# API", "api/index.html"), ("examples", "Examples", "examples/index.html"),
    ("packages", "Packages", "packages/index.html"), ("news", "News", "news/index.html"), ("community", "Community", "community/index.html")]

ICONS = {
    "search": '<circle cx="7" cy="7" r="4.5"/><path d="m10.4 10.4 3.6 3.6"/>',
    "theme": '<circle cx="8" cy="8" r="6"/><path d="M8 2a6 6 0 0 0 0 12z" fill="currentColor"/>',
    "menu": '<path d="M2 4.5h12M2 8h12M2 11.5h12"/>',
    "external": '<path d="M6.5 3.5h-3v9h9v-3M9 2.5h4.5V7M13.2 2.8 7.5 8.5"/>',
    "cube": '<path d="m8 1.8 5.5 3v6.4L8 14.2l-5.5-3V4.8zM2.5 4.8 8 7.9l5.5-3.1M8 7.9v6.3"/>',
    "sliders": '<path d="M2 4h6.5M12 4h2M2 8h2M7.500 8H14M2 12h7.500M13 12h1"/><circle cx="10.200" cy="4" r="1.600"/><circle cx="5.700" cy="8" r="1.600"/><circle cx="11.200" cy="12" r="1.600"/>',
    "entities": '<rect x="1.800" y="2" width="4.500" height="4" rx=".8"/><rect x="9.700" y="10" width="4.500" height="4" rx=".8"/><path d="M4 6v6h5.700"/>',
    "game": '<path d="M4.500 4.500h7a3 3 0 0 1 3 2.700l.4 3.300a1.700 1.700 0 0 1-3 1.200L10.500 10h-5l-1.400 1.700a1.700 1.700 0 0 1-3-1.200l.4-3.300a3 3 0 0 1 3-2.700zM5 6.500v2M4 7.500h2M10.800 7.500h.1"/>',
}


def icon(name, size=16):
    return (f'<svg class="icon" width="{size}" height="{size}" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.3" '
        f'stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">{ICONS[name]}</svg>')


def root_of(path):
    return "../" * path.count("/")


def relative(path, target):
    """Address of `target` (from the site's root) as seen from the page `path`. Works from any folder and from disk."""
    if target.startswith(("http:", "https:", "mailto:", "#")):
        return target
    address, mark, anchor = target.partition("#")
    if address == path or not address:
        return "#" + anchor if mark else posixpath.basename(path)
    return posixpath.relpath(address, posixpath.dirname(path) or ".") + mark + anchor


def tree(path, groups):
    """The side panel. groups: [(title, [(text, target)], open)]; an item list may be empty, then the title is the link."""
    out = []
    for title, items, opened in groups:
        rows = "".join(
            f'<li><a href="{html.escape(relative(path, target))}"{" aria-current=\"page\"" if target == path else ""}>{html.escape(text)}</a></li>'
            for text, target in items)
        out.append(f'<details{" open" if opened else ""}><summary>{html.escape(title)}</summary><ul>{rows}</ul></details>')
    return "\n".join(out)


def contents(headings):
    """'On this page'. headings: [(level, text, anchor)] with levels 2 and 3."""
    if len(headings) < 2:
        return ""
    rows = "".join(f'<li class="level{level}"><a href="#{anchor}">{html.escape(text)}</a></li>' for level, text, anchor in headings)
    return f'<nav class="toc" aria-label="On this page"><p>On this page</p><ul>{rows}</ul></nav>'


def page(path, title, body, *, section="", description="", side="", side_title="", toc="", layout="docs", scripts=(), version=""):
    root = root_of(path)
    nav = "".join(
        f'<a href="{relative(path, target)}"{" aria-current=\"true\"" if key == section else ""}>{text}</a>' for key, text, target in NAV)
    full_title = title if layout == "home" else f"{title} - Funke"
    menu = f'<button class="side-toggle" type="button" aria-expanded="false" aria-controls="side">{icon("menu")}<span>{html.escape(side_title)}</span></button>' if side else ""
    side_html = f'<aside id="side" class="side" aria-label="{html.escape(side_title)}">{side}</aside>' if side else ""
    main = f'<main id="main" class="{layout}">{body}</main>'
    frame = f'<div class="frame{" with-toc" if toc else ""}">{side_html}{main}{toc}</div>' if side else main
    extra = "".join(f'<script src="{root}{script}" defer></script>' for script in scripts)
    return f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>{html.escape(full_title)}</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="description" content="{html.escape(description)}">
<meta property="og:title" content="{html.escape(title)}">
<meta property="og:description" content="{html.escape(description)}">
<meta name="color-scheme" content="dark light">
<link rel="icon" href="{root}static/icon.png">
<link rel="preload" href="{root}static/fonts/ibm-plex-sans-condensed.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="{root}static/style.css">
<script>try{{var t=localStorage.getItem("funke-theme");if(t)document.documentElement.dataset.theme=t}}catch(e){{}}</script>
<script src="{root}static/app.js" defer></script>{extra}
</head>
<body data-root="{root}">
<a class="skip" href="#main">Skip to content</a>
<header class="top">
<a class="brand" href="{relative(path, "index.html")}"><span class="fox" aria-hidden="true"></span>Funke</a>
<nav class="nav" aria-label="Main">{nav}<a class="nav-github" href="{GITHUB}">GitHub</a></nav>
<button class="find" type="button" aria-haspopup="dialog" aria-label="Search">{icon("search")}<span>Search</span><kbd>Ctrl K</kbd></button>
<button class="theme" type="button" aria-label="Switch between dark and light">{icon("theme")}</button>
<a class="github" href="{GITHUB}">GitHub</a>
<button class="nav-toggle" type="button" aria-expanded="false" aria-label="Menu">{icon("menu")}</button>
</header>
{menu}
{frame}
<footer class="bottom">
<div>
<p>Funke is open source under the <a href="{GITHUB}/blob/master/LICENSE.txt">MIT License</a>. <em lang="de">Funke</em> is German for "spark".</p>
<p>Documentation for {html.escape(version)}. <a href="{GITHUB}/issues">Report a mistake</a></p>
</div>
</footer>
</body>
</html>
"""
