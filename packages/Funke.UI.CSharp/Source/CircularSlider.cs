using System;
using System.Globalization;

namespace Funke.UI.Widgets;

/// <summary>
/// A round slider: a dial, knob or gauge whose value runs along an arc. Drag the knob, or anywhere on the ring, around
/// it; a tap on the ring jumps there. The arc starts at <see cref="StartAngle"/> and runs clockwise by
/// <see cref="Sweep"/> degrees (360 is a full ring). The middle shows the value and a caption. Arrow keys and screen
/// readers change it like any slider. Build it inside a WidgetView's Build, pass every event to HandleEvent and rebuild
/// when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 999</c>.
/// </summary>
public sealed class CircularSlider
{
    private readonly ulong first;
    private double value;
    private bool dragging;
    private float size = 220;

    public CircularSlider(ulong firstId, double min = 0, double max = 1, double value = 0)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 1000) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((CircularSlider)x).Changed?.Invoke());
        this.min = Math.Min(min, max);
        this.max = Math.Max(min, max);
        this.value = Clamp(value);
    }

    /// <summary>Fires when the slider needs a rebuild: its value or pressed look changed.</summary>
    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The dial shows its value but takes no changes from the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The value while it changes, by dragging, tapping, arrow keys or a screen reader.</summary>
    public event Action<double>? ValueChanged;
    /// <summary>The value when a drag or tap ends, and after each key or screen reader step.</summary>
    public event Action<double>? ValueCommitted;

    private double min = 0, max = 1;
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
        value = Clamp(value);
        Changed?.Invoke();
    }

    /// <summary>Values snap to multiples of this from Min; zero is continuous.</summary>
    public double Step { get; set; }
    /// <summary>Degrees where the arc starts: 0 points right, 90 down. The default makes a gauge open at the bottom.</summary>
    public float StartAngle { get; set; } = 135;
    /// <summary>Degrees the arc runs clockwise, up to 360 for a full ring.</summary>
    public float Sweep { get; set; } = 270;
    /// <summary>Width and height of the dial; the ring fits inside.</summary>
    public float Size { get; set; } = 220;
    public float Thickness { get; set; } = 14;
    public float KnobSize { get; set; } = 30;
    /// <summary>Marks around the ring at each step, or this many when Step is zero; zero draws none.</summary>
    public int Ticks { get; set; }
    public bool ShowValue { get; set; } = true;
    /// <summary>Small text under the value in the middle.</summary>
    public string Caption { get; set; } = "";
    /// <summary>The screen reader's name for the slider.</summary>
    public string Name { get => name ?? UiStrings.Get("circularSlider.name"); set => name = value; }
    private string? name;
    /// <summary>Writes the value in the middle; null rounds to the step, or to two decimals.</summary>
    public Func<double, string>? Format { get; set; }
    public float FontSize { get; set; } = 34;

    public uint TrackColor { get; set; } = 0xffffff1f;
    public uint FillColor { get; set; } = 0x45c8aeff;
    /// <summary>A second color makes the fill a gradient from FillColor at the start to this at the end of the arc.</summary>
    public uint FillEndColor { get; set; }
    public uint KnobColor { get; set; } = 0xffffffff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint MutedTextColor { get; set; } = 0x8e9bb0ff;
    /// <summary>Glass knob: blur and lens strength (see Widget.BackdropBlur). It grows into a lens while held.</summary>
    public float BackdropBlur { get; set; }
    public float Refraction { get; set; }

    public double Value
    {
        get => value;
        set
        {
            double next = Clamp(value);
            if (next == this.value) return;
            this.value = next;
            Changed?.Invoke();
        }
    }
    /// <summary>The value as a share of the range, 0 to 1.</summary>
    public double Fraction => Max > Min ? (value - Min) / (Max - Min) : 0;
    public bool IsDragging => dragging;
    public ulong Root => first;
    private ulong Track => first + 1;
    private ulong Fill => first + 2;
    private ulong Knob => first + 3;
    private ulong Input => first + 4;
    private ulong Center => first + 5;
    private ulong Tick(int i) => first + 100 + (ulong)i;

    public string Text(double v)
    {
        if (Format is { } format) return format(v);
        if (Step >= 1 && Math.Abs(Step - Math.Round(Step)) < 1e-9) return v.ToString("#,0", CultureInfo.InvariantCulture);
        return Ui.StepText(v, Step, true);
    }

    private double Clamp(double v)
    {
        if (!double.IsFinite(v)) v = Min;
        double lo = Math.Min(Min, Max), hi = Math.Max(Min, Max);
        v = Math.Clamp(v, lo, hi);
        if (Step > 0) v = Math.Clamp(Min + Math.Round((v - Min) / Step) * Step, lo, hi);
        return v;
    }

    private float SweepDegrees => Math.Clamp(Sweep, 1, 360);
    private float Radius => size / 2 - Math.Max(Thickness, KnobSize) / 2 - 2;

    private (float X, float Y) Point(double fraction)
    {
        double a = (StartAngle + SweepDegrees * fraction) * Math.PI / 180;
        float c = size / 2;
        return (c + Radius * (float)Math.Cos(a), c + Radius * (float)Math.Sin(a));
    }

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
        size = Math.Max(40, Size);
        float c = size / 2, r = Radius, sweep = SweepDegrees, f = (float)Math.Clamp(Fraction, 0, 1);
        tree.Add(new(first, Kind.Stack, parent) { Width = size, Height = size, Options = Options.PointerEvents }).Part("circularSlider");
        // Ring and fill: round-capped arcs along the same circle.
        tree.Add(new(Track, Kind.Path, first) { BorderWidth = Thickness, BorderColor = TrackColor, Options = Options.ExcludeSemantics },
            sweep >= 360 ? new PathData().Circle(c, c, r).ToString() : new PathData().Arc(c, c, r, StartAngle, sweep).ToString()).Part("circularSlider.track");
        if (f > 0 && FillEndColor == 0)
            tree.Add(new(Fill, Kind.Path, first) { BorderWidth = Thickness, BorderColor = FillColor, Options = Options.ExcludeSemantics },
                new PathData().Arc(c, c, r, StartAngle, sweep * f).ToString()).Part("circularSlider.fill");
        else if (f > 0)
        {
            // The same line with a conic gradient from FillColor at the start to FillEndColor at the far end of the
            // arc. The leading moves frame the dial, so the gradient turns around its center.
            float capDegrees = Thickness / 2 / Math.Max(r, 1) * 180 / MathF.PI;
            var line = new PathData().MoveTo(0, 0).MoveTo(size, size).Arc(c, c, r, StartAngle, sweep * f);
            tree.Add(new(Fill, Kind.Path, first)
            {
                // The ramp starts behind the start cap, so the cap's back half keeps the start color on a full ring too.
                BorderWidth = Thickness, BorderColor = FillColor, BorderColorEnd = FillEndColor, GradientAngle = StartAngle - capDegrees, Slice = Math.Min(360, sweep + capDegrees),
                Shape = ShapeStyle.ConicGradient, Options = Options.ExcludeSemantics
            }, line.ToString()).Part("circularSlider.fill circularSlider.fill.gradient");
        }
        int ticks = Ticks <= 0 ? 0 : Step > 0 && Max > Min ? (int)Math.Round((Max - Min) / Step) : Ticks;
        if (ticks is > 0 and <= 120)
        {
            // Marks just inside the ring; a full ring does not repeat the first mark at its end.
            int count = sweep >= 360 ? ticks : ticks + 1;
            var marks = new PathData();
            float inner = r - Thickness / 2 - 6, outer = inner - 8;
            for (int i = 0; i < count; ++i)
            {
                double a = (StartAngle + sweep * i / ticks) * Math.PI / 180;
                marks.MoveTo(c + inner * (float)Math.Cos(a), c + inner * (float)Math.Sin(a)).LineTo(c + outer * (float)Math.Cos(a), c + outer * (float)Math.Sin(a));
            }
            tree.Add(new(Tick(0), Kind.Path, first) { BorderWidth = 2, BorderColor = MutedTextColor, Options = Options.ExcludeSemantics }, marks.ToString()).Part("circularSlider.ticks");
        }
        if (ShowValue)
        {
            tree.Add(new(Center, Kind.Column, first) { Width = r * 1.4f, Height = -1, AlignX = .5f, AlignY = .5f, Gap = 2, Options = Options.ExcludeSemantics });
            tree.Add(new(first + 6, Kind.Text, Center) { Height = FontSize * 1.25f, FontSize = FontSize, Style = FontStyle.Bold, Foreground = TextColor }, Text(value)).Part("circularSlider.value");
            if (Caption.Length > 0)
                tree.Add(new(first + 7, Kind.Text, Center) { Height = FontSize * .6f, FontSize = FontSize * .45f, Foreground = MutedTextColor }, Caption).Part("circularSlider.caption");
        }
        // The knob, glass when asked for; it grows while held.
        var (kx, ky) = Point(f);
        float k = KnobSize;
        bool glass = BackdropBlur > 0 || Refraction > 0;
        tree.Add(new(Knob, Kind.Box, first)
        {
            X = kx - k / 2, Y = ky - k / 2, Width = k, Height = k, Radius = k / 2, ZIndex = 2, Options = Options.ExcludeSemantics,
            Background = glass ? (KnobColor & 0xffffff00) | 0x70u : KnobColor,
            BackdropBlur = glass ? BackdropBlur * .4f : 0, Refraction = glass ? Refraction : 0,
            ShadowColor = glass ? 0u : 0x00000066u, ShadowBlur = 10, ShadowY = 3, BorderWidth = -1
        }).Part("circularSlider.knob");
        // Keyboard focus, arrow keys and screen readers go through a native slider that draws nothing.
        tree.Add(new(Input, Kind.Slider, first) { Radius = size / 2, Value = (float)f, Options = Options.Headless }, "", Name);
    }

    // The share of the arc under a point, or null when the point is off the ring. Outside a gauge's arc, the nearer
    // end; while dragging a full ring, it does not jump across its start.
    private double? Pick(WidgetCanvas canvas, float x, float y, bool anywhere)
    {
        if (!canvas.TryGetBounds(first, out var b)) return null;
        float dx = x - (b.X + b.Width / 2), dy = y - (b.Y + b.Height / 2), scale = b.Width / size;
        float distance = MathF.Sqrt(dx * dx + dy * dy) / Math.Max(scale, 1e-3f);
        float reach = Math.Max(Thickness, KnobSize) * .5f + 10;
        if (!anywhere && Math.Abs(distance - Radius) > reach) return null;
        float sweep = SweepDegrees;
        double angle = Math.Atan2(dy, dx) * 180 / Math.PI;
        double along = ((angle - StartAngle) % 360 + 720) % 360;
        double share;
        if (along <= sweep) share = along / sweep;
        else share = along < sweep + (360 - sweep) / 2 ? 1 : 0;
        if (dragging && sweep >= 360 && Math.Abs(share - Fraction) > .5) share = Fraction > .5 ? 1 : 0;
        return share;
    }

    private void SetFraction(double share, bool commit)
    {
        double next = Clamp(Min + (Max - Min) * share);
        bool moved = next != value;
        value = next;
        if (moved) ValueChanged?.Invoke(value);
        if (commit) ValueCommitted?.Invoke(value);
        if (moved || commit) Changed?.Invoke();
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Id >= first && e.Id < first + 1000) return true;
        if (e.Id < first || e.Id >= first + 1000) return false;
        if (e.Id == Input && e.Type == EventType.Change)
        {
            // Keys and screen readers move the native slider in small steps; a coarse Step still moves by one step.
            double before = value, next = Clamp(Min + (Max - Min) * e.Value);
            if (Step > 0 && next == before && e.Value != Fraction)
                next = Clamp(before + Math.Sign(e.Value - Fraction) * Step * (Max >= Min ? 1 : -1));
            value = next;
            canvas.SetValue(Input, (float)Fraction);
            if (next != before) ValueChanged?.Invoke(value);
            ValueCommitted?.Invoke(value);
            Changed?.Invoke();
            return true;
        }
        if (e.Id != first) return true;
        switch (e.Type)
        {
            case EventType.PointerDown:
                if (Pick(canvas, e.X, e.Y, false) is not { } share) return true;
                canvas.ClaimPointer(first);
                dragging = true;
                Press(canvas, true);
                SetFraction(share, false);
                return true;
            case EventType.PointerMove when dragging:
                if (Pick(canvas, e.X, e.Y, true) is { } moved) SetFraction(moved, false);
                return true;
            case EventType.PointerUp when dragging:
                dragging = false;
                Press(canvas, false);
                SetFraction(Fraction, true);
                return true;
        }
        return true;
    }

    // The held knob grows smoothly, and back on release.
    private void Press(WidgetCanvas canvas, bool held)
    {
        try { canvas.Animate(Knob, new WidgetAnimation { To = new WidgetPose { Scale = held ? 1.35f : 1 }, Duration = .25f, Easing = Curve.Smooth, Channels = AnimationChannels.Scale }); }
        catch (ArgumentException) { }
    }

    /// <summary>Takes the palette's colors.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        TrackColor = p.Line;
        FillColor = p.Accent;
        TextColor = p.Text;
        MutedTextColor = p.MutedText;
        Changed?.Invoke();
    }
}
