using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>
/// A reusable look for widgets, like a CSS class: every property left null keeps the widget's own value. Styles can
/// build on another (<see cref="BasedOn"/>), so "button.primary" can start from "button".
/// </summary>
public sealed class Style
{
    public Style? BasedOn { get; set; }
    public uint? Background, BackgroundEnd, Foreground, ForegroundEnd, Accent, BorderColor, BorderColorEnd, ShadowColor, CaretColor, TextOutlineColor;
    public float? TextOutline, GradientAngle, Radius, BorderWidth, BorderDash, Padding, Gap, FontSize, ShadowBlur, ShadowX, ShadowY;
    public float? Width, Height, MinWidth, MaxWidth, MinHeight, MaxHeight, BackdropBlur, Refraction, Duration;
    public float? RadiusTopLeft, RadiusTopRight, RadiusBottomRight, RadiusBottomLeft;
    public FontStyle? FontStyle;
    public TextAlign? Align;
    public TextOverflow? Overflow;
    public ulong? Font;
    public Options? Options;

    // Fills the widget's unset fields (zero) with this style's values, after the style it is based on.
    internal void FillUnset(ref Widget w, int depth = 0)
    {
        if (depth > 16) throw new InvalidOperationException("Styles are based on each other in a loop.");
        static void Set<T>(ref T field, T? value) where T : struct, IEquatable<T>
        {
            if (value is { } v && field.Equals(default)) field = v;
        }
        Set(ref w.Background, Background); Set(ref w.BackgroundEnd, BackgroundEnd); Set(ref w.Foreground, Foreground);
        Set(ref w.ForegroundEnd, ForegroundEnd); Set(ref w.TextOutline, TextOutline); Set(ref w.TextOutlineColor, TextOutlineColor); Set(ref w.Accent, Accent); Set(ref w.BorderColor, BorderColor);
        Set(ref w.BorderColorEnd, BorderColorEnd); Set(ref w.ShadowColor, ShadowColor); Set(ref w.CaretColor, CaretColor);
        Set(ref w.GradientAngle, GradientAngle); Set(ref w.Radius, Radius); Set(ref w.BorderWidth, BorderWidth); Set(ref w.BorderDash, BorderDash);
        Set(ref w.Padding, Padding); Set(ref w.Gap, Gap); Set(ref w.FontSize, FontSize); Set(ref w.ShadowBlur, ShadowBlur);
        Set(ref w.ShadowX, ShadowX); Set(ref w.ShadowY, ShadowY); Set(ref w.Width, Width); Set(ref w.Height, Height);
        Set(ref w.MinWidth, MinWidth); Set(ref w.MaxWidth, MaxWidth); Set(ref w.MinHeight, MinHeight); Set(ref w.MaxHeight, MaxHeight);
        Set(ref w.BackdropBlur, BackdropBlur); Set(ref w.Refraction, Refraction); Set(ref w.Duration, Duration);
        Set(ref w.RadiusTopLeft, RadiusTopLeft); Set(ref w.RadiusTopRight, RadiusTopRight);
        Set(ref w.RadiusBottomRight, RadiusBottomRight); Set(ref w.RadiusBottomLeft, RadiusBottomLeft);
        if (FontStyle is { } style && w.Style == default) w.Style = style;
        if (Align is { } align && w.Align == default) w.Align = align;
        if (Overflow is { } overflow && w.Overflow == default) w.Overflow = overflow;
        if (Font is { } font && w.Font == 0) w.Font = font;
        // Option flags add up instead of filling.
        if (Options is { } options) w.Options |= options;
        BasedOn?.FillUnset(ref w, depth + 1);
    }

