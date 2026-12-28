using System;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A slider with two knobs that choose a range, such as a price filter from 20 to 80. A press on the track moves
/// the nearer knob there and the knob follows the finger; the knobs keep MinGap apart. Each knob is focusable, so
/// the keyboard and screen readers can step it. Build it inside a WidgetView's Build, pass every event to HandleEvent
/// and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 15</c>.
/// </summary>
public sealed class RangeSlider
{
    private readonly ulong first;
    private double low, high = 100;
    private int dragging = -1;

    public RangeSlider(ulong firstId, double low = 0, double high = 100)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 16) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((RangeSlider)x).Changed?.Invoke());
        Set(low, high, false);
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; dragging = -1; Changed?.Invoke(); } }
    /// <summary>The range is shown but cannot be changed by the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; dragging = -1; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>Fires on every change, also while a knob is dragged.</summary>
    public event Action<double, double>? RangeChanged;
    /// <summary>Fires when a knob is let go or stepped.</summary>
    public event Action<double, double>? RangeCommitted;

    private double min = 0, max = 100;
    public double Min
    {
        get => min;
        set
        {
            if (min == value) return;
            min = value;
            if (max < min) max = min;
            UpdateBounds();
        }
    }
    public double Max
    {
        get => max;
        set
        {
            if (max == value) return;
            max = value;
            if (min > max) min = max;
            UpdateBounds();
        }
    }

    private void UpdateBounds()
    {
        if (!Set(low, high, false)) Changed?.Invoke();
    }

    public double Step { get; set; } = 1;
    private double minGap;
    /// <summary>The smallest distance between the knobs.</summary>
    public double MinGap
    {
        get => minGap;
        set
        {
            if (minGap == value) return;
            minGap = value;
            UpdateBounds();
        }
    }
    public double Low { get => low; set => Set(value, high, false, 1); }
    public double High { get => high; set => Set(low, value, false, 0); }
    /// <summary>The screen-reader name, such as "Price".</summary>
    public string Name { get => name ?? UiStrings.Get("rangeSlider.name"); set => name = value; }
    private string? name;
    /// <summary>Writes a value for the knobs' names and the label; null shows the number.</summary>
    public Func<double, string>? Format { get; set; }
    /// <summary>Shows "low – high" above the track.</summary>
    public bool ShowLabel { get; set; } = true;

    public float Height { get; set; } = 48;
    public float TrackHeight { get; set; } = 6;
    public float KnobSize { get; set; } = 26;
    public float FontSize { get; set; } = 18;
    public uint TrackColor { get; set; } = 0x2c3a50ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint KnobColor { get; set; } = 0xffffffff;
    public uint TextColor { get; set; } = 0xeef2f8ff;

    private ulong Frame => first + 1;
    private ulong Knob(int which) => first + 6 + (ulong)which;

    public string Text(double value) => Format?.Invoke(value) ?? Ui.StepText(value, Step);

    private double Snap(double value)
    {
        value = Math.Clamp(value, Min, Max);
        return Step > 0 ? Math.Clamp(Min + Math.Round((value - Min) / Step) * Step, Min, Max) : value;
    }

    private bool Set(double lo, double hi, bool notify, int moving = -1)
    {
        lo = moving < 0 ? Math.Clamp(lo, Min, Max) : Snap(lo);
        hi = moving < 0 ? Math.Clamp(hi, Min, Max) : Snap(hi);
        double gap = Math.Max(0, Math.Min(MinGap, Max - Min));
        // The knob being moved stops at the other one; an end set from code wins and pushes the other.
        if (hi - lo < gap)
        {
            if (moving == 1) hi = Math.Min(Max, lo + gap);
            else lo = Math.Max(Min, hi - gap);
            if (hi - lo < gap) { if (moving == 1) lo = hi - gap; else hi = lo + gap; }
        }
        if (lo == low && hi == high) return false;
        low = lo;
        high = hi;
        if (notify) RangeChanged?.Invoke(low, high);
        Changed?.Invoke();
        return true;
    }

    private float Share(double value) => Max > Min ? (float)((value - Min) / (Max - Min)) : 0;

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
        float lo = Share(low), hi = Share(high);
        tree.Add(new(first, Kind.Column, parent) { Height = -1, Gap = 4 }, "", Name).Part("rangeSlider");
        if (ShowLabel)
            tree.Add(new(first + 2, Kind.Text, first) { Height = FontSize * 1.5f, FontSize = FontSize, Foreground = TextColor, Options = Options.ExcludeSemantics },
                $"{Text(low)}  –  {Text(high)}").Part("rangeSlider.label");
        tree.Add(new(Frame, Kind.Stack, first) { Height = Height, Options = Options.PointerEvents });
        // The rail runs between the knobs' centers at the ends, so a knob at 0 or 1 sits fully on the track.
        tree.Add(new(first + 3, Kind.Row, Frame) { Options = Options.ExcludeSemantics });
        tree.Add(new(first + 12, Kind.Spacer, first + 3) { Width = KnobSize / 2 });
        tree.Add(new(first + 4, Kind.Stack, first + 3) { Height = TrackHeight, AlignY = .5f, Radius = TrackHeight / 2, Background = TrackColor }).Part("rangeSlider.track");
        float span = Math.Max(0, hi - lo);
        tree.Add(new(first + 5, Kind.Box, first + 4)
        {
            WidthPercent = span * 100, AlignX = span >= 1 ? 0 : lo / (1 - span), Radius = TrackHeight / 2, Background = AccentColor
        }).Part("rangeSlider.fill");
        tree.Add(new(first + 13, Kind.Spacer, first + 3) { Width = KnobSize / 2 });
        for (int k = 0; k < 2; ++k)
        {
            float at = k == 0 ? lo : hi;
            tree.Add(new(Knob(k), Kind.Button, Frame)
            {
                Width = KnobSize, Height = KnobSize, AlignX = at, AlignY = .5f, Radius = KnobSize / 2, Padding = 0, Background = KnobColor,
                BorderWidth = dragging == k ? 4 : 2, BorderColor = AccentColor, ShadowColor = ThumbShadowColor, ShadowBlur = ThumbShadowBlur, ShadowY = ThumbShadowBlur * .25f,
                ZIndex = dragging == k ? 2 : 1
            }, "", UiStrings.Format(k == 0 ? "rangeSlider.minimum" : "rangeSlider.maximum", Name, Text(k == 0 ? low : high)))
                .Part(dragging == k ? "rangeSlider.knob rangeSlider.knob.dragging" : "rangeSlider.knob");
        }
    }

    private bool Move(WidgetCanvas canvas, float x, int which)
    {
        if (!canvas.TryGetBounds(Frame, out var frame) || frame.Width <= KnobSize) return false;
        double value = Min + Math.Clamp((x - frame.X - KnobSize / 2) / (frame.Width - KnobSize), 0, 1) * (Max - Min);
        return which == 0 ? Set(value, high, true, 0) : Set(low, value, true, 1);
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Id >= first && e.Id < first + 16) return true;
        if (e.Id < first || e.Id >= first + 16) return false;
        switch (e.Type)
        {
            case EventType.PointerDown when e.Id == Frame:
            {
                canvas.ClaimPointer(Frame);
                // The nearer knob takes the press; with both on one spot, the side the press is on decides,
                // and at an end of the track the knob that can still move.
                if (!canvas.TryGetBounds(Frame, out var frame)) return true;
                float at = (e.X - frame.X - KnobSize / 2) / Math.Max(1, frame.Width - KnobSize);
                float lo = Share(low), hi = Share(high);
                dragging = lo == hi ? (lo > 0 && (lo >= 1 || at < lo) ? 0 : 1) : Math.Abs(at - lo) < Math.Abs(at - hi) ? 0 : 1;
                Move(canvas, e.X, dragging);
                Changed?.Invoke();
                return true;
            }
            case EventType.PointerMove when e.Id == Frame && dragging >= 0:
                Move(canvas, e.X, dragging);
                return true;
            case EventType.PointerUp when e.Id == Frame && dragging >= 0:
                dragging = -1;
                RangeCommitted?.Invoke(low, high);
                Changed?.Invoke();
                return true;
            // A focused knob steps with Activate: forward, and back once it reaches the end.
            case EventType.Click when e.Id == Knob(0) || e.Id == Knob(1):
            {
                if (dragging >= 0) return true;
                int k = e.Id == Knob(0) ? 0 : 1;
                double step = Step > 0 ? Step : (Max - Min) / 20;
                bool moved = k == 0 ? Set(low + step, high, true, 0) : Set(low, high + step, true, 1);
                if (!moved) _ = k == 0 ? Set(Min, high, true, 0) : Set(low, low + Math.Max(MinGap, step), true, 1);
                RangeCommitted?.Invoke(low, high);
                return true;
            }
        }
        return true;
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    /// <summary>The thumbs' shadow: soft and dark on dark themes, faint and tight on light ones (a dark halo looks dirty there).</summary>
    public uint ThumbShadowColor { get; set; } = 0x00000070;
    public float ThumbShadowBlur { get; set; } = 8;

    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        ThumbShadowColor = p.IsDark ? 0x00000070u : 0x0000002eu;
        ThumbShadowBlur = p.IsDark ? 8 : 5;
        TrackColor = p.Surface;
        AccentColor = p.Accent;
        TextColor = p.Text;
        Changed?.Invoke();
    }
}
