"""Small build-time syntax highlighter. C# code and signatures link every known Funke type to its page."""

import html
import re

CSHARP_KEYWORDS = set("""abstract as async await base bool break byte case catch char checked class const continue decimal default
delegate do double else enum event explicit extern false finally fixed float for foreach get global goto if implicit in init int
interface internal is lock long nameof namespace new nint not notnull null object operator or out override params partial private
protected public readonly record ref required return sbyte scoped sealed set short sizeof stackalloc static string struct switch
this throw true try typeof uint ulong unchecked unmanaged unsafe ushort using value var virtual void volatile when where while
with yield and""".split())
CPP_KEYWORDS = CSHARP_KEYWORDS - {"in", "value", "and", "or", "not", "get", "set", "init", "string", "object", "out"} | set(
    "auto template typename constexpr inline noexcept nullptr include pragma define ifdef ifndef endif union friend mutable std final".split())
WGSL_KEYWORDS = set("""fn let var const struct return if else for while loop switch case default break continue discard true false
override enable alias f32 i32 u32 bool vec2 vec3 vec4 vec2f vec3f vec4f mat4x4f mat3x3f mat4x4 mat3x3 array atomic ptr sampler
texture_2d uniform storage read write read_write workgroup private function""".split())
SHELL_KEYWORDS = set("if else for foreach in do done then fi function return param".split())
LUA_KEYWORDS = set("local function end if then else elseif for in do return true false nil and or not while repeat until".split())

COMMENT = {"csharp": r"//[^\n]*|/\*.*?\*/", "cpp": r"//[^\n]*|/\*.*?\*/", "bolt": r"//[^\n]*|/\*.*?\*/", "wgsl": r"//[^\n]*",
    "shell": r"(?<![^\s])#[^\n]*", "lua": r"--[^\n]*", "json": r"//[^\n]*", "ini": r"[#;][^\n]*"}
KEYWORDS = {"csharp": CSHARP_KEYWORDS, "cpp": CPP_KEYWORDS, "bolt": CSHARP_KEYWORDS | {"import"}, "wgsl": WGSL_KEYWORDS,
    "shell": SHELL_KEYWORDS, "lua": LUA_KEYWORDS, "json": {"true", "false", "null"}, "ini": set()}
ALIASES = {"cs": "csharp", "c++": "cpp", "powershell": "shell", "bash": "shell", "sh": "shell", "bat": "shell", "jsonc": "json",
    "toml": "ini"}
LABELS = {"csharp": "C#", "cpp": "C++", "bolt": "Bolt", "wgsl": "WGSL", "shell": "Terminal", "lua": "Lua", "json": "JSON", "ini": "INI"}


# What may follow a name for it to be a type: a declared name, type arguments, [] or a scope.
TYPE_AHEAD = re.compile(r"(?:<[A-Z(]|\[\]|::|[?*&]?>|[?*&]?\s+(?!(?:is|as|in|and|or|when|where)\b)[A-Za-z_]\w*)")
TYPE_BEHIND = {"new", "class", "struct", "enum", "interface", "is", "as", "using", "namespace"}


def span(kind, text):
    return f'<span class="{kind}">{html.escape(text)}</span>'


def normalize(language):
    language = (language or "").lower()
    return ALIASES.get(language, language)


def highlight(code, language, link=None):
    """HTML for code. `link(name)` returns the page address of a type name, or None."""
    language = normalize(language)
    if language not in KEYWORDS:
        return html.escape(code)
    keywords = KEYWORDS[language]
    strings = r'\$?@?"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
    if language == "shell":
        strings = r'"[^"\n]*"|\'[^\'\n]*\''
    pattern = re.compile("|".join([
        f"(?P<comment>{COMMENT[language]})",
        f"(?P<string>{strings})",
        r"(?P<directive>(?m:^)[ \t]*#\w+[^\n]*)" if language in ("csharp", "cpp") else r"(?P<directive>(?!))",
        r"(?P<attribute>(?<=\[)[A-Z]\w*(?=[\](,]))" if language in ("csharp", "bolt") else r"(?P<attribute>@\w+)" if language == "wgsl" else r"(?P<attribute>(?!))",
        r"(?P<option>(?<=\s)--?[A-Za-z][\w-]*)" if language == "shell" else r"(?P<option>(?!))",
        r"(?P<number>\b(?:0x[0-9a-fA-F_]+|\d[\d_]*(?:\.\d+)?(?:[eE][+-]?\d+)?)[fFdDmMuUlL]*\b)",
        r"(?P<word>[A-Za-z_]\w*)",
    ]), re.S)

    declared = set(re.findall(r"\b(?:class|struct|enum|interface)\s+([A-Z]\w*)", code))
    out, position, previous, word = [], 0, "", ""
    for match in pattern.finditer(code):
        between = code[position:match.start()]
        out.append(html.escape(between))
        if between.strip():
            previous = between.strip()[-1]
        elif position == 0:
            previous = ""
        text, kind = match.group(0), match.lastgroup
        if kind != "word":
            shown = "comment" if kind == "comment" else kind
            target = link(text + "Attribute") or link(text) if kind == "attribute" and link and language == "csharp" else None
            out.append(f'<a class="attribute" href="{target}">{text}</a>' if target else span(shown, text))
        elif text in keywords and previous != ".":
            out.append(span("keyword", text))
        elif language == "json":
            out.append(text)
        else:
            following = code[match.end():match.end() + 1]
            target = link(text) if link and language == "csharp" and previous != "." and text[0].isupper() else None
            if target:
                out.append(f'<a class="type" href="{target}">{text}</a>')
            elif following == "(":
                out.append(span("call", text))
            elif (language in ("csharp", "cpp", "bolt") and text[0].isupper() and previous != "." and
                    (text in declared or word in TYPE_BEHIND or previous in ":<" and previous or TYPE_AHEAD.match(code, match.end()))):
                out.append(span("type", text))
            else:
                out.append(html.escape(text))
        previous, word = text[-1], text
        position = match.end()
    out.append(html.escape(code[position:]))
    return "".join(out)


def block(code, language, link=None, title=""):
    """A code block with its caption row and Copy button."""
    language = normalize(language)
    title = re.sub(r"^fragment\b\s*", "", title)
    label = title or LABELS.get(language, "")
    head = f'<figcaption><span>{html.escape(label)}</span><button class="copy" type="button">Copy</button></figcaption>'
    return f'<figure class="code">{head}<pre tabindex="0"><code>{highlight(code, language, link)}</code></pre></figure>'
