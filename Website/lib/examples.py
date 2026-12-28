"""The Examples section: whole games first, then short scripts to copy."""

import html

from . import guides, layout


def write_all(site, recipes):
    groups = []
    for recipe in recipes:
        group = recipe.meta.get("group", "Scripts")
        if not groups or groups[-1][0] != group:
            groups.append((group, []))
        groups[-1][1].append(recipe)

    def side(page):
        home = f'<a class="side-home" href="{layout.relative(page, "examples/index.html")}"{" aria-current=\"page\"" if page == "examples/index.html" else ""}>All examples</a>'
        return home + layout.tree(page, [(title, [(g.title, g.page) for g in found], True) for title, found in groups])

    for group, found in groups:
        for recipe in found:
            body, _ = guides.render(site, recipe)
            head = (f'<p class="crumbs"><a href="{layout.relative(recipe.page, "examples/index.html")}">Examples</a><span>{html.escape(group)}</span></p>'
                f'<h1>{html.escape(recipe.title)}</h1><p class="lead">{html.escape(recipe.summary)}</p>')
            site.write(recipe.page, recipe.title, head + body, section="examples", side=side(recipe.page), side_title="Examples",
                toc=layout.contents(recipe.headings), description=recipe.summary)

    page = "examples/index.html"
    body = ["<h1>Examples</h1>", site.fragment("examples-index.md", page)]
    for title, found in groups:
        rows = "".join(f'<li><a href="{layout.relative(page, g.page)}">{html.escape(g.title)}</a><span>{html.escape(g.summary)}</span></li>' for g in found)
        body.append(f'<h3>{html.escape(title)}</h3><ul class="guide-list">{rows}</ul>')
    site.write(page, "Examples", "\n".join(body), section="examples", side=side(page), side_title="Examples",
        description="Example games to take apart and short C# scripts to copy: movement, cameras, shooting, saving, UI, jobs and more.")
