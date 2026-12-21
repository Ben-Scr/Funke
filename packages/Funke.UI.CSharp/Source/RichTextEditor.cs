using System;
using System.Collections.Generic;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A text editor with styled text, as in a notes app: a toolbar for headings, text sizes, bold, italic, underline,
/// strikethrough, text colors, a highlight, bullet and numbered lists, links, images and clearing the formatting, over
/// a multiline RichEditing field. Toolbar buttons light up for the styles of the selection. Ctrl+B, I and U, undo and
/// redo work as in word processors; Ctrl+click opens a link (LinkClicked). The text is markup (&lt;b&gt;, &lt;i&gt;,
/// &lt;u&gt;, &lt;s&gt;, &lt;color=#rrggbbaa&gt;, &lt;mark=#rrggbbaa&gt;, &lt;size=N&gt;, &lt;h1&gt; to &lt;h3&gt;,
/// &lt;link=url&gt;, &lt;img=uuid w=N h=N&gt;, &lt;li&gt;) to save and load. The image button shows when ImageRequested
/// has a handler, which answers with <see cref="InsertImage"/>. Build it with Build, pass every event to HandleEvent,
/// call Update every frame and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to
/// <c>firstId + 255</c>.
/// </summary>
public sealed class RichTextEditor
{
    private readonly ulong first;
    private string text = "";
    private TextFormat format;
    private bool linkOpen, focusLink;
    private string linkUrl = "";

    public RichTextEditor(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 256) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static r => ((RichTextEditor)r).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the editor's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The text shows with its styles but cannot be edited; the toolbar is hidden and a click opens a link.
    /// Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The text was edited or formatted: its markup.</summary>
    public event Action<string>? TextChanged;
    /// <summary>A link was clicked (Ctrl+click while editing, a plain click when read-only): its target.</summary>
    public event Action<string>? LinkClicked;
    /// <summary>The image button was pressed. Pick a texture (a file dialog, a gallery) and pass it to
    /// <see cref="InsertImage"/>, now or later; the field keeps its selection meanwhile. Without a handler the toolbar
    /// has no image button.</summary>
    public event Action? ImageRequested;

    /// <summary>The text colors offered after the default one, which removes the color.</summary>
    public List<uint> Colors { get; } = [0xff6b6bff, 0xffa94dff, 0x51cf66ff, 0x4dabf7ff, 0xb197fcff];
    /// <summary>The text sizes offered after the field's own, in canvas units.</summary>
    public List<int> Sizes { get; } = [12, 14, 16, 24, 32, 48];
    public uint HighlightColor { get; set; } = 0xffd43b66;
    public string Placeholder { get => placeholder ?? UiStrings.Get("richText.placeholder"); set => placeholder = value; }
    public string LinkPlaceholder { get; set; } = "https://";
    public string Name { get => name ?? UiStrings.Get("richText.name"); set => name = value; }
    private string? placeholder, name;
    // The paragraph styles' list, made again only when the language changes.
    private string paragraphLabels = "";
    private int paragraphRevision = -1;
    public bool ShowToolbar { get; set; } = true;
    /// <summary>The editor's height; zero fills the parent.</summary>
    public float Height { get; set; } = 320;
    public float FontSize { get; set; } = 20;
    /// <summary>The toolbar's least height; its buttons wrap onto more rows when the editor is narrow.</summary>
    public float ToolbarHeight { get; set; } = 48;
    /// <summary>Corner radius and border of the editor; set both to zero (or negative) when it fills a panel that has
    /// its own frame.</summary>
    public float Radius { get; set; } = 14;
    public float BorderWidth { get; set; } = 1;
    public uint FieldColor { get; set; } = 0x131a26ff;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint OnAccentColor { get; set; } = 0x0f141cff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;

    /// <summary>The markup. Setting it replaces the text after the next build.</summary>
    public string Text
    {
        get => text;
        set { text = value ?? ""; Changed?.Invoke(); }
    }
    public ulong Field => first + 1;
    /// <summary>What the selection shares, as the toolbar shows it.</summary>
    public TextFormat Format => format;

