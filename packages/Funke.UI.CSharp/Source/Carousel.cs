using System;

namespace Funke.UI.Widgets;

/// <summary>
/// Pages side by side that a sideways swipe flips through, like onboarding screens or a photo gallery, with dots
/// that show where you are and optional arrows for the mouse. A swipe that goes far enough or fast enough snaps to
/// the next page; a short one springs back. Inside a vertical list the swipe holds the list still. Only the shown page
/// and its neighbours are built. Build it inside a WidgetView's Build, pass every event to HandleEvent, call Update
/// every frame and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 255</c>.
/// </summary>
public sealed class Carousel
{
    /// <summary>Adds the page's widgets under <paramref name="page"/>.</summary>
    public delegate void PageBuilder(WidgetTree tree, ulong page, int index);

    private const int k_MaxDots = 32;
    private readonly ulong first;
    private int count, index;
    private float offset, width = 600, velocity, lastX, startX, startOffset;
    private double clock, lastTime, idle;
    private bool tracking, decided, swiping;
    private int side = 1;
    // One page has no neighbours to loop to.
    private bool Looping => Loop && count > 1;

    public Carousel(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 256) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((Carousel)x).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Pages cannot be turned by the user; automatic turns go on. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>Another page settled in front: its index.</summary>
    public event Action<int>? IndexChanged;

    public int Index => Wrap(index);
    public int Count => count;
    /// <summary>Swiping past the last page shows the first again, and back.</summary>
    public bool Loop { get; set; }
    /// <summary>Seconds between automatic page turns; zero turns them off. A touch pauses them.</summary>
    public float AutoPlay { get; set; }
    public bool ShowDots { get; set; } = true;
    public bool ShowArrows { get; set; } = true;
    public float Gap { get; set; } = 0;
    public uint DotColor { get; set; } = 0xffffff55;
    public uint ActiveDotColor { get; set; } = 0xffffffff;
    public uint ArrowBackground { get; set; } = 0x00000066;
    public uint ArrowColor { get; set; } = 0xffffffff;
    /// <summary>With AutoPlay: a bar per page along the top, like story apps, that fills up until the next page turns.
    /// Pages shown already are full.</summary>
    public bool ShowProgress { get; set; } = true;
    public uint ProgressColor { get; set; } = 0xffffffee;
    public uint ProgressTrackColor { get; set; } = 0xffffff40;
    /// <summary>True while the pointer rests on the carousel or a finger holds it: automatic turns wait meanwhile.</summary>
    public bool IsPaused { get; private set; }

    private ulong Frame => first;
    private ulong Strip => first + 1;
    private ulong BackButton => first + 3;
    private ulong NextButton => first + 4;
    private ulong Page(int i) => first + 16 + (ulong)((i % 3 + 3) % 3);
    private ulong Dot(int i) => first + 32 + (ulong)i;
    private ulong Segment(int i) => first + 96 + (ulong)i;
    private ulong SegmentFill(int i) => first + 160 + (ulong)i;
    private float shownFill = -1;
    private int hoveredDot = -1, pressedDot = -1;
    // A dot under the pointer: more opaque, toward the active dot.
    private static uint Brighter(uint rgba) => rgba & 0xffffff00 | (uint)Math.Min(255, (rgba & 255) * 2 + 40);

    private float Pitch => width + Gap;
    private int stripBase;
    private float StripX => stripBase * Pitch - offset;

    /// <summary>Shows page <paramref name="page"/>, sliding there unless <paramref name="animate"/> is false.</summary>
    public void Go(int page, bool animate = true)
    {
        if (count == 0) return;
        int target = Looping ? Wrap(page) : Math.Clamp(page, 0, count - 1);
        // Keep a neighbouring strip position only during an animated turn across the seam.
        if (Looping && animate && page >= -1 && page <= count && page < int.MaxValue) target = page;
        idle = 0;
        if (!animate) offset = target * Pitch;
        if (target == index) { if (!animate) Changed?.Invoke(); return; }
        index = target;
        // Only the neighbours are built, so a far page slides in from right beside it.
        offset = Math.Clamp(offset, (target - 1) * Pitch, (target + 1f) * Pitch);
        IndexChanged?.Invoke(Wrap(index));
        Changed?.Invoke();
    }

    public void Next() => Go(index + 1);
    public void Previous() => Go(index - 1);

    // Which neighbour the strip shows a part of.
    private int Side() => offset < index * Pitch ? -1 : offset > index * Pitch ? 1 : side;

    private int Wrap(int i)
    {
        if (count == 0) return 0;
        int remainder = i % count;
        return remainder < 0 ? remainder + count : remainder;
    }

    public void Build(WidgetTree tree, ulong parent, int pages, PageBuilder page)
    {
        int start = tree.Count;
        BuildCore(tree, parent, pages, page);
        tree.ApplyStyles(start, styles);
        // Read-only is the container's alone: the controls inside are the app's.
        tree.ApplyState(start, enabled, false);
    }