    // Writes every value this style sets over the widget's, after the style it is based on: a ready-made control's
    // parts already carry their own look, which a sheet replaces rather than fills.
    internal void Override(ref Widget w, int depth = 0)
    {
        if (depth > 16) throw new InvalidOperationException("Styles are based on each other in a loop.");
        BasedOn?.Override(ref w, depth + 1);
        static void Set<T>(ref T field, T? value) where T : struct
        {
            if (value is { } v) field = v;
        }
        Set(ref w.Background, Background); Set(ref w.BackgroundEnd, BackgroundEnd); Set(ref w.Foreground, Foreground);
        Set(ref w.ForegroundEnd, ForegroundEnd); Set(ref w.TextOutline, TextOutline); Set(ref w.TextOutlineColor, TextOutlineColor); Set(ref w.Accent, Accent); Set(ref w.BorderColor, BorderColor);
        Set(ref w.BorderColorEnd, BorderColorEnd); Set(ref w.ShadowColor, ShadowColor); Set(ref w.CaretColor, CaretColor);
        Set(ref w.GradientAngle, GradientAngle); Set(ref w.Radius, Radius); Set(ref w.BorderWidth, BorderWidth); Set(ref w.BorderDash, BorderDash);
        Set(ref w.Padding, Padding); Set(ref w.Gap, Gap); Set(ref w.FontSize, FontSize); Set(ref w.ShadowBlur, ShadowBlur);
        Set(ref w.ShadowX, ShadowX); Set(ref w.ShadowY, ShadowY); Set(ref w.Width, Width); Set(ref w.Height, Height);
        Set(ref w.MinWidth, MinWidth); Set(ref w.MaxWidth, MaxWidth); Set(ref w.MinHeight, MinHeight); Set(ref w.MaxHeight, MaxHeight);
        Set(ref w.BackdropBlur, BackdropBlur); Set(ref w.Refraction, Refraction); Set(ref w.Duration, Duration);
        Set(ref w.RadiusTopLeft, RadiusTopLeft); Set(ref w.RadiusTopRight, RadiusTopRight);
        Set(ref w.RadiusBottomRight, RadiusBottomRight); Set(ref w.RadiusBottomLeft, RadiusBottomLeft);
        Set(ref w.Style, FontStyle); Set(ref w.Align, Align); Set(ref w.Overflow, Overflow); Set(ref w.Font, Font);
        if (Options is { } options) w.Options |= options;
    }
}

/// <summary>
/// Named styles and per-kind defaults, applied to widgets as they are added: <c>tree.Add(sheet.Apply(new(id,
/// Kind.Button, parent), "primary large"), "Save")</c>. Classes apply first to last, then the defaults for the widget's
/// kind; each fills only what is still unset, so values written on the widget itself win, then earlier classes.
/// <see cref="Default(UiPalette)"/> gives a sheet of common classes for a palette; rebuild after switching palettes.
/// </summary>
public sealed class StyleSheet
{
    private readonly Dictionary<string, Style> classes = new(StringComparer.Ordinal);
    private readonly Dictionary<Kind, Style> kinds = [];

