using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Funke.UI.Widgets;

/// <summary>Languages <see cref="CodeEditor"/> colors.</summary>
public enum CodeLanguage { Plain, CSharp, Json }

/// <summary>Kinds of tokens <see cref="CodeEditor"/> tells apart. JSON uses Property for keys, String, Number and
/// Keyword for true, false and null.</summary>
public enum CodeToken { Plain, Keyword, Control, Type, Method, String, Number, Comment, Property, Preprocessor }

/// <summary>How a kind of token looks: a color (0xRRGGBBAA) and whether it is bold or italic.</summary>
public readonly record struct CodeStyle(uint Color, bool Bold = false, bool Italic = false);

/// <summary>The look of each kind of token in a <see cref="CodeEditor"/>. Changing an entry restyles every editor using
/// the theme at its next build.</summary>
public sealed class CodeTheme
{
    private readonly CodeStyle[] styles = new CodeStyle[Enum.GetValues<CodeToken>().Length];
    internal int Revision { get; private set; }

    public CodeStyle this[CodeToken token]
    {
        get => styles[(int)token];
        set { styles[(int)token] = value; ++Revision; }
    }

    /// <summary>Colors after Visual Studio Code's dark theme; keywords bold, comments italic.</summary>
    public static CodeTheme Dark() => new CodeTheme().Set(0xd4dbe6ffu, 0x569cd6ffu, 0xc586c0ffu, 0x4ec9b0ffu, 0xdcdcaaffu, 0xce9178ffu, 0xb5cea8ffu,
        0x6a9955ffu, 0x9cdcfeffu, 0x9b9b9bffu);
    /// <summary>Colors after Visual Studio Code's light theme; keywords bold, comments italic.</summary>
    public static CodeTheme Light() => new CodeTheme().Set(0x1f2328ffu, 0x0000ffffu, 0xaf00dbffu, 0x267f99ffu, 0x795e26ffu, 0xa31515ffu, 0x098658ffu,
        0x008000ffu, 0x0451a5ffu, 0x808080ffu);

    public CodeTheme Clone()
    {
        var copy = new CodeTheme();
        styles.CopyTo(copy.styles, 0);
        return copy;
    }

    private CodeTheme Set(uint plain, uint keyword, uint control, uint type, uint method, uint text, uint number, uint comment, uint property,
        uint preprocessor)
    {
        this[CodeToken.Plain] = new(plain);
        this[CodeToken.Keyword] = new(keyword, Bold: true);
        this[CodeToken.Control] = new(control, Bold: true);
        this[CodeToken.Type] = new(type);
        this[CodeToken.Method] = new(method);
        this[CodeToken.String] = new(text);
        this[CodeToken.Number] = new(number);
        this[CodeToken.Comment] = new(comment, Italic: true);
        this[CodeToken.Property] = new(property);
        this[CodeToken.Preprocessor] = new(preprocessor, Italic: true);
        return this;
    }
}

/// <summary>
/// A code editor: multiline editing with line numbers, syntax colors for C# and JSON, the current line lit, Tab and
/// Shift+Tab to indent and outdent (also several lines at once), Enter keeping the indentation (one step more after
/// "{", "[" or "("), and "}" stepping back out. Typing, selection, copy and paste, undo and redo are the canvas's own
/// multiline text field; the colored text is drawn under it, line by line, and only the lines in view are built, so
/// files of thousands of lines stay quick. Tokens are styled by <see cref="Theme"/>: a color, bold and italic. Bold
/// letters keep their plain width (a second copy of them is drawn a little to the right), so the caret, selection and
/// clicks of the field stay on the letters. Long lines scroll sideways (the bar under the code). A status line shows the
/// caret's line and column. The edits the editor makes itself (indenting a block, the indentation after Enter, splitting
/// brackets) undo as one step together with the key that caused them.
/// Build it inside a WidgetView's Build, pass every event to HandleEvent, call Update every frame and rebuild when
/// Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 2^24 - 1</c>.
/// </summary>
public sealed class CodeEditor
{
    private const ulong k_Range = 1UL << 24, k_Lines = 0x100000, k_Numbers = 0x800000, k_Heavy = 0xf00000, k_HeavyMask = 0xfffff;
    private const int k_MaxLines = 0x6fffff, k_Overscan = 30;
    // Synthetic bold's offset as a share of the font size (the engine's text layout uses the same).
    private const float k_BoldShift = .035f;
    private readonly ulong first;
    private string text = "";
    private readonly List<string> lines = [""];
    private readonly List<int> lineBytes = [0];
    private readonly List<int> states = [0];
    private readonly List<string?> markup = [null];
    // The bold copy of each line: its bold tokens in their colors, the rest clear; empty when the line has none.
    private readonly List<string> heavy = [""];
    private readonly StringBuilder lineText = new(), heavyText = new();
    private CodeTheme theme = CodeTheme.Dark();
    private CodeTheme? styledTheme;
    private int styledRevision = -1;
    private int builtFrom, builtTo = -1, caretLine, caretColumn = 1, maxChars;
    private float viewTop, viewHeight = 400, clipWidth = 600, hOffset, measuredWidth, codeWidth, scrollWidth;
    private bool wasFocused, focusBack, dragThumb;
    private int savedAnchor, savedCaret;
    private float thumbGrab;

