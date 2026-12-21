using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

public static class WidgetDecor
{
    /// <summary>A small pill with a count or a word at the top-right corner of <paramref name="parent"/>, like unread
    /// messages on an icon; empty text draws a plain dot. Counts over <paramref name="limit"/> show as "99+". The badge
    /// sits inside the parent, so leave a little room there.</summary>
    public static WidgetTree Badge(this WidgetTree tree, ulong id, ulong parent, string text, uint color = 0xe25c5cff,
        uint textColor = 0xffffffff, float size = 22, int limit = 99)
    {
        ArgumentNullException.ThrowIfNull(tree);
        text ??= "";
        if (int.TryParse(text, out int count) && count > limit) text = $"{limit}+";
        bool dot = text.Length == 0;
        float height = dot ? size * .5f : size;
        int start = tree.Count;
        tree.Add(new(id, Kind.Text, parent)
        {
            Width = dot ? height : -1, MinWidth = height, Height = height, AlignX = 1, AlignY = 0, Padding = dot ? 0 : size * .28f,
            Radius = height / 2, FontSize = size * .62f, Style = FontStyle.Bold, Background = color, Foreground = textColor,
            BorderWidth = 2, BorderColor = 0x0f141cff, ZIndex = 20
        }, text, dot ? UiStrings.Get("common.new") : text).Part(dot ? "badge badge.dot" : "badge");
        // A lone badge has no control of its own: it takes the tree's sheet.
        tree.ApplyStyles(start, null);
        return tree;
    }
}

/// <summary>
/// Gray placeholder shapes with a light that sweeps across them while content loads, standing in for text lines,
/// pictures and cards. Add each shape with Add, call Update every frame so new shapes start shimmering, and replace
/// them with the real content once it is there. It uses the widget keys from <c>firstId</c> up to <c>firstId + 4095</c>.
/// </summary>
public sealed class Skeletons
{
    private const int k_Max = 1000;
    private readonly ulong first;
    private readonly HashSet<ulong> started = [];
    private readonly List<ulong> built = [];
    private int next;

    public Skeletons(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 4096) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
    }

    /// <summary>Restyles the placeholders (class "skeleton"); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get; set; }
    public uint Color { get; set; } = 0x233048ff;
    public uint ShineColor { get; set; } = 0xffffff1c;
    /// <summary>Seconds one sweep takes.</summary>
    public float Duration { get; set; } = 1.3f;

    /// <summary>Call before adding the frame's placeholders, so their keys stay the same from build to build.</summary>
    public void Begin()
    {
        next = 0;
        built.Clear();
    }

    /// <summary>Adds a placeholder with <paramref name="shape"/>'s size, place and corner radius under
    /// <paramref name="parent"/> and returns its key.</summary>
    public ulong Add(WidgetTree tree, ulong parent, Widget shape)
    {
        ArgumentNullException.ThrowIfNull(tree);
        if (next >= k_Max) throw new InvalidOperationException($"At most {k_Max} placeholders at a time.");
        ulong id = first + (ulong)next++ * 4;
        shape.Id = id;
        shape.Parent = parent;
        shape.Type = Kind.Stack;
        shape.Background = Color;
        shape.Options |= Options.ClipChildren | Options.ExcludeSemantics;
        if (shape.Radius == 0) shape.Radius = 8;
        int start = tree.Count;
        tree.Add(shape).Part("skeleton");
        // The shine is a band brightening toward its middle, swept from left to right outside the shape.
        tree.Add(new(id + 1, Kind.Row, id) { Width = 160, X = -160 });
        tree.Add(new(id + 2, Kind.Box, id + 1) { Background = ShineColor & 0xffffff01, BackgroundEnd = ShineColor });
        tree.Add(new(id + 3, Kind.Box, id + 1) { Background = ShineColor, BackgroundEnd = ShineColor & 0xffffff01 });
        tree.ApplyStyles(start, Styles);
        built.Add(id);
        return id;
    }

    /// <summary>A few text-like lines under <paramref name="parent"/>, the last one shorter.</summary>
    public void AddLines(WidgetTree tree, ulong parent, int lines, float lineHeight = 16, float gap = 10)
    {
        ArgumentNullException.ThrowIfNull(tree);
        for (int i = 0; i < lines; ++i)
            Add(tree, parent, new Widget(0, Kind.Box) { Height = lineHeight, WidthPercent = i == lines - 1 && lines > 1 ? 60 : 100, Radius = lineHeight / 2, Y = i * (lineHeight + gap) });
    }

    public void Apply(UiPalette palette)
    {
        ArgumentNullException.ThrowIfNull(palette);
        Color = palette.Surface;
        ShineColor = palette.IsDark ? 0xffffff1cu : 0xffffffaau;
    }

    /// <summary>Starts the sweep on placeholders that appeared since the last call.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        started.IntersectWith(built);
        foreach (ulong id in built)
        {
            if (started.Contains(id) || !canvas.TryGetBounds(id, out var box)) continue;
            started.Add(id);
            canvas.Animate(id + 1, new WidgetAnimation
            {
                To = new WidgetPose { X = box.Width + 160 }, Duration = Duration, Easing = Curve.Linear, Cycles = 0,
                Channels = AnimationChannels.X
            });
        }
    }
}

