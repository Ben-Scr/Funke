using System;
using System.Collections.Generic;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A color picker: a saturation and brightness field, a hue bar, an optional opacity bar, a hex field and swatches.
/// Build it inline with Build, or as a color button with BuildButton plus BuildPopup, which opens the picker in a
/// popover under the button. Pass every event to HandleEvent and rebuild when Changed fires. It uses the widget keys
/// from <c>firstId</c> up to <c>firstId + 255</c>.
/// </summary>
public sealed class ColorPicker
{
    private const float k_Inset = 14;
    private const int k_MaxSwatches = 100, k_MaxChecks = 39;
    private readonly ulong first;
    private float hue, saturation, brightness = 1;
    private uint alpha = 255;
    private int dragging = -1;
    private bool open;
    private ulong overlay;
    private float popupX, popupY;

    public ColorPicker(ulong firstId, uint color = 0x45c8aeff)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 256) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        Color = color;
        UiStrings.Track(this, static c => ((ColorPicker)c).Changed?.Invoke());
    }

    /// <summary>The picker's look changed or the color moved: rebuild the tree.</summary>
    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; if (!value) { open = false; dragging = -1; } Changed?.Invoke(); } }
    /// <summary>The colour is shown but cannot be changed by the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>Fires on every change, also while a knob is dragged.</summary>
    public event Action<uint>? ColorChanged;
    /// <summary>Fires when the user settles on a color: a knob is released, a swatch chosen or the hex field confirmed.</summary>
    public event Action<uint>? ColorCommitted;

    /// <summary>The color as 0xRRGGBBAA. Setting it keeps the hue of grays and black, so the field does not jump to red.</summary>
    public uint Color
    {
        get => FromHsv(hue, saturation, brightness, alpha);
        set
        {
            var (h, s, v) = ToHsv(value);
            if (v > 0 && s > 0) hue = h;
            if (v > 0) saturation = s;
            brightness = v;
            alpha = value & 255;
            Changed?.Invoke();
        }
    }
    /// <summary>Degrees from 0 to 360.</summary>
    public float Hue { get => hue; set { hue = Math.Clamp(value, 0, 360); Changed?.Invoke(); } }
    /// <summary>From 0 to 1.</summary>
    public float Saturation { get => saturation; set { saturation = Math.Clamp(value, 0, 1); Changed?.Invoke(); } }
    /// <summary>From 0 to 1.</summary>
    public float Brightness { get => brightness; set { brightness = Math.Clamp(value, 0, 1); Changed?.Invoke(); } }

    public bool ShowAlpha { get; set; } = true;
    public bool ShowHex { get; set; } = true;
    public bool ShowSwatches { get; set; } = true;
    /// <summary>Preset colors shown under the field, at most 100.</summary>
    public List<uint> Swatches { get; } =
    [
        0xef4444ff, 0xf97316ff, 0xf59e0bff, 0xeab308ff, 0x84cc16ff, 0x22c55eff, 0x14b8a6ff, 0x06b6d4ff,
        0x3b82f6ff, 0x6366f1ff, 0x8b5cf6ff, 0xd946efff, 0xec4899ff, 0xffffffff, 0x94a3b8ff, 0x0f172aff
    ];
    /// <summary>The popover is open (BuildButton and BuildPopup).</summary>
    public bool IsOpen => open;

    // Sizes in canvas units.
    public float Width { get; set; } = 340;
    public float FieldHeight { get; set; } = 200;
    public float BarHeight { get; set; } = 18;
    public float Padding { get; set; } = 16;
    public float Gap { get; set; } = 12;
    public float Radius { get; set; } = 16;
    public float FontSize { get; set; } = 18;
    public float SwatchSize { get; set; } = 30;

    // Colors, 0xRRGGBBAA.
    public uint Background { get; set; } = 0x1a2232ff;
    public uint FieldColor { get; set; } = 0x131a26ff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint ShadowColor { get; set; } = 0x00000090;

    private ulong Id(int offset) => first + (ulong)offset;
    private ulong Root => Id(0);
    private ulong Field => Id(1);
    private ulong FieldBox => Id(2);
    private ulong HueBar => Id(5);
    private ulong HueTrack => Id(6);
    private ulong AlphaBar => Id(14);
    private ulong AlphaTrack => Id(15);
    private ulong Hex => Id(102);
    private ulong Swatch(int index) => Id(120 + index);
    private ulong Button => Id(230);

    public void Open() { open = true; Changed?.Invoke(); }
    public void Close() { open = false; dragging = -1; Changed?.Invoke(); }

    /// <summary>Adds the whole picker under <paramref name="parent"/>.</summary>
    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildCore(WidgetTree tree, ulong parent) => Add(tree, parent, false);

    /// <summary>Adds a button showing the color and its hex code; a click opens the popover that BuildPopup adds.</summary>
    public void BuildButton(WidgetTree tree, ulong parent, string label = "")
    {
        int start = tree.Count;
        BuildButtonCore(tree, parent, label);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildButtonCore(WidgetTree tree, ulong parent, string label = "")
    {
        ArgumentNullException.ThrowIfNull(tree);
        uint color = Color;
        tree.Add(new(Button, Kind.Button, parent) { Width = -1, Padding = 8, Radius = 10, Background = FieldColor, Foreground = TextColor },
            "", string.IsNullOrEmpty(label) ? UiStrings.Format("colorPicker.color", HexText(color)) : label).Part("colorPicker.button");
        tree.Add(new(Id(231), Kind.Row, Button) { Width = -1, Gap = 10 });
        tree.Add(new(Id(232), Kind.Box, Id(231))
        {
            Width = 28, Height = 28, AlignY = .5f, Radius = 7, Background = color | 255, BorderWidth = 1.5f, BorderColor = 0xffffff40
        }).Part("colorPicker.buttonSwatch");
        tree.Add(new(Id(233), Kind.Text, Id(231)) { Width = -1, AlignY = .5f, FontSize = FontSize }, string.IsNullOrEmpty(label) ? HexText(color) : label)
            .Part("colorPicker.buttonText");
        tree.Add(new(Id(234), Kind.Spacer, Id(231)) { Width = 2 });
    }

    /// <summary>Adds the open popover under <paramref name="overlay"/>, a Stack covering the canvas or screen, placed
    /// under the button. Adds nothing while it is closed.</summary>
    public void BuildPopup(WidgetTree tree, ulong overlay)
    {
        int start = tree.Count;
        BuildPopupCore(tree, overlay);
        tree.ApplyStyles(start, styles);
        tree.ApplyState(start, enabled, readOnly);
    }

    private void BuildPopupCore(WidgetTree tree, ulong overlay)
    {
        this.overlay = overlay;
        if (open) Add(tree, overlay, true);
    }

    private void Add(WidgetTree tree, ulong parent, bool popup)
    {
        ArgumentNullException.ThrowIfNull(tree);
        float inner = Width - 2 * Padding, w = inner - 2 * k_Inset;
        uint color = Color, opaque = color | 255;
        tree.Add(new(Root, Kind.Column, parent)
        {
            Width = Width, Height = -1, Padding = Padding, Gap = Gap, Background = Background, Radius = Radius, Foreground = TextColor,
            BorderWidth = popup ? 1 : -1, BorderColor = BorderColor,
            ShadowColor = popup ? ShadowColor : 0, ShadowBlur = 24, ShadowY = 8,
            Options = popup ? Options.Popover : Options.None, X = popup ? popupX : 0, Y = popup ? popupY : 0, ZIndex = popup ? 3000 : 0
        }).Part(popup ? "colorPicker colorPicker.popup" : "colorPicker");

        // White to the pure hue from left to right, darkened toward black from top to bottom: HSV's field.
        float knob = 22;
        tree.Add(new(Field, Kind.Stack, Root) { Height = FieldHeight + 2 * k_Inset - 8, Options = Options.PointerEvents },
            "", UiStrings.Get("colorPicker.field"));
        tree.Add(new(FieldBox, Kind.Stack, Field)
        {
            X = k_Inset, Y = k_Inset - 4, Width = w, Height = FieldHeight, Radius = 10, Background = 0xffffffff,
            BackgroundEnd = FromHsv(hue, 1, 1, 255), Options = Options.ClipChildren | Options.ExcludeSemantics
        }).Part("colorPicker.field");
        tree.Add(new(Id(3), Kind.Box, FieldBox) { Background = 0x00000001, BackgroundEnd = 0x000000ff, GradientAngle = 90 });
        tree.Add(new(Id(4), Kind.Box, Field)
        {
            X = k_Inset + saturation * w - knob / 2, Y = k_Inset - 4 + (1 - brightness) * FieldHeight - knob / 2, Width = knob, Height = knob,
            Radius = knob / 2, Background = opaque, BorderWidth = 3, BorderColor = 0xffffffff, ShadowColor = 0x00000090, ShadowBlur = 6,
            Options = Options.ExcludeSemantics
        }).Part("colorPicker.knob");

        float barKnob = BarHeight + 8;
        tree.Add(new(HueBar, Kind.Stack, Root) { Height = barKnob, Options = Options.PointerEvents }, "", UiStrings.Format("colorPicker.hue", MathF.Round(hue)));
        tree.Add(new(HueTrack, Kind.Row, HueBar)
        {
            X = k_Inset, Y = 4, Width = w, Height = BarHeight, Radius = BarHeight / 2, Options = Options.ClipChildren | Options.ExcludeSemantics
        }).Part("colorPicker.track");
        for (int i = 0; i < 6; ++i)
            tree.Add(new(Id(7 + i), Kind.Box, HueTrack)
            {
                Background = FromHsv(i * 60, 1, 1, 255), BackgroundEnd = FromHsv((i + 1) * 60 % 360, 1, 1, 255)
            });
        tree.Add(new(Id(13), Kind.Box, HueBar)
        {
            X = k_Inset + hue / 360 * w - barKnob / 2, Width = barKnob, Height = barKnob, Radius = barKnob / 2,
            Background = FromHsv(hue, 1, 1, 255), BorderWidth = 3, BorderColor = 0xffffffff, ShadowColor = 0x00000090, ShadowBlur = 6,
            Options = Options.ExcludeSemantics
        }).Part("colorPicker.knob");

        if (ShowAlpha)
        {
            tree.Add(new(AlphaBar, Kind.Stack, Root) { Height = barKnob, Options = Options.PointerEvents }, "", UiStrings.Format("colorPicker.opacity", alpha * 100 / 255));
            tree.Add(new(AlphaTrack, Kind.Stack, AlphaBar)
            {
                X = k_Inset, Y = 4, Width = w, Height = BarHeight, Radius = BarHeight / 2, Background = 0xf2f4f8ff,
                Options = Options.ClipChildren | Options.ExcludeSemantics
            }).Part("colorPicker.track");
            // A checkerboard behind the fade, so transparency reads as such.
            int columns = Math.Clamp((int)MathF.Round(w / (BarHeight / 2)), 1, k_MaxChecks);
            tree.Add(new(Id(16), Kind.Grid, AlphaTrack) { Columns = (uint)columns, RowHeight = BarHeight / 2 });
            for (int i = 0; i < columns * 2; ++i)
                tree.Add(new(Id(20 + i), Kind.Box, Id(16)) { Background = (i / columns + i % columns) % 2 == 0 ? 0xb8bec9ffu : 0x00000001u });
            tree.Add(new(Id(17), Kind.Box, AlphaTrack) { Background = opaque & 0xffffff01, BackgroundEnd = opaque });
            tree.Add(new(Id(18), Kind.Box, AlphaBar)
            {
                X = k_Inset + alpha / 255f * w - barKnob / 2, Width = barKnob, Height = barKnob, Radius = barKnob / 2, Background = opaque,
                BorderWidth = 3, BorderColor = 0xffffffff, ShadowColor = 0x00000090, ShadowBlur = 6, Options = Options.ExcludeSemantics
            }).Part("colorPicker.knob");
        }

        if (ShowHex)
        {
            tree.Add(new(Id(100), Kind.Row, Root) { Height = 44, Gap = 10 });
            tree.Add(new(Id(101), Kind.Box, Id(100))
            {
                Width = 44, Radius = 10, Background = color == 0 ? 0x00000001 : color, BorderWidth = 1.5f, BorderColor = 0xffffff30
            }, "", UiStrings.Get("colorPicker.chosen")).Part("colorPicker.preview");
            tree.Add(new(Hex, Kind.TextField, Id(100)) { FontSize = FontSize, MaxLength = 9, Radius = 10 }, HexText(color), UiStrings.Get("colorPicker.hex"), "#RRGGBB")
                .Part("colorPicker.hex");
        }

        if (ShowSwatches && Swatches.Count > 0)
        {
            tree.Add(new(Id(110), Kind.Wrap, Root) { Height = -1, Gap = 8 });
            for (int i = 0; i < Math.Min(Swatches.Count, k_MaxSwatches); ++i)
            {
                uint swatch = Swatches[i];
                tree.Add(new(Swatch(i), Kind.Button, Id(110))
                {
                    Width = SwatchSize, Height = SwatchSize, Radius = SwatchSize / 2, Padding = 0, Background = swatch,
                    BorderWidth = swatch == color ? 3 : 1, BorderColor = swatch == color ? 0xffffffff : 0xffffff26
                }, "", HexText(swatch)).Part(swatch == color ? "colorPicker.swatch colorPicker.swatch.chosen" : "colorPicker.swatch");
            }
        }
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Type != EventType.Cancel && e.Id >= first && e.Id < first + 256) return true;
        int part = e.Id == Field ? 0 : e.Id == HueBar ? 1 : e.Id == AlphaBar ? 2 : -1;
        switch (e.Type)
        {
            case EventType.PointerDown when part >= 0:
                dragging = part;
                Pick(canvas, part, e.X, e.Y);
                return true;
            case EventType.PointerMove when part >= 0 && dragging == part:
                Pick(canvas, part, e.X, e.Y);
                return true;
            case EventType.PointerUp when part >= 0:
                if (dragging == part) ColorCommitted?.Invoke(Color);
                dragging = -1;
                return true;
            case EventType.Submitted or EventType.Blur when e.Id == Hex:
                if (TryParseHex(canvas.GetText(Hex), out uint parsed) && parsed != Color) Set(parsed, true);
                else Changed?.Invoke();
                return true;
            case EventType.Click when e.Id >= Swatch(0) && e.Id < Swatch(Math.Min(Swatches.Count, k_MaxSwatches)):
                Set(Swatches[(int)(e.Id - Swatch(0))], true);
                return true;
            case EventType.Click when e.Id == Button:
                if (open) { Close(); return true; }
                if (canvas.TryGetBounds(Button, out var button))
                {
                    canvas.TryGetBounds(overlay, out var area);
                    popupX = Math.Clamp(button.X - area.X, 0, Math.Max(0, area.Width - Width));
                    popupY = button.Y + button.Height + 8 - area.Y;
                    // Above the button when it does not fit below.
                    float height = EstimatedHeight();
                    if (area.Height > 0 && popupY + height > area.Height && button.Y - area.Y - 8 - height >= 0)
                        popupY = button.Y - area.Y - 8 - height;
                }
                Open();
                return true;
            case EventType.Cancel when e.Id == Root:
                Close();
                return true;
            default:
                return e.Id >= first && e.Id <= Id(255);
        }
    }

    private float EstimatedHeight()
    {
        float height = 2 * Padding + FieldHeight + 2 * k_Inset - 8 + Gap + BarHeight + 8;
        if (ShowAlpha) height += Gap + BarHeight + 8;
        if (ShowHex) height += Gap + 44;
        if (ShowSwatches && Swatches.Count > 0)
        {
            int perLine = Math.Max(1, (int)((Width - 2 * Padding + 8) / (SwatchSize + 8)));
            height += Gap + (Swatches.Count + perLine - 1) / perLine * (SwatchSize + 8) - 8;
        }
        return height;
    }

    private void Pick(WidgetCanvas canvas, int part, float x, float y)
    {
        if (!canvas.TryGetBounds(part == 0 ? FieldBox : part == 1 ? HueTrack : AlphaTrack, out var box) || box.Width <= 0) return;
        float u = Math.Clamp((x - box.X) / box.Width, 0, 1);
        if (part == 0)
        {
            saturation = u;
            brightness = box.Height > 0 ? 1 - Math.Clamp((y - box.Y) / box.Height, 0, 1) : brightness;
        }
        else if (part == 1) hue = u * 360;
        else alpha = (uint)MathF.Round(u * 255);
        ColorChanged?.Invoke(Color);
        Changed?.Invoke();
    }

    private void Set(uint color, bool commit)
    {
        Color = color;
        ColorChanged?.Invoke(color);
        if (commit) ColorCommitted?.Invoke(color);
    }

    /// <summary>"#RRGGBB", or "#RRGGBBAA" when the color is not opaque.</summary>
    public static string HexText(uint color) =>
        (color & 255) == 255 ? $"#{color >> 8:X6}" : $"#{color:X8}";

    /// <summary>Reads "#RGB", "#RRGGBB" or "#RRGGBBAA", with or without the "#".</summary>
    public static bool TryParseHex(string? text, out uint color)
    {
        color = 0;
        if (text is null) return false;
        var hex = text.Trim().TrimStart('#');
        if (hex.Length == 3) hex = string.Concat(hex[0], hex[0], hex[1], hex[1], hex[2], hex[2]);
        if (hex.Length is not (6 or 8) || !uint.TryParse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint value)) return false;
        color = hex.Length == 6 ? value << 8 | 255 : value;
        return true;
    }

    /// <summary>Hue in degrees, saturation and value from 0 to 1, alpha from 0 to 255.</summary>
    public static uint FromHsv(float hue, float saturation, float value, uint alpha = 255)
    {
        float h = (hue % 360 + 360) % 360 / 60, c = value * saturation, x = c * (1 - MathF.Abs(h % 2 - 1)), m = value - c;
        var (r, g, b) = (int)h switch
        {
            0 => (c, x, 0f), 1 => (x, c, 0f), 2 => (0f, c, x), 3 => (0f, x, c), 4 => (x, 0f, c), _ => (c, 0f, x)
        };
        static uint Byte(float channel) => (uint)Math.Clamp(MathF.Round(channel * 255), 0, 255);
        return Byte(r + m) << 24 | Byte(g + m) << 16 | Byte(b + m) << 8 | Math.Min(alpha, 255);
    }

    public static (float Hue, float Saturation, float Value) ToHsv(uint color)
    {
        float r = (color >> 24 & 255) / 255f, g = (color >> 16 & 255) / 255f, b = (color >> 8 & 255) / 255f;
        float max = MathF.Max(r, MathF.Max(g, b)), min = MathF.Min(r, MathF.Min(g, b)), d = max - min;
        float h = d == 0 ? 0 : max == r ? 60 * ((g - b) / d % 6) : max == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
        return ((h + 360) % 360, max == 0 ? 0 : d / max, max);
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Panel;
        FieldColor = p.Surface;
        TextColor = p.Text;
        BorderColor = p.Border;
        Changed?.Invoke();
    }
}