    private void BuildCore(WidgetTree tree, ulong parent, int pages, PageBuilder page)
    {
        ArgumentNullException.ThrowIfNull(tree);
        ArgumentNullException.ThrowIfNull(page);
        int previousCount = count;
        count = Math.Max(0, pages);
        if (previousCount != count || !Looping && index != Index)
        {
            index = Looping ? Wrap(index) : Math.Clamp(index, 0, Math.Max(0, count - 1));
            offset = index * Pitch;
        }
        tree.Add(new(Frame, Kind.Stack, parent) { Options = Options.PointerEvents | Options.ClipChildren }, "", UiStrings.Format("common.pageOf", Wrap(index) + 1, count)).Part("carousel");
        if (count == 0) return;
        // The strip holds the shown page and its neighbours; a parent clips its children, so it spans all three.
        stripBase = index - 1;
        tree.Add(new(Strip, Kind.Stack, Frame) { X = StripX, Width = 3 * Pitch });
        // Each page at its place along the strip; keys cycle through three slots.
        side = Side();
        for (int neighbour = -1; neighbour <= 1; ++neighbour)
        {
            int i = index + neighbour;
            if (!Looping && (i < 0 || i >= count)) continue;
            // With two pages both neighbours are the same page: it stands on the side that shows.
            if (count == 2 && Looping && i == index - side) continue;
            ulong id = Page(i);
            tree.Add(new(id, Kind.Stack, Strip) { X = (i - stripBase) * Pitch, Width = width, Options = i == index ? Options.None : Options.ExcludeSemantics });
            page(tree, id, Wrap(i));
        }
        if (ShowArrows && count > 1)
        {
            bool back = Loop || index > 0, forward = Loop || index < count - 1;
            if (back) Arrow(tree, BackButton, "‹", UiStrings.Get("common.previousPage"), 0, 16);
            if (forward) Arrow(tree, NextButton, "›", UiStrings.Get("common.nextPage"), 1, -16);
        }
        if (ShowDots && count > 1 && count <= k_MaxDots)
        {
            // Each dot has a larger touch area that shows its page; under the pointer the dot itself brightens.
            tree.Add(new(first + 5, Kind.Row, Frame) { Width = -1, Height = 28, AlignX = .5f, AlignY = 1, Y = -6, Gap = 0, ZIndex = 2 }).Part("carousel.dots");
            for (int i = 0; i < count; ++i)
            {
                bool on = i == Wrap(index);
                tree.Add(new(Dot(i), Kind.Stack, first + 5) { Width = on ? 34 : 20, Height = 28, Options = Options.PointerEvents }, "", UiStrings.Format("common.pageOf", i + 1, count));
                tree.Add(new(Dot(i) + 32, Kind.Box, Dot(i))
                {
                    Width = on ? 22 : 8, Height = 8, AlignX = .5f, AlignY = .5f, Radius = 4,
                    Background = on ? ActiveDotColor : i == hoveredDot ? Brighter(DotColor) : DotColor, Options = Options.ExcludeSemantics
                }).Part(on ? "carousel.dot carousel.dot.active" : "carousel.dot");
            }
        }
        if (ShowProgress && AutoPlay > 0 && count > 1 && count <= k_MaxDots)
        {
            // Story-style bars: full for pages seen, filling for the shown one, empty for the rest.
            tree.Add(new(first + 6, Kind.Row, Frame) { Height = 3, Y = 12, X = 14, Width = Math.Max(0, width - 28), Gap = 5, ZIndex = 2, Options = Options.ExcludeSemantics });
            int shown = Wrap(index);
            shownFill = -1;
            for (int i = 0; i < count; ++i)
            {
                tree.Add(new(Segment(i), Kind.Box, first + 6) { Height = 3, Radius = 1.5f, Background = ProgressTrackColor, Options = Options.ClipChildren }).Part("carousel.progress");
                if (i <= shown)
                    tree.Add(new(SegmentFill(i), Kind.Box, Segment(i)) { Width = i < shown ? 0 : 0.01f, Height = 3, Radius = 1.5f, Background = ProgressColor }).Part("carousel.progressFill");
            }
        }
    }

    private void Arrow(WidgetTree tree, ulong id, string glyph, string name, float side, float x)
    {
        tree.Add(new(id, Kind.Button, Frame)
        {
            Width = 44, Height = 44, AlignX = side, AlignY = .5f, X = x, Radius = 22, Padding = 0, FontSize = 30, Background = ArrowBackground,
            BorderWidth = -1, Foreground = ArrowColor, ZIndex = 2
        }, glyph, name).Part("carousel.arrow");
    }