    public CodeEditor(ulong firstId, string text = "", CodeLanguage language = CodeLanguage.CSharp)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - k_Range) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        Language = language;
        SetAll(text ?? "");
        UiStrings.Track(this, static c => ((CodeEditor)c).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the editor's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The code can be read, selected and copied but not changed. Code can still set Text.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The user changed the text.</summary>
    public event Action<string>? TextChanged;
    /// <summary>The caret moved to another line or column (both from one).</summary>
    public event Action<int, int>? CaretMoved;

    public string Text
    {
        get => text;
        set
        {
            SetAll(value ?? "");
            // The old text's widest line and caret say nothing about this one.
            measuredWidth = hOffset = 0;
            caretLine = Math.Min(caretLine, lines.Count - 1);
            caretColumn = Math.Min(caretColumn, lines[caretLine].Length + 1);
            Changed?.Invoke();
        }
    }
    public CodeLanguage Language
    {
        get => language;
        set { if (language == value) return; language = value; Retokenize(0, true); Changed?.Invoke(); }
    }
    private CodeLanguage language;
    public int LineCount => lines.Count;
    /// <summary>The caret's line and column, from one.</summary>
    public (int Line, int Column) Caret => (caretLine + 1, caretColumn);
    /// <summary>Spaces one Tab indents by.</summary>
    public int IndentSize { get; set; } = 4;
    public bool ShowLineNumbers { get; set; } = true;
    public bool ShowStatus { get; set; } = true;
    public bool HighlightCurrentLine { get; set; } = true;
    public string Name { get => name ?? UiStrings.Get("codeEditor.name"); set => name = value; }
    private string? name;

    /// <summary>Height of the editor; zero fills the parent.</summary>
    public float Height { get; set; } = 420;
    public float FontSize { get; set; } = 17;
    /// <summary>A font asset for the code, ideally monospaced; zero is the engine's default font.</summary>
    public ulong Font { get; set; }
    /// <summary>An upper bound of a character's width as a share of the font size, for sizing long lines before they are
    /// measured; 0.62 suits monospaced fonts.</summary>
    public float CharWidth { get; set; } = .75f;
    public float Radius { get; set; } = 12;
    public uint Background { get; set; } = 0x131a26ff;
    public uint GutterColor { get; set; } = 0x161e2bff;
    public uint LineNumberColor { get; set; } = 0x5a6b88ff;
    public uint CurrentLineNumberColor { get; set; } = 0xc9d3e2ff;
    public uint CurrentLineColor { get; set; } = 0xffffff0a;
    public uint CaretColor { get; set; } = 0xffce65ff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    /// <summary>Color, bold and italic of each kind of token; <see cref="Apply"/> sets the dark or light one. Plain is the
    /// text between tokens.</summary>
    public CodeTheme Theme
    {
        get => theme;
        set { theme = value ?? throw new ArgumentNullException(nameof(value)); Changed?.Invoke(); }
    }
    public uint PlainColor { get => ColorOf(CodeToken.Plain); set => SetColor(CodeToken.Plain, value); }
    public uint KeywordColor { get => ColorOf(CodeToken.Keyword); set => SetColor(CodeToken.Keyword, value); }
    public uint ControlColor { get => ColorOf(CodeToken.Control); set => SetColor(CodeToken.Control, value); }
    public uint TypeColor { get => ColorOf(CodeToken.Type); set => SetColor(CodeToken.Type, value); }
    public uint MethodColor { get => ColorOf(CodeToken.Method); set => SetColor(CodeToken.Method, value); }
    public uint StringColor { get => ColorOf(CodeToken.String); set => SetColor(CodeToken.String, value); }
    public uint NumberColor { get => ColorOf(CodeToken.Number); set => SetColor(CodeToken.Number, value); }
    public uint CommentColor { get => ColorOf(CodeToken.Comment); set => SetColor(CodeToken.Comment, value); }
    public uint PropertyColor { get => ColorOf(CodeToken.Property); set => SetColor(CodeToken.Property, value); }
    public uint PreprocessorColor { get => ColorOf(CodeToken.Preprocessor); set => SetColor(CodeToken.Preprocessor, value); }
    public uint StatusColor { get; set; } = 0x8e9bb0ff;
    private uint ColorOf(CodeToken token) => theme[token].Color;
    private void SetColor(CodeToken token, uint color) => theme[token] = theme[token] with { Color = color };

    private float Step => FontSize * 1.3f;
    private const float k_Pad = 12, k_Top = 4;
    private ulong Scroll => first + 1;
    private ulong Content => first + 2;
    private ulong Gutter => first + 3;
    private ulong Clip => first + 5;
    private ulong Code => first + 6;
    private ulong CurrentLine => first + 7;
    /// <summary>The text field's key, for focusing it.</summary>
    public ulong Field => first + 8;
    private ulong Bar => first + 9;
    private ulong Thumb => first + 10;
    private ulong Status => first + 12;
    private ulong CurrentNumber => first + 13;
    private ulong LineId(int line) => first + k_Lines + (ulong)line;
    private ulong NumberId(int line) => first + k_Numbers + (ulong)line;

    private ulong HeavyId(int line) => first + k_Heavy + ((ulong)line & k_HeavyMask);

    /// <summary>The markup of a line as drawn: colors and italics.</summary>
    public string MarkupOf(int line)
    {
        if (line < 0 || line >= lines.Count) return "";
        Restyle();
        if (markup[line] is { } done) return done;
        string drawn = Highlight(lines[line], states[line], out _, out string bold);
        markup[line] = drawn;
        heavy[line] = bold;
        return drawn;
    }

    /// <summary>The bold copy of a line, drawn over it slightly to the right: its bold tokens, the rest clear. Empty
    /// when the line has no bold tokens.</summary>
    public string BoldMarkupOf(int line)
    {
        if (line < 0 || line >= lines.Count) return "";
        MarkupOf(line);
        return heavy[line];
    }

    // Styles every line again once the theme changed.
    private void Restyle()
    {
        if (ReferenceEquals(styledTheme, theme) && styledRevision == theme.Revision) return;
        styledTheme = theme;
        styledRevision = theme.Revision;
        Retokenize(0, true);
    }

    private void SetAll(string value)
    {
        text = value.Length > 0 && value.Contains('\r') ? value.Replace("\r\n", "\n").Replace('\r', '\n') : value;
        lines.Clear();
        lines.AddRange(text.Split('\n'));
        if (lines.Count > k_MaxLines) lines.RemoveRange(k_MaxLines, lines.Count - k_MaxLines);
        Recount(0);
        states.Clear();
        markup.Clear();
        heavy.Clear();
        for (int i = 0; i < lines.Count; ++i) { states.Add(0); markup.Add(null); heavy.Add(""); }
        styledTheme = theme;
        styledRevision = theme.Revision;
        Retokenize(0, true);
        builtTo = -1;
    }

    // Byte offsets where lines start, from a line on, and the longest line in characters.
    private void Recount(int from)
    {
        if (lineBytes.Count > lines.Count) lineBytes.RemoveRange(lines.Count, lineBytes.Count - lines.Count);
        while (lineBytes.Count < lines.Count) lineBytes.Add(0);
        from = Math.Max(0, from);
        int at = from == 0 ? 0 : lineBytes[from - 1] + Encoding.UTF8.GetByteCount(lines[from - 1]) + 1;
        for (int i = from; i < lines.Count; ++i)
        {
            lineBytes[i] = at;
            at += Encoding.UTF8.GetByteCount(lines[i]) + 1;
        }
        maxChars = 0;
        foreach (var line in lines) maxChars = Math.Max(maxChars, line.Length);
    }

    // Colors lines again from a line on, until a line starts in the same state as before (or always all).
    // Returns the last line colored.
    private int Retokenize(int from, bool all, int changedTo = -1)
    {
        int state = from > 0 ? EndState(from - 1) : 0, last = from - 1;
        for (int i = from; i < lines.Count; ++i)
        {
            if (!all && i > changedTo && states[i] == state && markup[i] is not null) break;
            states[i] = state;
            markup[i] = Highlight(lines[i], state, out state, out string bold);
            heavy[i] = bold;
            last = i;
        }
        return last;
    }

    private int EndState(int line)
    {
        Highlight(lines[line], states[line], out int end, out _);
        return end;
    }

    // Tokenizer states carried across lines: 1 in a block comment, 2 in a verbatim string, 3 in a raw string.
    // Returns the line's markup (colors, italics) and its bold copy, which holds the same letters with all but the bold
    // ones clear: drawn over the line a little to the right it makes them bold without widening them.
    private string Highlight(string line, int state, out int endState, out string bold)
    {
        var sb = lineText.Clear();
        var hb = heavyText.Clear();
        int heavyEnd = 0;
        endState = 0;
        bold = "";
        var plain = theme[CodeToken.Plain];
        if (language == CodeLanguage.Plain) { Run(0, line.Length, CodeToken.Plain); return Finish(out bold); }
        int i = 0, n = line.Length;
        void Run(int start, int end, CodeToken token)
        {
            if (end <= start) return;
            var style = theme[token];
            bool colored = style.Color != plain.Color, space = line.AsSpan(start, end - start).IsWhiteSpace();
            if (colored) sb.Append("<color=#").Append((style.Color >> 8).ToString("x6", CultureInfo.InvariantCulture)).Append('>');
            if (style.Italic) sb.Append("<i>");
            Escape(sb, line, start, end);
            if (style.Italic) sb.Append("</i>");
            if (colored) sb.Append("</color>");
            // Spaces draw nothing in the bold copy; other letters there are clear unless bold.
            if (space) { Escape(hb, line, start, end); return; }
            if (style.Bold) hb.Append("<color=#").Append(style.Color.ToString("x8", CultureInfo.InvariantCulture)).Append('>');
            // Clear white: a color of zero would read as no color at all.
            else hb.Append("<color=#ffffff00>");
            if (style.Bold && style.Italic) hb.Append("<i>");
            Escape(hb, line, start, end);
            if (style.Bold && style.Italic) hb.Append("</i>");
            hb.Append("</color>");
            if (style.Bold) heavyEnd = hb.Length;
        }
        string Finish(out string boldCopy)
        {
            // The bold copy ends with its last bold token.
            boldCopy = heavyEnd == 0 ? "" : hb.ToString(0, heavyEnd);
            return sb.ToString();
        }
        // A line that starts inside a multi-line comment or string.
        if (state == 1)
        {
            int close = line.IndexOf("*/", StringComparison.Ordinal);
            if (close < 0) { Run(0, n, CodeToken.Comment); endState = 1; return Finish(out bold); }
            Run(0, close + 2, CodeToken.Comment);
            i = close + 2;
        }
        else if (state is 2 or 3)
        {
            int end = state == 2 ? VerbatimEnd(line, 0) : line.IndexOf("\"\"\"", StringComparison.Ordinal);
            if (end < 0) { Run(0, n, CodeToken.String); endState = state; return Finish(out bold); }
            end = state == 2 ? end : end + 3;
            Run(0, end, CodeToken.String);
            i = end;
        }
        if (language == CodeLanguage.CSharp && state == 0 && line.TrimStart().StartsWith('#')) { Run(0, n, CodeToken.Preprocessor); return Finish(out bold); }
        while (i < n)
        {
            char c = line[i];
            int start = i;
            if (char.IsWhiteSpace(c)) { while (i < n && char.IsWhiteSpace(line[i])) ++i; Run(start, i, CodeToken.Plain); continue; }
            if (c == '/' && i + 1 < n && line[i + 1] == '/') { Run(i, n, CodeToken.Comment); break; }
            if (c == '/' && i + 1 < n && line[i + 1] == '*')
            {
                int close = line.IndexOf("*/", i + 2, StringComparison.Ordinal);
                if (close < 0) { Run(i, n, CodeToken.Comment); endState = 1; break; }
                Run(i, close + 2, CodeToken.Comment);
                i = close + 2;
                continue;
            }
            // Raw strings, also interpolated ones ($""", $$""").
            int quotes = i;
            while (language == CodeLanguage.CSharp && quotes < n && line[quotes] == '$') ++quotes;
            if (language == CodeLanguage.CSharp && string.CompareOrdinal(line, quotes, "\"\"\"", 0, 3) == 0)
            {
                int close = line.IndexOf("\"\"\"", quotes + 3, StringComparison.Ordinal);
                if (close < 0) { Run(i, n, CodeToken.String); endState = 3; break; }
                Run(i, close + 3, CodeToken.String);
                i = close + 3;
                continue;
            }
            // Strings, with $ and @ prefixes in C#.
            int prefix = 0;
            while (language == CodeLanguage.CSharp && i + prefix < n && prefix < 2 && line[i + prefix] is '$' or '@') ++prefix;
            if (i + prefix < n && line[i + prefix] == '"' && (prefix == 0 || language == CodeLanguage.CSharp))
            {
                bool verbatim = line.AsSpan(i, prefix).Contains('@');
                int open = i + prefix + 1, end = verbatim ? VerbatimEnd(line, open) : QuotedEnd(line, open, '"');
                if (end < 0) { Run(i, n, CodeToken.String); endState = verbatim ? 2 : 0; break; }
                var token = CodeToken.String;
                if (language == CodeLanguage.Json)
                {
                    // A string followed by a colon is a property name.
                    int k = end;
                    while (k < n && char.IsWhiteSpace(line[k])) ++k;
                    if (k < n && line[k] == ':') token = CodeToken.Property;
                }
                Run(i, end, token);
                i = end;
                continue;
            }
            if (c == '\'' && language == CodeLanguage.CSharp)
            {
                int end = QuotedEnd(line, i + 1, '\'');
                if (end < 0) end = n;
                Run(i, end, CodeToken.String);
                i = end;
                continue;
            }
            if (char.IsDigit(c) || (c == '.' && i + 1 < n && char.IsDigit(line[i + 1])) || (c == '-' && language == CodeLanguage.Json && i + 1 < n && char.IsDigit(line[i + 1])))
            {
                ++i;
                while (i < n && (char.IsLetterOrDigit(line[i]) || line[i] is '.' or '_' || (line[i] is '+' or '-' && line[i - 1] is 'e' or 'E'))) ++i;
                Run(start, i, CodeToken.Number);
                continue;
            }
            if (char.IsLetter(c) || c == '_' || (c == '@' && i + 1 < n && char.IsLetter(line[i + 1])))
            {
                ++i;
                while (i < n && (char.IsLetterOrDigit(line[i]) || line[i] == '_')) ++i;
                string word = line[start..i];
                Run(start, i, WordToken(word, line, i));
                continue;
            }
            i += char.IsSurrogatePair(line, i) ? 2 : 1;
            Run(start, i, CodeToken.Plain);
        }
        return Finish(out bold);
    }

    private CodeToken WordToken(string word, string line, int after)
    {
        if (language == CodeLanguage.Json) return word is "true" or "false" or "null" ? CodeToken.Keyword : CodeToken.Plain;
        if (s_Control.Contains(word)) return CodeToken.Control;
        if (s_Keywords.Contains(word)) return CodeToken.Keyword;
        int k = after;
        while (k < line.Length && line[k] == ' ') ++k;
        if (k < line.Length && line[k] == '(') return CodeToken.Method;
        if (k < line.Length && line[k] == '<' && char.IsUpper(word[0])) return CodeToken.Type;
        return char.IsUpper(word[0]) ? CodeToken.Type : CodeToken.Plain;
    }

    private static readonly HashSet<string> s_Keywords =
    [
        "abstract", "as", "base", "bool", "byte", "char", "checked", "class", "const", "decimal", "default", "delegate", "double", "enum", "event",
        "explicit", "extern", "false", "fixed", "float", "get", "implicit", "in", "init", "int", "interface", "internal", "is", "let", "lock", "long",
        "nameof", "namespace", "new", "null", "object", "operator", "out", "override", "params", "partial", "private", "protected", "public",
        "readonly", "record", "ref", "required", "sbyte", "sealed", "set", "short", "sizeof", "stackalloc", "static", "string", "struct", "this",
        "true", "typeof", "uint", "ulong", "unchecked", "unsafe", "ushort", "using", "value", "var", "virtual", "void", "volatile", "where", "with",
        "async", "await", "dynamic", "global", "nint", "nuint", "file", "scoped", "and", "or", "not"
    ];
    private static readonly HashSet<string> s_Control =
    [
        "break", "case", "catch", "continue", "do", "else", "finally", "for", "foreach", "goto", "if", "return", "switch", "throw", "try", "while",
        "yield", "when"
    ];

    // Where a quoted run ends (after the closing quote), honouring backslash escapes; -1 when it runs off the line.
    private static int QuotedEnd(string line, int from, char quote)
    {
        for (int i = from; i < line.Length; ++i)
        {
            if (line[i] == '\\') { ++i; continue; }
            if (line[i] == quote) return i + 1;
        }
        return -1;
    }

    // A verbatim string ends at a quote that is not doubled.
    private static int VerbatimEnd(string line, int from)
    {
        for (int i = from; i < line.Length; ++i)
        {
            if (line[i] != '"') continue;
            if (i + 1 < line.Length && line[i + 1] == '"') { ++i; continue; }
            return i + 1;
        }
        return -1;
    }

    private static void Escape(StringBuilder sb, string line, int start, int end)
    {
        for (int i = start; i < end; ++i)
        {
            char c = line[i];
            if (c == '<') sb.Append("&lt;");
            else if (c == '>') sb.Append("&gt;");
            else if (c == '&') sb.Append("&amp;");
            else sb.Append(c);
        }
    }

    private float GutterWidth => ShowLineNumbers ? Math.Max(3, lines.Count.ToString(CultureInfo.InvariantCulture).Length) * FontSize * .62f + 26 : 0;
    private float ContentHeight => k_Top * 2 + lines.Count * Step + Step;

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        Restyle();
        // At least as tall as the view, so the gutter runs to the bottom.
        float step = Step, height = Math.Max(ContentHeight, viewHeight), gutter = GutterWidth;
        // Wide enough that no line wraps: wrapping would move the field's lines off the colored ones under them.
        // Room to spare, so typing at the end of the longest line does not rebuild at every letter. Scrolling sideways
        // reaches only as far as the lines go, by their measured width or an average letter width.
        codeWidth = Math.Max(clipWidth, k_Pad * 2 + 2 + Math.Max(measuredWidth, maxChars * FontSize * CharWidth) + 40 + 16 * FontSize);
        scrollWidth = k_Pad * 2 + Math.Max(measuredWidth, maxChars * FontSize * .55f) + 40;
        hOffset = Math.Clamp(hOffset, 0, Math.Max(0, scrollWidth - clipWidth));
        tree.Add(new(first, Kind.Column, parent)
        {
            Height = Height, Radius = Radius, Background = Background, BorderWidth = 1, BorderColor = BorderColor, Options = Options.ClipChildren
        }, "", Name).Part("codeEditor");
        tree.Add(new(Scroll, Kind.Scroll, first) { Options = Options.ExcludeSemantics });
        tree.Add(new(Content, Kind.Row, Scroll) { Height = height });
        int lo = Math.Max(0, (int)((viewTop - k_Top) / step) - k_Overscan), hi = Math.Min(lines.Count - 1, (int)((viewTop + viewHeight) / step) + k_Overscan);
        builtFrom = lo;
        builtTo = hi;
        if (ShowLineNumbers)
        {
            tree.Add(new(Gutter, Kind.Stack, Content) { Width = gutter, Background = GutterColor, Options = Options.ExcludeSemantics }).Part("codeEditor.gutter");
            for (int i = lo; i <= hi; ++i)
                tree.Add(new(NumberId(i), Kind.Text, Gutter)
                {
                    Y = k_Top + i * step, Height = step, Padding = 12, FontSize = FontSize * .9f, Font = Font, Align = TextAlign.Right,
                    Foreground = LineNumberColor
                }, (i + 1).ToString(CultureInfo.InvariantCulture)).Part("codeEditor.lineNumber");
            tree.Add(new(CurrentNumber, Kind.Text, Gutter)
            {
                Y = k_Top + caretLine * step, Height = step, Padding = 12, FontSize = FontSize * .9f, Font = Font, Align = TextAlign.Right,
                Foreground = CurrentLineNumberColor, Background = GutterColor, ZIndex = 1
            }, (caretLine + 1).ToString(CultureInfo.InvariantCulture)).Part("codeEditor.lineNumber codeEditor.lineNumber.current");
        }
        tree.Add(new(Clip, Kind.Stack, Content) { Options = Options.ClipChildren });
        tree.Add(new(Code, Kind.Stack, Clip) { X = -hOffset, Width = codeWidth, Height = height });
        if (HighlightCurrentLine)
            tree.Add(new(CurrentLine, Kind.Box, Code) { Y = k_Top + caretLine * step, Height = step, Background = CurrentLineColor, Options = Options.ExcludeSemantics })
                .Part("codeEditor.currentLine");
        for (int i = lo; i <= hi; ++i)
        {
            string line = MarkupOf(i);
            if (line.Length == 0) continue;
            tree.Add(new(LineId(i), Kind.RichText, Code)
            {
                X = k_Pad, Y = k_Top + i * step, Width = -1, Height = step, FontSize = FontSize, Font = Font, Align = TextAlign.Left,
                Foreground = PlainColor, Options = Options.ExcludeSemantics
            }, line);
            string bold = heavy[i];
            if (bold.Length > 0)
                tree.Add(new(HeavyId(i), Kind.RichText, Code)
                {
                    X = k_Pad + FontSize * k_BoldShift, Y = k_Top + i * step, Width = -1, Height = step, FontSize = FontSize, Font = Font,
                    Align = TextAlign.Left, Foreground = PlainColor, Options = Options.ExcludeSemantics
                }, bold);
        }
        // The canvas's own multiline field does the editing; its text is clear, so the colored lines under it show.
        tree.Add(new(Field, Kind.TextField, Code)
        {
            Height = height, Padding = k_Pad, FontSize = FontSize, Font = Font, Foreground = PlainColor & 0xffffff00, CaretColor = CaretColor,
            Background = 0x00000001, BorderWidth = -1, Radius = -1, Options = Options.Multiline
        }, text, Name).Part("codeEditor.field");
        if (scrollWidth > clipWidth + 1)
        {
            // A sideways bar for long lines, under the code.
            tree.Add(new(Bar, Kind.Stack, first) { Height = 12, Options = Options.PointerEvents }, "", UiStrings.Get("codeEditor.scrollSideways")).Part("codeEditor.scrollBar");
            float track = Math.Max(1, clipWidth), share = Math.Clamp(clipWidth / scrollWidth, .05f, 1);
            tree.Add(new(Thumb, Kind.Box, Bar)
            {
                X = gutter + hOffset / scrollWidth * track, Width = track * share, Height = 6, AlignY = .5f, Radius = 3, Background = LineNumberColor,
                Options = Options.ExcludeSemantics
            }).Part("codeEditor.scrollThumb");
        }
        if (ShowStatus)
            tree.Add(new(Status, Kind.Text, first)
            {
                Height = 28, Padding = 12, FontSize = FontSize * .8f, Foreground = StatusColor, Align = TextAlign.Right, Background = GutterColor
            }, StatusText()).Part("codeEditor.status");
    }

    private string StatusText() =>
        UiStrings.Format("codeEditor.status", caretLine + 1, caretColumn, lines.Count.ToString("N0", CultureInfo.InvariantCulture),
            language == CodeLanguage.CSharp ? "C#" : language == CodeLanguage.Json ? "JSON" : UiStrings.Get("codeEditor.plainText"));

    // The line holding a byte offset of the text.
    private int LineAt(int bytes)
    {
        int lo = 0, hi = lines.Count - 1;
        while (lo < hi)
        {
            int mid = (lo + hi + 1) / 2;
            if (lineBytes[mid] <= bytes) lo = mid; else hi = mid - 1;
        }
        return lo;
    }

    private int ColumnAt(int line, int bytes)
    {
        int within = Math.Clamp(bytes - lineBytes[line], 0, Encoding.UTF8.GetByteCount(lines[line]));
        var raw = Encoding.UTF8.GetBytes(lines[line]);
        return Encoding.UTF8.GetCharCount(raw, 0, within);
    }

    private int ByteAt(int line, int column)
    {
        line = Math.Clamp(line, 0, lines.Count - 1);
        column = Math.Clamp(column, 0, lines[line].Length);
        return lineBytes[line] + Encoding.UTF8.GetByteCount(lines[line].AsSpan(0, column));
    }

    // Takes the field's new text: finds the changed lines, colors them, and patches the lines in view without a rebuild
    // unless lines came or went.
    private void Take(WidgetCanvas canvas, string next)
    {
        if (next == text) return;
        Restyle();
        var fresh = next.Split('\n');
        int oldCount = lines.Count, top = 0;
        while (top < oldCount && top < fresh.Length && lines[top] == fresh[top]) ++top;
        int tail = 0;
        while (tail < oldCount - top && tail < fresh.Length - top && lines[oldCount - 1 - tail] == fresh[fresh.Length - 1 - tail]) ++tail;
        int removed = oldCount - top - tail, added = fresh.Length - top - tail;
        lines.RemoveRange(top, removed);
        lines.InsertRange(top, new ArraySegment<string>(fresh, top, added));
        states.RemoveRange(top, removed);
        markup.RemoveRange(top, removed);
        heavy.RemoveRange(top, removed);
        for (int i = 0; i < added; ++i) { states.Insert(top, 0); markup.Insert(top, null); heavy.Insert(top, ""); }
        text = next;
        Recount(top);
        int recolored = Retokenize(top, false, top + added - 1);
        if (added != removed || builtTo < 0) { Changed?.Invoke(); return; }
        float needed = k_Pad * 2 + 2 + maxChars * FontSize * CharWidth + 40;
        if (needed > codeWidth) { Changed?.Invoke(); return; }
        // Lines from the edit down to where the colors settle; a line that turned empty or non-empty needs a rebuild.
        for (int i = Math.Max(top, builtFrom); i <= Math.Min(Math.Min(builtTo, recolored), lines.Count - 1); ++i)
        {
            ulong id = LineId(i);
            string line = MarkupOf(i);
            bool exists = Ui.Exists(canvas, id);
            if (exists != (line.Length > 0)) { Changed?.Invoke(); return; }
            if (exists) canvas.SetText(id, line);
            // The bold copy likewise: it comes and goes with the line's first and last bold token.
            ulong boldId = HeavyId(i);
            string bold = heavy[i];
            if (Ui.Exists(canvas, boldId) != (bold.Length > 0)) { Changed?.Invoke(); return; }
            if (bold.Length > 0) canvas.SetText(boldId, bold);
        }
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + k_Range) return false;
        if (e.Id == Field && e.Type == EventType.Edited)
        {
            int length = text.Length, count = lines.Count;
            Take(canvas, canvas.GetText(Field));
            TextChanged?.Invoke(text);
            if (!readOnly && text.Length == length + 1) AfterTyping(canvas, count);
            return true;
        }
        if (e.Id == Bar)
        {
            switch (e.Type)
            {
                case EventType.PointerDown:
                    canvas.ClaimPointer(Bar);
                    dragThumb = true;
                    if (canvas.TryGetBounds(Thumb, out var thumb) && !thumb.Contains(e.X, thumb.Y + 1)) thumbGrab = thumb.Width / 2;
                    else thumbGrab = e.X - thumb.X;
                    DragThumb(canvas, e.X);
                    return true;
                case EventType.PointerMove when dragThumb: DragThumb(canvas, e.X); return true;
                case EventType.PointerUp: dragThumb = false; return true;
            }
        }
        return true;
    }

    private void DragThumb(WidgetCanvas canvas, float x)
    {
        if (!canvas.TryGetBounds(Bar, out var bar)) return;
        float track = Math.Max(1, clipWidth), share = Math.Clamp(clipWidth / scrollWidth, .05f, 1);
        float left = x - thumbGrab - bar.X - GutterWidth;
        SetHorizontal(canvas, left / Math.Max(1, track * (1 - share)) * (scrollWidth - clipWidth));
    }

    private void SetHorizontal(WidgetCanvas canvas, float value)
    {
        float next = Math.Clamp(value, 0, Math.Max(0, scrollWidth - clipWidth));
        if (next == hOffset) return;
        hOffset = next;
        Ui.Place(canvas, Code, x: -hOffset);
        Ui.Place(canvas, Thumb, x: GutterWidth + hOffset / scrollWidth * Math.Max(1, clipWidth));
    }

    // Edits made here reach the text at once: a rebuild before their own Edited event would put the old text back.
    private void Sync(WidgetCanvas canvas)
    {
        Take(canvas, canvas.GetText(Field));
        TextChanged?.Invoke(text);
    }

    // Enter keeps the indentation (one step more after an opening bracket); "}" on a blank line steps back out. Either
    // undoes in one step with the key that caused it.
    private void AfterTyping(WidgetCanvas canvas, int linesBefore)
    {
        if (canvas.FocusedField != Field || !canvas.TryGetSelection(out var sel) || sel.Anchor != sel.Caret) return;
        // An undo can also bring back one character; typing leaves nothing to redo.
        if (sel.CanRedo) return;
        int line = LineAt(sel.Caret), column = ColumnAt(line, sel.Caret);
        if (column == 0 && line > 0 && lines.Count == linesBefore + 1)
        {
            string previous = lines[line - 1];
            string indent = previous[..(previous.Length - previous.TrimStart(' ', '\t').Length)];
            string trimmed = previous.TrimEnd();
            bool opens = trimmed.EndsWith('{') || trimmed.EndsWith('[') || trimmed.EndsWith('(');
            string inner = opens ? indent + new string(' ', IndentSize) : indent;
            if (inner.Length == 0) return;
            string rest = lines[line];
            canvas.BeginEditGroup(Field, joinLast: true);
            try
            {
                if (opens && rest.TrimStart().Length > 0 && rest.TrimStart()[0] is '}' or ']' or ')')
                {
                    // Between brackets: the caret goes on an indented line of its own and the closing bracket below.
                    canvas.Edit(EditAction.Insert, inner + "\n" + indent);
                    for (int i = 0; i < indent.Length + 1; ++i) canvas.Edit(EditAction.Left);
                }
                else canvas.Edit(EditAction.Insert, inner);
            }
            finally { canvas.EndEditGroup(Field); }
            Sync(canvas);
            return;
        }
        if (column > 0 && lines[line][column - 1] is '}' or ']' && lines[line][..(column - 1)].Trim().Length == 0 && column - 1 >= IndentSize
            && lines[line][..(column - 1)].EndsWith(new string(' ', IndentSize)))
        {
            canvas.BeginEditGroup(Field, joinLast: true);
            try
            {
                canvas.SetSelection(sel.Caret - 1 - IndentSize, sel.Caret - 1);
                canvas.Edit(EditAction.Backspace);
                canvas.Edit(EditAction.Right);
            }
            finally { canvas.EndEditGroup(Field); }
            Sync(canvas);
        }
    }

    /// <summary>Indents (or with <paramref name="outdent"/> outdents) the lines of the selection, or inserts spaces to the next
    /// tab stop at the caret, as Tab and Shift+Tab do; one undo step brings back the lines and the selection. The field
    /// must have focus.</summary>
    public bool Indent(WidgetCanvas canvas, bool outdent)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (readOnly || !enabled || canvas.FocusedField != Field || !canvas.TryGetSelection(out var sel)) return false;
        Take(canvas, canvas.GetText(Field));
        int a = Math.Min(sel.Anchor, sel.Caret), b = Math.Max(sel.Anchor, sel.Caret);
        int from = LineAt(a), to = LineAt(b);
        if (to > from && b == lineBytes[to]) --to;
        string unit = new(' ', Math.Max(1, IndentSize));
        if (from == to && !outdent && a == b)
        {
            int column = ColumnAt(from, a);
            canvas.Edit(EditAction.Insert, new string(' ', unit.Length - column % unit.Length));
            Sync(canvas);
            return true;
        }
        if (from == to && !outdent && a != b && (ColumnAt(from, a) > 0 || ColumnAt(from, b) < lines[from].Length))
        {
            canvas.Edit(EditAction.Insert, unit);
            Sync(canvas);
            return true;
        }
        // Whole lines, from the last up, so the offsets of the lines above stay right; one undo step for them all, and
        // the selection then covers them.
        canvas.BeginEditGroup(Field);
        int removed = 0;
        try
        {
            for (int line = to; line >= from; --line)
            {
                int start = lineBytes[line];
                if (outdent)
                {
                    int spaces = 0;
                    while (spaces < unit.Length && spaces < lines[line].Length && lines[line][spaces] == ' ') ++spaces;
                    if (spaces == 0 && lines[line].StartsWith('\t')) spaces = 1;
                    removed = spaces;
                    if (spaces == 0) continue;
                    canvas.SetSelection(start, start + spaces);
                    canvas.Edit(EditAction.Backspace);
                }
                else
                {
                    if (lines[line].Length == 0) continue;
                    canvas.SetSelection(start, start);
                    canvas.Edit(EditAction.Insert, unit);
                }
            }
            Take(canvas, canvas.GetText(Field));
            // A lone caret stays where it was in its line.
            if (a == b) canvas.SetSelection(Math.Max(lineBytes[from], a - removed), Math.Max(lineBytes[from], a - removed));
            else canvas.SetSelection(lineBytes[from], ByteAt(to, lines[to].Length));
        }
        finally { canvas.EndEditGroup(Field); }
        TextChanged?.Invoke(text);
        return true;
    }

    /// <summary>Puts the caret at the start of a line (from one) and scrolls to it.</summary>
    public void GoToLine(WidgetCanvas canvas, int line)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        int index = Math.Clamp(line - 1, 0, lines.Count - 1);
        canvas.SetFocus(Field);
        canvas.SetSelection(lineBytes[index], lineBytes[index]);
        Reveal(canvas, index, 0);
    }

    private void Reveal(WidgetCanvas canvas, int line, int column)
    {
        float top = k_Top + line * Step;
        if (canvas.TryGetScroll(Scroll, out var m))
        {
            if (top < m.Offset) canvas.SetScroll(Scroll, Math.Max(0, top - k_Top));
            else if (top + Step > m.Offset + m.Viewport) canvas.SetScroll(Scroll, top + Step - m.Viewport + k_Top);
        }
        // Sideways, from the line's measured width when it is in view, else from the font size.
        float x = column * FontSize * .55f;
        if (canvas.TryGetBounds(LineId(line), out var drawn) && lines[line].Length > 0) x = drawn.Width * column / lines[line].Length;
        x += k_Pad;
        if (x < hOffset + 8) SetHorizontal(canvas, x - 40);
        else if (x > hOffset + clipWidth - 24) SetHorizontal(canvas, x - clipWidth + 60);
    }

    /// <summary>Follows the caret, the scroll position and the editor's size; handles Tab and Shift+Tab. Call every frame.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (canvas.TryGetScroll(Scroll, out var metrics))
        {
            viewTop = metrics.Offset;
            if (metrics.Viewport > 0 && MathF.Abs(metrics.Viewport - viewHeight) > .5f) { viewHeight = metrics.Viewport; Changed?.Invoke(); }
            float step = Step;
            int lo = (int)((viewTop - k_Top) / step), hi = (int)((viewTop + viewHeight) / step);
            if (builtTo >= 0 && ((lo < builtFrom && builtFrom > 0) || (hi > builtTo && builtTo < lines.Count - 1))) Changed?.Invoke();
        }
        if (canvas.TryGetBounds(Clip, out var clip) && clip.Width > 0 && MathF.Abs(clip.Width - clipWidth) > .5f)
        {
            clipWidth = clip.Width;
            Changed?.Invoke();
        }
        // Lines in view may be wider than the estimate (wide letters): widen the code before they would wrap.
        for (int i = builtFrom; i <= builtTo && i < lines.Count; ++i)
            if (canvas.TryGetBounds(LineId(i), out var drawn) && drawn.Width > measuredWidth)
            {
                measuredWidth = drawn.Width;
                if (k_Pad * 2 + 2 + measuredWidth + 40 > codeWidth) Changed?.Invoke();
                else if (k_Pad * 2 + measuredWidth + 40 > scrollWidth + 1)
                {
                    // A longer line widens the sideways range; the bar adjusts in place, or appears with a rebuild.
                    scrollWidth = k_Pad * 2 + measuredWidth + 40;
                    if (scrollWidth > clipWidth + 1 && !Ui.Exists(canvas, Thumb)) Changed?.Invoke();
                    else if (Ui.Exists(canvas, Thumb))
                    {
                        var g = canvas.GetGeometry(Thumb);
                        g.Width = Math.Max(1, clipWidth) * Math.Clamp(clipWidth / scrollWidth, .05f, 1);
                        g.X = GutterWidth + hOffset / scrollWidth * Math.Max(1, clipWidth);
                        canvas.SetGeometry(Thumb, g);
                    }
                }
            }
        bool focused = canvas.FocusedField == Field;
        // Tab moves focus between controls; in the editor it indents, so focus comes back to where it was.
        if (enabled && !readOnly && (focused || wasFocused) && KitKeys.Down(KeyCode.Tab))
        {
            if (!focused)
            {
                canvas.SetFocus(Field);
                canvas.SetSelection(savedAnchor, savedCaret);
            }
            Indent(canvas, KitKeys.Shift);
            focusBack = true;
            focused = true;
        }
        else if (focusBack && !focused && wasFocused)
        {
            canvas.SetFocus(Field);
            canvas.SetSelection(savedAnchor, savedCaret);
            focused = true;
        }
        else focusBack = false;
        if (focused && canvas.TryGetSelection(out var sel))
        {
            savedAnchor = sel.Anchor;
            savedCaret = sel.Caret;
            int line = LineAt(sel.Caret), column = ColumnAt(line, sel.Caret) + 1;
            if (line != caretLine || column != caretColumn)
            {
                int was = caretLine;
                caretLine = line;
                caretColumn = column;
                Ui.Place(canvas, CurrentLine, y: k_Top + line * Step);
                if (was != line && ShowLineNumbers && Ui.Exists(canvas, CurrentNumber))
                {
                    // The bright number sits over the dim one of the caret's line.
                    Ui.Place(canvas, CurrentNumber, y: k_Top + line * Step);
                    canvas.SetText(CurrentNumber, (line + 1).ToString(CultureInfo.InvariantCulture));
                }
                if (ShowStatus && Ui.Exists(canvas, Status)) canvas.SetText(Status, StatusText());
                Reveal(canvas, line, column - 1);
                CaretMoved?.Invoke(line + 1, column);
            }
        }
        wasFocused = focused;
    }

    /// <summary>Takes the palette's light or dark look; <see cref="Theme"/> becomes <see cref="CodeTheme.Dark"/> or
    /// <see cref="CodeTheme.Light"/>.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        bool dark = p.IsDark;
        Background = dark ? 0x131a26ffu : 0xffffffffu;
        GutterColor = dark ? 0x161e2bffu : 0xf3f5f9ffu;
        LineNumberColor = dark ? 0x5a6b88ffu : 0xa3adbcffu;
        CurrentLineNumberColor = dark ? 0xc9d3e2ffu : 0x1b2330ffu;
        CurrentLineColor = dark ? 0xffffff0au : 0x0000000au;
        CaretColor = dark ? 0xffce65ffu : 0x1b2330ffu;
        BorderColor = p.Border;
        StatusColor = p.MutedText;
        theme = dark ? CodeTheme.Dark() : CodeTheme.Light();
        Changed?.Invoke();
    }
}