    /// <summary>Defines or replaces class <paramref name="name"/>.</summary>
    public StyleSheet Define(string name, Style style)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(name);
        ArgumentNullException.ThrowIfNull(style);
        if (name.Contains(' ')) throw new ArgumentException("Class names have no spaces.", nameof(name));
        classes[name] = style;
        return this;
    }

    /// <summary>Defaults for every widget of <paramref name="kind"/>.</summary>
    public StyleSheet ForKind(Kind kind, Style style)
    {
        ArgumentNullException.ThrowIfNull(style);
        kinds[kind] = style;
        return this;
    }

    public Style? this[string name] => classes.TryGetValue(name, out var style) ? style : null;

    // Restyles the parts a ready-made control tagged (WidgetTree.Part): each space-separated class the sheet defines
    // writes over the part, first to last; classes it lacks are skipped, since a sheet restyles only what it names.
    internal void OverrideParts(ref Widget widget, string parts)
    {
        var lookup = classes.GetAlternateLookup<ReadOnlySpan<char>>();
        foreach (var range in parts.AsSpan().Split(' '))
        {
            var name = parts.AsSpan(range);
            if (name.Length > 0 && lookup.TryGetValue(name, out var style)) style.Override(ref widget);
        }
    }
    public bool Contains(string name) => classes.ContainsKey(name);

    /// <summary>The widget with the space-separated <paramref name="classNames"/> and its kind's defaults filled in.
    /// Unknown class names throw, so typos show up at once.</summary>
    public Widget Apply(Widget widget, string classNames = "")
    {
        foreach (var name in (classNames ?? "").Split(' ', StringSplitOptions.RemoveEmptyEntries))
        {
            if (!classes.TryGetValue(name, out var style)) throw new KeyNotFoundException($"No style class '{name}'.");
            style.FillUnset(ref widget);
        }
        if (kinds.TryGetValue(widget.Type, out var byKind)) byKind.FillUnset(ref widget);
        return widget;
    }

    /// <summary>Common classes in the palette's colours: card, panel, title, subtitle, muted, primary, secondary,
    /// danger, ghost, pill, chip, field and glass, plus defaults for buttons and text fields.</summary>
    public static StyleSheet Default(UiPalette palette)
    {
        ArgumentNullException.ThrowIfNull(palette);
        var p = palette;
        var button = new Style { Radius = 12, Padding = 14, FontSize = 18, BorderWidth = -1 };
        return new StyleSheet()
            .Define("card", new Style { Background = p.Panel, Radius = 18, Padding = 20, Gap = 12, BorderWidth = 1, BorderColor = p.Border })
            .Define("panel", new Style { Background = p.Panel, Radius = 12, Padding = 14, Gap = 8 })
            .Define("title", new Style { FontSize = 26, FontStyle = UI.Widgets.FontStyle.Bold, Foreground = p.Text, Height = -1, Align = TextAlign.Left })
            .Define("subtitle", new Style { FontSize = 20, FontStyle = UI.Widgets.FontStyle.Bold, Foreground = p.Text, Height = -1, Align = TextAlign.Left })
            .Define("muted", new Style { Foreground = p.MutedText, FontSize = 16 })
            .Define("primary", new Style { BasedOn = button, Background = p.Accent, Foreground = p.OnAccent, FontStyle = UI.Widgets.FontStyle.Bold })
            .Define("secondary", new Style { BasedOn = button, Background = p.Surface, Foreground = p.Text })
            .Define("danger", new Style { BasedOn = button, Background = 0xe25c5cff, Foreground = 0xffffffff, FontStyle = UI.Widgets.FontStyle.Bold })
            .Define("ghost", new Style { BasedOn = button, Background = 0x00000001, Foreground = p.Text, BorderWidth = 1.5f, BorderColor = p.Border })
            .Define("pill", new Style { Radius = 999 })
            .Define("chip", new Style { Background = p.Surface, Foreground = p.Text, Radius = 999, Padding = 10, FontSize = 15, Height = 32, Width = -1 })
            .Define("field", new Style { Background = p.IsDark ? 0x131a26ffu : 0xffffffffu, Radius = 10, BorderWidth = 1, BorderColor = p.Border, Height = 48 })
            .Define("glass", new Style { Background = p.IsDark ? 0xffffff14u : 0xffffff66u, BackdropBlur = 18, Refraction = 14, Radius = 20, BorderWidth = 1, BorderColor = 0xffffff30 })
            .ForKind(Kind.Button, button)
            .ForKind(Kind.TextField, new Style { Radius = 10, Height = 48, FontSize = 18 });
    }
}

public static class StyleExtensions
{
    /// <summary>Adds <paramref name="widget"/> styled with <paramref name="classNames"/> from <paramref name="sheet"/>.</summary>
    public static WidgetTree Add(this WidgetTree tree, StyleSheet sheet, Widget widget, string classNames, ReadOnlySpan<char> label = default,
        ReadOnlySpan<char> accessibleName = default, ReadOnlySpan<char> hint = default)
    {
        ArgumentNullException.ThrowIfNull(tree);
        ArgumentNullException.ThrowIfNull(sheet);
        return tree.Add(sheet.Apply(widget, classNames), label, accessibleName, hint);
    }
}