    /// <param name="seconds">The frame time; negative measures it.</param>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref clock, seconds);
        if (canvas.TryGetBounds(Frame, out var frame) && frame.Width > 0 && MathF.Abs(frame.Width - width) > .5f)
        {
            width = frame.Width;
            offset = index * Pitch;
            Changed?.Invoke();
            return;
        }
        // The pointer on the carousel (on it or on anything inside it) holds the automatic turns.
        bool hovered = false;
        ulong hover = canvas.Hovered;
        if (hover != 0 && canvas.TryGetBounds(hover, out var under) && canvas.TryGetBounds(Frame, out var area))
            hovered = under.X >= area.X - .5f && under.Y >= area.Y - .5f && under.X + under.Width <= area.X + area.Width + .5f
                && under.Y + under.Height <= area.Y + area.Height + .5f;
        if (tracking && (!enabled || readOnly || !Ui.Exists(canvas, Frame))) tracking = swiping = false; // the release never comes
        IsPaused = tracking || hovered;
        int dot = hover >= Dot(0) && hover < Dot(Math.Min(count, k_MaxDots)) ? (int)(hover - Dot(0)) : -1;
        if (dot != hoveredDot) { hoveredDot = dot; Changed?.Invoke(); }
        if (AutoPlay > 0 && !IsPaused && count > 1)
        {
            idle += dt;
            if (idle >= AutoPlay) Go(Looping || index < count - 1 ? index + 1 : 0);
        }
        if (ShowProgress && AutoPlay > 0 && count > 1 && canvas.TryGetBounds(Segment(Wrap(index)), out var segment))
        {
            float fill = MathF.Round(segment.Width * (float)Math.Clamp(idle / AutoPlay, 0, 1) * 2) / 2;
            if (fill != shownFill && Ui.Exists(canvas, SegmentFill(Wrap(index))))
            {
                shownFill = fill;
                canvas.SetGeometry(SegmentFill(Wrap(index)), new WidgetRect { Width = Math.Max(.01f, fill), Height = 3 });
            }
        }
        if (swiping) return;
        float target = index * Pitch;
        if (offset == target) return;
        float next = offset + (target - offset) * Math.Min(1, dt * 12);
        if (MathF.Abs(next - target) < .5f) next = target;
        // Looping wraps the index once a turn settles, so the offsets stay small.
        bool settled = next == target;
        offset = next;
        Ui.Place(canvas, Strip, x: StripX);
        if (settled && Looping && (index < 0 || index >= count))
        {
            index = Wrap(index);
            offset = index * Pitch;
            Changed?.Invoke();
        }
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (readOnly && e.Id >= first && e.Id < first + 256) return true;
        // A swipe claims the pointer, so a page's own button under it gets no click.
        if (e.Id < first || e.Id >= first + 256) return false;
        switch (e.Type)
        {
            case EventType.Click when e.Id == BackButton: Go(index - 1); return true;
            case EventType.Click when e.Id == NextButton: Go(index + 1); return true;
            case EventType.PointerDown when e.Id >= Dot(0) && e.Id < Dot(Math.Min(count, k_MaxDots)):
                pressedDot = (int)(e.Id - Dot(0));
                return true;
            case EventType.PointerUp when e.Id >= Dot(0) && e.Id < Dot(Math.Min(count, k_MaxDots)):
                if ((int)(e.Id - Dot(0)) == pressedDot)
                {
                    // A tap shows that page, the nearest way, so a looping carousel slides the short way.
                    int by = pressedDot - Wrap(index);
                    if (Looping && Math.Abs(by) * 2 > count) by -= Math.Sign(by) * count;
                    Go(index + by);
                }
                pressedDot = -1;
                return true;
            case EventType.PointerDown when e.Id == Frame:
                tracking = true;
                decided = swiping = false;
                startX = lastX = e.X;
                startOffset = offset;
                velocity = 0;
                lastTime = Ui.Now;
                idle = 0;
                downY = e.Y;
                return true;
            case EventType.PointerMove when e.Id == Frame && tracking:
            {
                float dx = e.X - startX, dy = e.Y - downY;
                if (!decided && MathF.Max(MathF.Abs(dx), MathF.Abs(dy)) > 6)
                {
                    decided = true;
                    swiping = MathF.Abs(dx) > MathF.Abs(dy) && count > 1;
                    if (swiping)
                    {
                        pressedDot = -1; // the claim ends the dot's press, which is no tap
                        canvas.ClaimPointer(Frame);
                    }
                }
                if (!swiping) return true;
                double now = Ui.Now;
                if (now - lastTime > 1e-4) velocity = velocity * .5f + (float)((e.X - lastX) / (now - lastTime)) * .5f;
                lastX = e.X;
                lastTime = now;
                float next = startOffset - dx;
                // Past the ends of a list that does not loop the strip resists.
                float min = Looping ? float.MinValue : 0, max = Looping ? float.MaxValue : (count - 1) * Pitch;
                if (next < min) next = min - MathF.Sqrt(min - next) * 4;
                if (next > max) next = max + MathF.Sqrt(next - max) * 4;
                offset = next;
                if (count == 2 && Looping && Side() != side) Changed?.Invoke();
                Ui.Place(canvas, Strip, x: StripX);
                return true;
            }
            case EventType.PointerUp when e.Id == Frame && tracking:
                tracking = false;
                if (!swiping) return true;
                swiping = false;
                if (Ui.Now - lastTime > .1) velocity = 0; // held still before letting go
                float moved = (offset - index * Pitch) / Math.Max(1, Pitch);
                int step = moved > .3f || velocity < -500 ? 1 : moved < -.3f || velocity > 500 ? -1 : 0;
                int target = Looping ? index + step : Math.Clamp(index + step, 0, count - 1);
                if (target != index) Go(target);
                return true;
        }
        return true;
    }
    private float downY;
}