/// <summary>Colors for the ready-made controls and the canvas theme, light or dark.</summary>
public sealed record UiPalette
{
    /// <summary>Screens and pages.</summary>
    public uint Background { get; init; }
    /// <summary>Panels, cards, sheets and popovers.</summary>
    public uint Panel { get; init; }
    /// <summary>Fields, buttons and tracks.</summary>
    public uint Surface { get; init; }
    public uint Text { get; init; }
    public uint MutedText { get; init; }
    public uint Accent { get; init; }
    /// <summary>Text and marks drawn on the accent color.</summary>
    public uint OnAccent { get; init; }
    public uint Border { get; init; }
    /// <summary>Hairlines between rows and grid lines.</summary>
    public uint Line { get; init; }
    public bool IsDark { get; init; }

    public static UiPalette Dark { get; } = new()
    {
        Background = 0x10161fff, Panel = 0x1a2232ff, Surface = 0x233048ff, Text = 0xeef2f8ff, MutedText = 0x8e9bb0ff,
        Accent = 0x45c8aeff, OnAccent = 0x0f141cff, Border = 0x3a4a66ff, Line = 0xffffff14, IsDark = true
    };

    public static UiPalette Light { get; } = new()
    {
        Background = 0xf4f6faff, Panel = 0xffffffff, Surface = 0xe9edf3ff, Text = 0x1b2330ff, MutedText = 0x5f6b7dff,
        Accent = 0x16967cff, OnAccent = 0xffffffff, Border = 0xc9d1dcff, Line = 0x0000001a, IsDark = false
    };

    /// <summary>Dark or Light as the device is set; Dark when it does not say.</summary>
    public static UiPalette System => SystemTheme.PrefersDark ?? true ? Dark : Light;

    /// <summary>The canvas theme for the native controls (buttons, fields, toggles...).</summary>
    public Theme ToTheme(Theme theme = default)
    {
        if (theme.Surface == 0) theme = new Theme();
        theme.Surface = Surface;
        theme.Foreground = Text;
        theme.Accent = Accent;
        theme.Border = Border;
        theme.Hover = IsDark ? 0x2e3e5affu : 0xdfe5eeffu;
        theme.Pressed = IsDark ? 0x141b26ffu : 0xcbd3dfffu;
        theme.Link = IsDark ? 0x6cb4ffffu : 0x1f6fd1ffu;
        theme.Scrim = IsDark ? 0x0000008cu : 0x0000005au;
        theme.Scrollbar = (MutedText & ~255u) | (IsDark ? 0x80u : 0x99u);
        theme.ScrollbarHover = (Text & ~255u) | (IsDark ? 0x99u : 0x80u);
        return theme;
    }
}

/// <summary>The light or dark setting of the device.</summary>
public static class SystemTheme
{
    /// <summary>True when the device is set to dark, false for light, null when it does not say.</summary>
    public static bool? PrefersDark
    {
        get
        {
            try
            {
                int value = Native.SystemTheme();
                return value < 0 ? null : value == 1;
            }
            catch (DllNotFoundException) { return null; }
            catch (EntryPointNotFoundException) { return null; }
        }
    }
}
