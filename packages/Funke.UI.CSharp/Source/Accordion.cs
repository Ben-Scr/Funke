using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>One collapsible section of an <see cref="Accordion"/>.</summary>
public sealed class AccordionSection
{
    public AccordionSection(string title, ContentBuilder content, bool expanded = false)
    {
        Title = title ?? "";
        Content = content ?? throw new ArgumentNullException(nameof(content));
        Expanded = expanded;
    }

    public string Title { get; set; }
    /// <summary>A second, muted line under the title; empty shows none.</summary>
    public string Subtitle { get; set; } = "";
    /// <summary>Adds the section's body under the given widget, a Column.</summary>
    public ContentBuilder Content { get; set; }
    public bool Expanded { get; set; }
    public bool Enabled { get; set; } = true;
}

/// <summary>
/// Collapsible sections, as in settings pages and FAQs: each has a header that opens and closes its content, with a
/// turning arrow, and sections below slide when one opens. With <see cref="SingleOpen"/> opening one closes the others.
/// Build it with Build, pass every event to HandleEvent and rebuild when Changed fires; call Update each frame so the
/// arrows turn. It uses the widget keys from <c>firstId</c> up to <c>firstId + 4095</c>, and section contents may use
/// the keys <c>Section(i) + 16</c> up to <c>Section(i) + 55</c> of their own.
/// </summary>
public sealed class Accordion
{
    private const int k_Max = 63;
    private readonly ulong first;
    private readonly Dictionary<int, float> turned = [];

    public Accordion(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 4096) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((Accordion)x).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Sections cannot be opened or closed by the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>A section was opened (true) or closed (false) by the user: its index.</summary>
    public event Action<int, bool>? Toggled;

    public List<AccordionSection> Sections { get; } = [];
    /// <summary>Opening a section closes the others.</summary>
    public bool SingleOpen { get; set; }
    /// <summary>Space between sections; zero joins them into one card with lines between.</summary>
    public float Gap { get; set; } = 0;

    public float HeaderHeight { get; set; } = 60;
    public float FontSize { get; set; } = 20;
    public float Padding { get; set; } = 18;
    public float Radius { get; set; } = 16;
    public uint Background { get; set; } = 0x1a2232ff;
    /// <summary>The open sections' content; zero (the default) shows the section's own background, so the content reads
    /// as part of its card and the border runs around both.</summary>
    public uint ContentBackground { get; set; }
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint BorderColor { get; set; } = 0x3a4a66ff;
    public uint LineColor { get; set; } = 0xffffff14;

    public ulong Root => first;
    private ulong Item(int i) => first + 64 + (ulong)i * 64;
    /// <summary>The header button of section <paramref name="i"/>.</summary>
    public ulong Header(int i) => Item(i) + 1;
    private ulong Arrow(int i) => Item(i) + 4;
    /// <summary>The Column the content of section <paramref name="i"/> is built in.</summary>
    public ulong Section(int i) => Item(i) + 8;