    private ulong Bar => first + 2;
    private ulong HeadingChoice => first + 4;
    private ulong SizeChoice => first + 5;
    private ulong LinkRow => first + 6;
    private ulong LinkField => first + 7;
    private ulong LinkApply => first + 8;
    private ulong LinkRemove => first + 9;
    private ulong LinkCancel => first + 10;
    private ulong Tool(FormatAction action) => first + 16 + (ulong)action;
    private ulong LinkTool => first + 28;
    private ulong ImageTool => first + 29;
    private ulong Swatch(int i) => first + 32 + (ulong)i;
    private const int k_Swatches = 12;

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
        tree.Add(new(first, Kind.Column, parent)
        {
            Height = Height, Gap = 0, Radius = Radius > 0 ? Radius : -1, Background = Background, BorderWidth = BorderWidth > 0 ? BorderWidth : -1, BorderColor = BorderColor,
            Options = Options.ClipChildren
        }).Part("richText");
        if (ShowToolbar && !readOnly)
        {
            tree.Add(new(Bar, Kind.Wrap, first) { Height = -1, MinHeight = ToolbarHeight, Padding = 6, Gap = 4 }, "", UiStrings.Get("richText.formatting")).Part("richText.toolbar");
            tree.Add(new(HeadingChoice, Kind.Dropdown, Bar)
            {
                Width = 132, Height = 36, FontSize = FontSize * .8f, Radius = 8, Value = Math.Min(format.Heading, 3u)
            }, ParagraphLabels(), UiStrings.Get("richText.paragraphStyle")).Part("richText.dropdown");
            int size = format.Size > 0 ? Sizes.IndexOf((int)format.Size) + 1 : 0;
            tree.Add(new(SizeChoice, Kind.Dropdown, Bar)
            {
                Width = 84, Height = 36, FontSize = FontSize * .8f, Radius = 8, Value = Math.Max(0, size)
            }, SizeLabels(), UiStrings.Get("richText.textSize")).Part("richText.dropdown");
            Divider(tree, 0);
            ToolButton(tree, FormatAction.Bold, UiStrings.Get("richText.boldGlyph"), UiStrings.Get("richText.bold"), (format.Styles & TextStyles.Bold) != 0, FontStyle.Bold);
            ToolButton(tree, FormatAction.Italic, UiStrings.Get("richText.italicGlyph"), UiStrings.Get("richText.italic"), (format.Styles & TextStyles.Italic) != 0, FontStyle.Italic);
            ToolButton(tree, FormatAction.Underline, UiStrings.Get("richText.underlineGlyph"), UiStrings.Get("richText.underline"), (format.Styles & TextStyles.Underline) != 0, 0);
            // The underline and strike glyphs are drawn, as the toolbar's text has neither.
            tree.Add(new(Tool(FormatAction.Underline) + 64, Kind.Box, Tool(FormatAction.Underline))
            {
                Width = 12, Height = 2, AlignX = .5f, AlignY = .5f, Y = 11, Background = ToolInk((format.Styles & TextStyles.Underline) != 0),
                Options = Options.ExcludeSemantics
            });
            ToolButton(tree, FormatAction.Strike, UiStrings.Get("richText.strikeGlyph"), UiStrings.Get("richText.strike"), (format.Styles & TextStyles.Strike) != 0, 0);
            tree.Add(new(Tool(FormatAction.Strike) + 64, Kind.Box, Tool(FormatAction.Strike))
            {
                Width = 16, Height = 2, AlignX = .5f, AlignY = .5f, Y = 1, Background = ToolInk((format.Styles & TextStyles.Strike) != 0),
                Options = Options.ExcludeSemantics
            });
            Divider(tree, 1);
            int swatches = Math.Min(Colors.Count, k_Swatches - 1);
            SwatchButton(tree, 0, TextColor, UiStrings.Get("richText.defaultColor"), format.Color == 0);
            for (int i = 0; i < swatches; ++i) SwatchButton(tree, i + 1, Colors[i], UiStrings.Format("richText.color", i + 1), format.Color == Colors[i]);
            Divider(tree, 2);
            ToolButton(tree, FormatAction.Highlight, "", UiStrings.Get("richText.highlight"), format.Highlight != 0, 0);
            Icon(tree, Tool(FormatAction.Highlight), "M0 0M20 20M4 15L12 4L16 7L8 18L4 18Z", HighlightColor | 0xff, false);
            ToolButton(tree, FormatAction.Bullets, "", UiStrings.Get("richText.bullets"), format.Bullets, 0);
            Icon(tree, Tool(FormatAction.Bullets), "M0 0M20 20M8 4H18M8 10H18M8 16H18M3 3.2L3 4.8M3 9.2L3 10.8M3 15.2L3 16.8", ToolInk(format.Bullets), true);
            ToolButton(tree, FormatAction.Numbers, "", UiStrings.Get("richText.numbers"), format.Numbers, 0);
            Icon(tree, Tool(FormatAction.Numbers), "M0 0M20 20M8 4H18M8 10H18M8 16H18M2.5 2.5L3.5 2V6M2 8.5H4V10H2V11.5H4M2 14.5H4V17.5H2M2 16H4",
                ToolInk(format.Numbers), true);
            Button(tree, LinkTool, UiStrings.Get("richText.link"), format.Link != 0 || linkOpen);
            Icon(tree, LinkTool, "M0 0M20 20M8.5 11.5L11.5 8.5M7 10L5 12A2.8 2.8 0 0 0 8 15L10 13M13 10L15 8A2.8 2.8 0 0 0 12 5L10 7",
                ToolInk(format.Link != 0 || linkOpen), true);
            if (ImageRequested != null)
            {
                Button(tree, ImageTool, UiStrings.Get("richText.insertImage"), false);
                Icon(tree, ImageTool, "M0 0M20 20M3 4H17V16H3ZM3 14L8 9L12 13L14 11L17 14M12.5 7.5H13.5", TextColor, true);
            }
            ToolButton(tree, FormatAction.Clear, "", UiStrings.Get("richText.clear"), false, 0);
            Icon(tree, Tool(FormatAction.Clear), "M0 0M18 18M4 4L14 14M14 4L4 14", MutedTextColor, true);
            tree.Add(new(first + 3, Kind.Box, first) { Height = 1, Background = BorderColor }).Part("richText.divider");
            if (linkOpen) BuildLinkRow(tree);
        }
        tree.Add(new(Field, Kind.TextField, first)
        {
            Padding = 14, FontSize = FontSize, Background = FieldColor, Foreground = TextColor, Radius = -1, BorderWidth = -1,
            Options = Options.Multiline | Options.RichEditing
        }, text, Name, Placeholder).Part("richText.field");
    }

    // A row under the toolbar for the link's target: the field, Apply, Remove (on a link) and Cancel.
    private void BuildLinkRow(WidgetTree tree)
    {
        tree.Add(new(LinkRow, Kind.Row, first) { Height = ToolbarHeight, Padding = 6, Gap = 6, AlignY = .5f }, "", UiStrings.Get("richText.linkEditor")).Part("richText.linkRow");
        tree.Add(new(LinkField, Kind.TextField, LinkRow)
        {
            Height = 36, FontSize = FontSize * .8f, Radius = 8, Background = FieldColor, Foreground = TextColor, Input = InputType.Url
        }, linkUrl, UiStrings.Get("richText.linkAddress"), LinkPlaceholder).Part("richText.linkField");
        RowButton(tree, LinkApply, UiStrings.Get("common.apply"), true);
        if (format.Link != 0) RowButton(tree, LinkRemove, UiStrings.Get("common.remove"), false);
        RowButton(tree, LinkCancel, UiStrings.Get("common.cancel"), false);
        tree.Add(new(first + 11, Kind.Box, first) { Height = 1, Background = BorderColor }).Part("richText.divider");
    }

    private string SizeLabels()
    {
        var labels = new List<string> { UiStrings.Get("richText.size") };
        foreach (int size in Sizes) labels.Add(size.ToString(CultureInfo.InvariantCulture));
        return string.Join('\n', labels);
    }

    private string ParagraphLabels()
    {
        if (paragraphRevision == UiStrings.Revision) return paragraphLabels;
        paragraphRevision = UiStrings.Revision;
        return paragraphLabels = string.Join('\n', UiStrings.Get("richText.body"), UiStrings.Get("richText.heading1"), UiStrings.Get("richText.heading2"),
            UiStrings.Get("richText.heading3"));
    }

    private uint ToolInk(bool active) => active ? OnAccentColor : TextColor;

    private void ToolButton(WidgetTree tree, FormatAction action, string label, string name, bool active, FontStyle style)
    {
        tree.Add(new(Tool(action), Kind.Button, Bar)
        {
            Width = 38, Height = 36, Padding = 0, Radius = 8, FontSize = FontSize, Style = style, BorderWidth = -1,
            Background = active ? AccentColor : 0x00000001, Foreground = ToolInk(active),
            Options = active ? Options.Selected : 0
        }, label, name).Part(active ? "button.icon button.icon.on richText.tool richText.tool.on" : "button.icon richText.tool");
    }

    private void Button(WidgetTree tree, ulong id, string name, bool active)
    {
        tree.Add(new(id, Kind.Button, Bar)
        {
            Width = 38, Height = 36, Padding = 0, Radius = 8, BorderWidth = -1, Background = active ? AccentColor : 0x00000001,
            Options = active ? Options.Selected : 0
        }, "", name).Part(active ? "button.icon button.icon.on richText.tool richText.tool.on" : "button.icon richText.tool");
    }

    private void RowButton(WidgetTree tree, ulong id, string label, bool primary)
    {
        tree.Add(new(id, Kind.Button, LinkRow)
        {
            Width = -1, Height = 36, Padding = 12, Radius = 8, FontSize = FontSize * .8f, BorderWidth = primary ? -1 : 1, BorderColor = BorderColor,
            Background = primary ? AccentColor : 0x00000001, Foreground = primary ? OnAccentColor : TextColor
        }, label).Part(primary ? "button.primary richText.linkButton" : "button.secondary richText.linkButton");
    }

    // A tool's drawn glyph: filled, or stroked like the list and link icons.
    private void Icon(WidgetTree tree, ulong tool, string path, uint color, bool stroke)
    {
        var icon = new Widget(tool + 64, Kind.Path, tool)
        {
            Width = 20, Height = 20, AlignX = .5f, AlignY = .5f, Fit = ImageFit.Contain, Options = Options.ExcludeSemantics
        };
        if (stroke) { icon.BorderWidth = 2; icon.BorderColor = color; }
        else icon.Background = color;
        tree.Add(icon, path).Part("button.icon.glyph");
    }

    private void SwatchButton(WidgetTree tree, int i, uint color, string name, bool active)
    {
        ulong id = Swatch(i);
        tree.Add(new(id, Kind.Button, Bar)
        {
            Width = 30, Height = 36, Padding = 0, Radius = 8, BorderWidth = -1, Background = 0x00000001
        }, "", active ? UiStrings.Format("common.current", name) : name).Part(active ? "richText.swatch richText.swatch.current" : "richText.swatch");
        tree.Add(new(id + 64, Kind.Box, id)
        {
            Width = 18, Height = 18, AlignX = .5f, AlignY = .5f, Radius = 9, Background = color, BorderWidth = 1, BorderColor = BorderColor,
            Options = Options.ExcludeSemantics
        });
    }

    private void Divider(WidgetTree tree, int i) =>
        tree.Add(new(first + 12 + (ulong)i, Kind.Box, Bar) { Width = 1, Height = 36, Background = BorderColor }).Part("richText.divider");

    /// <summary>Lights the toolbar for the selection's styles; call every frame.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (focusLink && canvas.SetFocus(LinkField)) focusLink = false;
        if (!canvas.TryGetFormat(Field, out var now)) return;
        if (now.Styles == format.Styles && now.Color == format.Color && now.Highlight == format.Highlight && now.Bullets == format.Bullets
            && now.Numbers == format.Numbers && now.Heading == format.Heading && now.Link == format.Link && now.Size == format.Size) return;
        format = now;
        Changed?.Invoke();
    }

    /// <summary>Puts an image (a texture asset UUID and its size in canvas units) in place of the field's selection, as
    /// the answer to ImageRequested. Screen readers say <paramref name="alt"/> for it.</summary>
    public bool InsertImage(WidgetCanvas canvas, ulong texture, float width, float height, string alt = "")
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled || readOnly || !canvas.InsertImage(Field, texture, width, height, alt)) return false;
        TakeText(canvas);
        return true;
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id < first || e.Id >= first + 256) return false;
        if (e.Type == EventType.Link && e.Id == Field)
        {
            if (canvas.TryGetLink(Field, (int)e.Value, out var url)) LinkClicked?.Invoke(url);
            return true;
        }
        if (e.Type == EventType.Edited && e.Id == Field)
        {
            string edited = canvas.GetText(Field);
            if (edited != text) { text = edited; TextChanged?.Invoke(text); }
            Update(canvas);
            return true;
        }
        if (e.Id == LinkField)
        {
            if (e.Type == EventType.Edited) linkUrl = canvas.GetText(LinkField);
            else if (e.Type == EventType.Submitted) ApplyLink(canvas, linkUrl.Trim());
            else if (e.Type == EventType.Cancel) CloseLink();
            return true;
        }
        if (e.Type == EventType.Change && (e.Id == HeadingChoice || e.Id == SizeChoice))
        {
            int choice = (int)e.Value;
            if (e.Id == HeadingChoice) canvas.Format(Field, FormatAction.Heading, (uint)Math.Clamp(choice, 0, 3));
            else canvas.Format(Field, FormatAction.Size, choice > 0 && choice <= Sizes.Count ? (uint)Sizes[choice - 1] : 0);
            TakeText(canvas);
            return true;
        }
        if (e.Type != EventType.Click) return true;
        if ((e.Id >= Tool(FormatAction.Bold) && e.Id <= Tool(FormatAction.Clear)) || e.Id == Tool(FormatAction.Numbers))
        {
            var action = (FormatAction)(e.Id - Tool(FormatAction.Bold));
            uint value = action == FormatAction.Highlight ? (format.Highlight != 0 ? 0 : HighlightColor) : 0;
            canvas.Format(Field, action, value);
        }
        else if (e.Id >= Swatch(0) && e.Id < Swatch(k_Swatches))
        {
            int i = (int)(e.Id - Swatch(0));
            canvas.Format(Field, FormatAction.Color, i == 0 || i > Colors.Count ? 0 : Colors[i - 1]);
        }
        else if (e.Id == LinkTool)
        {
            if (linkOpen) { CloseLink(); return true; }
            linkUrl = format.Link != 0 && canvas.TryGetLink(Field, (int)format.Link - 1, out var url) ? url : "";
            linkOpen = focusLink = true;
            Changed?.Invoke();
            return true;
        }
        else if (e.Id == ImageTool) { ImageRequested?.Invoke(); return true; }
        else if (e.Id == LinkApply) { ApplyLink(canvas, linkUrl.Trim()); return true; }
        else if (e.Id == LinkRemove) { ApplyLink(canvas, ""); return true; }
        else if (e.Id == LinkCancel) { CloseLink(); return true; }
        else return true;
        TakeText(canvas);
        return true;
    }

    private void ApplyLink(WidgetCanvas canvas, string url)
    {
        canvas.FormatLink(Field, url);
        linkOpen = focusLink = false;
        TakeText(canvas);
        Changed?.Invoke();
    }

    private void CloseLink()
    {
        linkOpen = focusLink = false;
        Changed?.Invoke();
    }

    // Takes the new markup now: a rebuild before the field's Edited event arrives would submit the old text.
    private void TakeText(WidgetCanvas canvas)
    {
        string now = canvas.GetText(Field);
        if (now != text) { text = now; TextChanged?.Invoke(text); }
        Update(canvas);
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        FieldColor = p.IsDark ? 0x131a26ff : 0xffffffff;
        Background = p.Panel;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        OnAccentColor = p.OnAccent;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}
