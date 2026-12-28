"""Markdown for the site: the subset used in content/ and Github-Docs (tables, nested lists, alerts, raw HTML)."""

import html
import re

from . import highlight

ALERTS = {"NOTE": "Note", "TIP": "Tip", "IMPORTANT": "Important", "WARNING": "Warning", "CAUTION": "Caution"}
INLINE_HTML = re.compile(r"</?(?:a|br|kbd|sub|sup|b|i|em|strong|img|code|span)(?:\s[^<>]*)?/?>")
LIST_ITEM = re.compile(r"^(\s*)([-*+]|\d+[.)])\s+(.*)$")


def slugify(text):
    """GitHub's heading anchors, so existing links into Github-Docs keep working."""
    text = re.sub(r"<[^>]+>", "", text)
    text = re.sub(r"[`*]", "", html.unescape(text)).strip().lower()
    return re.sub(r"[^\w\- ]", "", text).replace(" ", "-")


class Renderer:
    def __init__(self, link=None, image=None, code_link=None, type_link=None):
        self.link = link or (lambda target: target)
        self.image = image or (lambda target: target)
        self.code_link = code_link or (lambda text: None)     # `Name` in running text -> page
        self.type_link = type_link                            # type names inside C# blocks
        self.headings = []                                    # (level, text, anchor)
        self.slugs = {}

    # ---- inline ----

    def inline(self, text):
        stash = []

        def keep(value):
            stash.append(value)
            return f"\x00{len(stash) - 1}\x00"

        def code(match):
            content = match.group(2).strip() if match.group(2).strip() else match.group(2)
            target = self.code_link(content)
            body = f"<code>{html.escape(content)}</code>"
            return keep(f'<a class="code-link" href="{target}">{body}</a>' if target else body)

        text = re.sub(r"(`+)(.+?)\1(?!`)", code, text)
        text = re.sub(r"\\([\\`*_{}\[\]()#+.!|<>-])", lambda m: keep(html.escape(m.group(1))), text)
        text = INLINE_HTML.sub(lambda m: keep(m.group(0)), text)
        text = re.sub(r"<(https?://[^>\s]+)>", lambda m: keep(f'<a href="{html.escape(m.group(1))}">{html.escape(m.group(1))}</a>'), text)
        text = html.escape(text, quote=False)

        def wiki(match):
            name = html.unescape(match.group(1))
            target = self.code_link(name)
            shown = f"<code>{html.escape(name, quote=False)}</code>"
            return keep(f'<a class="code-link" href="{target}">{shown}</a>' if target else shown)

        text = re.sub(r"\[\[([^\[\]]+)\]\]", wiki, text)
        text = re.sub(r"!\[([^\]]*)\]\(([^)\s]+)(?:\s+&quot;[^)]*)?\)",
            lambda m: keep(f'<img src="{html.escape(self.image(html.unescape(m.group(2))))}" alt="{html.escape(m.group(1))}" loading="lazy">'), text)

        def anchor(match):
            label, target = match.group(1), html.unescape(match.group(2))
            # A linked `Type` must not become a link inside a link.
            label = re.sub(r"\x00(\d+)\x00", lambda m: re.sub(r"^<a [^>]*>(.*)</a>$", r"\1", stash[int(m.group(1))]), label)
            return keep(f'<a href="{html.escape(self.link(target))}">{self.emphasis(label)}</a>')

        text = re.sub(r"\[((?:[^\[\]]|\[[^\]]*\])+)\]\(([^()\s]*(?:\([^()]*\)[^()\s]*)*)(?:\s+\"[^\"]*\")?\)", anchor, text)
        text = self.emphasis(text)
        for _ in range(3):
            text = re.sub(r"\x00(\d+)\x00", lambda m: stash[int(m.group(1))], text)
        return text

    @staticmethod
    def emphasis(text):
        text = re.sub(r"\*\*(?=\S)(.+?)(?<=\S)\*\*", r"<strong>\1</strong>", text)
        text = re.sub(r"(?<![\w*])\*(?=[^\s*])(.+?)(?<=[^\s*])\*(?![\w*])", r"<em>\1</em>", text)
        text = re.sub(r"(?<![\w_])_(?=[^\s_])(.+?)(?<=[^\s_])_(?![\w_])", r"<em>\1</em>", text)
        return re.sub(r"~~(.+?)~~", r"<del>\1</del>", text)

    # ---- blocks ----

    def heading(self, level, text):
        rendered = self.inline(text)
        slug = slugify(rendered)
        count = self.slugs.get(slug, 0)
        self.slugs[slug] = count + 1
        if count:
            slug = f"{slug}-{count}"
        plain = html.unescape(re.sub(r"<[^>]+>", "", rendered))
        self.headings.append((level, plain, slug))
        # Headings hold no links of their own: the whole line is the anchor.
        rendered = re.sub(r"</?a\b[^>]*>", "", rendered)
        return f'<h{level} id="{slug}"><a class="anchor" href="#{slug}">{rendered}</a></h{level}>'

    def render(self, text):
        return self.blocks(text.replace("\r\n", "\n").replace("\t", "    ").split("\n"))

    def blocks(self, lines):
        out, index = [], 0
        while index < len(lines):
            line = lines[index]
            stripped = line.strip()
            if not stripped:
                index += 1
                continue
            fence = re.match(r"^\s*(`{3,}|~{3,})\s*([\w+#-]*)\s*(.*)$", line)
            if fence:
                indent, code = len(line) - len(line.lstrip()), []
                index += 1
                while index < len(lines) and not re.match(rf"^\s*{re.escape(fence.group(1))}\s*$", lines[index]):
                    code.append(lines[index][indent:] if lines[index][:indent].strip() == "" else lines[index])
                    index += 1
                index += 1
                title = re.sub(r"^fragment\s*", "", fence.group(3))
                out.append(highlight.block("\n".join(code), fence.group(2), self.type_link, title))
                continue
            if stripped.startswith("<!--"):
                while index < len(lines) and "-->" not in lines[index]:
                    index += 1
                index += 1
                continue
            heading = re.match(r"^(#{1,6})\s+(.*?)(?:\s+#+)?\s*$", stripped)
            if heading:
                out.append(self.heading(len(heading.group(1)), heading.group(2)))
                index += 1
                continue
            if re.match(r"^(\*\s*){3,}$|^(-\s*){3,}$|^(_\s*){3,}$", stripped):
                out.append("<hr>")
                index += 1
                continue
            if stripped.startswith(">"):
                quote = []
                while index < len(lines) and lines[index].strip().startswith(">"):
                    quote.append(re.sub(r"^\s*> ?", "", lines[index]))
                    index += 1
                alert = re.match(r"^\[!(\w+)\]\s*(.*)$", quote[0].strip())
                if alert and alert.group(1) in ALERTS:
                    kind = alert.group(1)
                    body = self.blocks([alert.group(2)] + quote[1:])
                    out.append(f'<aside class="alert {kind.lower()}"><p class="alert-title">{ALERTS[kind]}</p>{body}</aside>')
                else:
                    out.append(f"<blockquote>{self.blocks(quote)}</blockquote>")
                continue
            if "|" in line and index + 1 < len(lines) and re.match(r"^\s*\|?\s*:?-{2,}:?\s*(\|\s*:?-+:?\s*)*\|?\s*$", lines[index + 1]):
                index = self.table(lines, index, out)
                continue
            if LIST_ITEM.match(line):
                index = self.list(lines, index, out)
                continue
            if re.match(r"^</?(details|summary|div|table|p|picture|center)\b", stripped):
                block = []
                while index < len(lines) and lines[index].strip():
                    block.append(lines[index])
                    index += 1
                out.append("\n".join(block))
                continue
            paragraph = []
            while index < len(lines) and lines[index].strip():
                following = lines[index]
                if paragraph and (re.match(r"^\s*(#{1,6}\s|```|~~~|>)", following) or (LIST_ITEM.match(following) and not re.match(r"^\s*\d+[.)]", following))
                        or re.match(r"^\s*1[.)]\s", following)):
                    break
                paragraph.append(following.strip() + ("<br>" if following.endswith("  ") else ""))
                index += 1
            out.append(f"<p>{self.inline(' '.join(paragraph))}</p>")
        return "\n".join(out)

    def table(self, lines, index, out):
        def cells(row):
            row = row.strip()
            row = row[1:] if row.startswith("|") else row
            row = row[:-1] if row.endswith("|") and not row.endswith("\\|") else row
            parts, current, code = [], "", False
            position = 0
            while position < len(row):
                char = row[position]
                if char == "\\" and row[position + 1:position + 2] == "|":
                    current += "|" if code else "\\|"
                    position += 2
                    continue
                if char == "`":
                    code = not code
                if char == "|" and not code:
                    parts.append(current)
                    current = ""
                else:
                    current += char
                position += 1
            return [part.strip() for part in parts + [current]]

        head = cells(lines[index])
        index += 2
        rows = []
        while index < len(lines) and "|" in lines[index] and lines[index].strip():
            rows.append((cells(lines[index]) + [""] * len(head))[:len(head)])
            index += 1
        out.append('<div class="table"><table><thead><tr>' + "".join(f"<th>{self.inline(cell)}</th>" for cell in head)
            + "</tr></thead><tbody>" + "".join("<tr>" + "".join(f"<td>{self.inline(cell)}</td>" for cell in row) + "</tr>" for row in rows)
            + "</tbody></table></div>")
        return index

    def list(self, lines, index, out):
        first = LIST_ITEM.match(lines[index])
        base = len(first.group(1))
        ordered = first.group(2)[0].isdigit()
        items, loose = [], False
        while index < len(lines):
            match = LIST_ITEM.match(lines[index])
            if not match or len(match.group(1)) != base or match.group(2)[0].isdigit() != ordered:
                break
            content = base + len(match.group(2)) + 1
            item = [match.group(3)]
            index += 1
            while index < len(lines):
                line = lines[index]
                if not line.strip():
                    following = next((l for l in lines[index + 1:] if l.strip()), "")
                    indent = len(following) - len(following.lstrip())
                    if following and indent > base:
                        item.append("")
                        index += 1
                        continue
                    break
                indent = len(line) - len(line.lstrip())
                if indent <= base and (LIST_ITEM.match(line) or re.match(r"^\s*(#|```|>|\|)", line)):
                    break
                item.append(line[min(indent, content):])
                index += 1
            items.append(item)
            skip = index
            while skip < len(lines) and not lines[skip].strip():
                skip += 1
            again = LIST_ITEM.match(lines[skip]) if skip < len(lines) else None
            if again and len(again.group(1)) == base and again.group(2)[0].isdigit() == ordered:
                loose = loose or skip > index
                index = skip
            else:
                break
        rendered = []
        for item in items:
            body = self.blocks(item)
            if body.count("<p>") == 1 or not loose:
                body = re.sub(r"^<p>(.*?)</p>", r"\1", body, count=1, flags=re.S)
            task = re.match(r"^\[([ xX])\]\s+", body)
            if task:
                body = f'<input type="checkbox" disabled{" checked" if task.group(1) != " " else ""}> ' + body[task.end():]
            rendered.append(f"<li>{body}</li>")
        tag = "ol" if ordered else "ul"
        start = int(re.match(r"\d+", first.group(2)).group()) if ordered else 1
        out.append(f"<{tag}{f' start=\"{start}\"' if start != 1 else ''}>" + "\n".join(rendered) + f"</{tag}>")
        return index


def front_matter(text):
    """'key: value' lines between --- markers at the top of a page."""
    match = re.match(r"^---\n(.*?)\n---\n", text, re.S)
    if not match:
        return {}, text
    values = {}
    for line in match.group(1).splitlines():
        key, _, value = line.partition(":")
        values[key.strip()] = value.strip()
    return values, text[match.end():]