    public void Build(WidgetTree tree, ulong parent)
    {
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
        // Read-only is the container's alone: the controls inside are the app's.
        tree.ApplyState(start, enabled, false);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        bool joined = Gap <= 0;
        tree.Add(new(Root, Kind.Column, parent)
        {
            Height = -1, Gap = Gap, Radius = joined ? Radius : 0, Background = joined ? Background : 0,
            BorderWidth = joined ? 1 : 0, BorderColor = BorderColor, Options = joined ? Options.ClipChildren : 0
        }).Part(joined ? "accordion accordion.joined" : "accordion");
        int count = Math.Min(Sections.Count, k_Max);
        for (int i = 0; i < count; ++i)
        {
            var section = Sections[i];
            ulong item = Item(i);
            tree.Add(new(item, Kind.Column, Root)
            {
                Height = -1, Background = joined ? 0 : Background, Radius = joined ? 0 : Radius, BorderWidth = joined ? 0 : 1,
                BorderColor = BorderColor, Options = (joined ? 0 : Options.ClipChildren) | Options.Animated
            }).Part(joined ? "accordion.section accordion.section.joined" : "accordion.section");
            if (joined && i > 0) tree.Add(new(item + 2, Kind.Box, item) { Height = 1, Background = LineColor }).Part("accordion.line");
            bool subtitle = section.Subtitle.Length > 0;
            tree.Add(new(Header(i), Kind.Button, item)
            {
                Height = subtitle ? HeaderHeight + FontSize * .7f : HeaderHeight, Padding = 0, Radius = joined ? -1 : Radius,
                Background = 0x00000001, BorderWidth = -1, Options = section.Enabled ? 0 : Options.Disabled
            }, "", UiStrings.Format(section.Expanded ? "common.expanded" : "common.collapsed", section.Title))
                .Part(section.Expanded ? "accordion.header accordion.header.expanded" : "accordion.header");
            tree.Add(new(item + 3, Kind.Column, Header(i))
            {
                X = Padding, Width = 0, Height = -1, AlignY = .5f, Gap = 2, Padding = 0, Options = Options.ExcludeSemantics
            });
            tree.Add(new(item + 5, Kind.Text, item + 3)
            {
                Height = -1, FontSize = FontSize, Foreground = section.Enabled ? TextColor : MutedTextColor, Align = TextAlign.Left,
                Overflow = TextOverflow.Ellipsis, Style = FontStyle.Bold
            }, section.Title).Part("accordion.title");
            if (subtitle)
                tree.Add(new(item + 6, Kind.Text, item + 3)
                {
                    Height = -1, FontSize = FontSize * .75f, Foreground = MutedTextColor, Align = TextAlign.Left, Overflow = TextOverflow.Ellipsis
                }, section.Subtitle).Part("accordion.subtitle");
            // A chevron pointing right that turns down while open.
            tree.Add(new(Arrow(i), Kind.Path, Header(i))
            {
                Width = 14, Height = 14, AlignX = 1, AlignY = .5f, X = -Padding, Fit = ImageFit.Contain, BorderWidth = 2.2f,
                BorderColor = section.Expanded ? AccentColor : MutedTextColor, Options = Options.ExcludeSemantics
            }, "M0 0M14 14M4 1L10 7L4 13").Part(section.Expanded ? "accordion.arrow accordion.arrow.expanded" : "accordion.arrow");
            if (!section.Expanded) continue;
            tree.Add(new(Section(i), Kind.Column, item)
            {
                Height = -1, Padding = Padding, Gap = 10, Background = ContentBackground, Options = Options.Animated
            }).Part("accordion.content");
            section.Content(tree, Section(i));
        }
    }

    /// <summary>Turns the arrows to their sections' state; call each frame or after building.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        int count = Math.Min(Sections.Count, k_Max);
        for (int i = 0; i < count; ++i)
        {
            float angle = Sections[i].Expanded ? 90 : 0;
            // An arrow that left the screen comes back unturned.
            if (!Ui.Exists(canvas, Arrow(i))) { turned.Remove(i); continue; }
            if (turned.TryGetValue(i, out float now) && now == angle) continue;
            bool first = !turned.ContainsKey(i);
            turned[i] = angle;
            canvas.Animate(Arrow(i), new WidgetAnimation
            {
                To = new WidgetPose { Rotation = angle }, Duration = first ? 0 : .2f, Easing = Curve.Smooth, Channels = AnimationChannels.Rotation
            });
        }
    }

    /// <summary>Opens or closes section <paramref name="index"/>.</summary>
    public void SetExpanded(int index, bool expanded)
    {
        if (index < 0 || index >= Sections.Count) return;
        if (expanded && SingleOpen)
            for (int j = 0; j < Sections.Count; ++j) Sections[j].Expanded = false;
        Sections[index].Expanded = expanded;
        Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        // Only the headers are the accordion's; events of the sections' contents stay with their owner.
        if (e.Id < Item(0) || e.Id >= first + 4096) return false;
        int i = (int)((e.Id - Item(0)) / 64);
        if (e.Id != Header(i) || i >= Sections.Count) return false;
        if (e.Type != EventType.Click || readOnly) return true;
        bool open = !Sections[i].Expanded;
        SetExpanded(i, open);
        Toggled?.Invoke(i, open);
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Panel;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        AccentColor = p.Accent;
        BorderColor = p.Border;
        LineColor = p.Line;
        Changed?.Invoke();
    }
}
