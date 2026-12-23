using System;
using System.Collections.Generic;
using System.Linq;

namespace Funke.UI.Widgets;

/// <summary>How a pushed page comes in and a popped one leaves.</summary>
public enum PageTransition { Slide, Fade, None }

/// <summary>
/// A stack of pages like a phone app's: Push opens a page over the current one, Pop and the back button return.
/// An app bar shows the page's title, a back button and the page's own actions. Pages slide in from the side, and a
/// drag from the left edge pulls the page away to go back. Build it inside a WidgetView's Build, pass every event to
/// HandleEvent, call Update every frame and rebuild when Changed fires. Route the Android back key or Escape to Back.
/// It uses the widget keys from <c>firstId</c> up to <c>firstId + 1023</c>; pages may hold up to 1000 levels.
/// </summary>
public sealed class Navigator
{
    private sealed record Page(string Key, string Title, ContentBuilder Build, ContentBuilder? Actions);

    private const int k_MaxDepth = 1000;
    private readonly ulong first;
    private readonly List<Page> stack = [];
    private Page? leaving;
    // A transition runs from 0 to 1; `starting` waits for the new widgets before the animation can begin.
    private float progress = 1, length;
    private bool starting, pushing;
    private double clock;
    private float width = 1080;
    // Dragging the page away from the left edge.
    private bool peeking, swiping;
    private float swipeStart, swipeOffset, swipeVelocity, lastX;
    private double lastTime;

    public Navigator(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 1024) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((Navigator)x).Changed?.Invoke());
    }

    /// <summary>The pages or the app bar changed: rebuild the tree.</summary>
    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>A different page is now on top: its key.</summary>
    public event Action<string>? PageChanged;

    public PageTransition Transition { get; set; } = PageTransition.Slide;
    /// <summary>Seconds a transition takes.</summary>
    public float Duration { get; set; } = .3f;
    /// <summary>A drag from the left edge goes back.</summary>
    public bool AllowSwipeBack { get; set; } = true;
    public float EdgeWidth { get; set; } = 28;
    public bool ShowAppBar { get; set; } = true;
    public float AppBarHeight { get; set; } = 64;
    public float FontSize { get; set; } = 24;
    /// <summary>Center (default) or Left.</summary>
    public TextAlign TitleAlign { get; set; } = TextAlign.Center;

    // Colors, 0xRRGGBBAA.
    public uint PageColor { get; set; } = 0x121821ff;
    public uint AppBarColor { get; set; } = 0x161e2bff;
    public uint TextColor { get; set; } = 0xeef2f8ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;
    public uint LineColor { get; set; } = 0xffffff14;

    public int Depth => stack.Count;
    public bool CanGoBack => stack.Count > 1;
    public string? Current => stack.Count > 0 ? stack[^1].Key : null;
    public IEnumerable<string> Keys => stack.Select(p => p.Key);
    /// <summary>A transition or an edge drag is running.</summary>
    public bool Busy => starting || progress < 1 || peeking;

    private ulong Root => first;
    private ulong Bar => first + 1;
    private ulong BackButton => first + 2;
    private ulong Actions => first + 4;
    private ulong Body => first + 5;
    private ulong Edge => first + 7;
    private ulong PageId(int depth) => first + 16 + (ulong)depth;

    /// <summary>Opens a page over the current one. <paramref name="actions"/> adds widgets at the right of the app bar.</summary>
    public void Push(string key, string title, ContentBuilder build, ContentBuilder? actions = null)
    {
        ArgumentException.ThrowIfNullOrEmpty(key);
        ArgumentNullException.ThrowIfNull(build);
        if (stack.Count == k_MaxDepth) throw new InvalidOperationException($"At most {k_MaxDepth} pages can be open.");
        Finish();
        stack.Add(new Page(key, title ?? "", build, actions));
        Begin(push: stack.Count > 1);
    }

    /// <summary>Closes the top page; false when it is the only one.</summary>
    public bool Pop()
    {
        if (stack.Count < 2) return false;
        Finish();
        leaving = stack[^1];
        stack.RemoveAt(stack.Count - 1);
        Begin(push: false);
        return true;
    }

    /// <summary>Closes pages until the one with <paramref name="key"/> is on top.</summary>
    public bool PopTo(string key)
    {
        int index = stack.FindLastIndex(p => p.Key == key);
        return index >= 0 && index < stack.Count - 1 && PopToIndex(index);
    }

    private bool PopToIndex(int index)
    {
        Finish();
        leaving = stack[^1];
        stack.RemoveRange(index + 1, stack.Count - index - 1);
        Begin(push: false);
        return true;
    }

    public bool PopToRoot() => stack.Count > 1 && PopToIndex(0);

    /// <summary>Swaps the top page for another without a transition back.</summary>
    public void Replace(string key, string title, ContentBuilder build, ContentBuilder? actions = null)
    {
        ArgumentNullException.ThrowIfNull(build);
        Finish();
        if (stack.Count > 0) stack.RemoveAt(stack.Count - 1);
        stack.Add(new Page(key, title ?? "", build, actions));
        progress = 1;
        PageChanged?.Invoke(key);
        Changed?.Invoke();
    }

    public void SetTitle(string key, string title)
    {
        int index = stack.FindLastIndex(p => p.Key == key);
        if (index < 0) return;
        stack[index] = stack[index] with { Title = title ?? "" };
        Changed?.Invoke();
    }

    /// <summary>For the Android back key or Escape: goes back a page. False when there is nowhere to go, so the
    /// caller can close the app or a dialog instead.</summary>
    public bool Back() => Busy || Pop();

    private void Begin(bool push)
    {
        pushing = push;
        bool animate = Transition != PageTransition.None && (push || leaving is not null);
        progress = animate ? 0 : 1;
        starting = animate;
        length = Duration;
        if (!animate) leaving = null;
        PageChanged?.Invoke(stack[^1].Key);
        Changed?.Invoke();
    }

    // A new navigation while one runs jumps to its end.
    private void Finish()
    {
        if (progress >= 1 && !starting && !peeking) return;
        progress = 1;
        starting = peeking = swiping = false;
        leaving = null;
    }

    public void Build(WidgetTree tree, ulong parent)
    {
        ArgumentNullException.ThrowIfNull(tree);
        int start = tree.Count;
        BuildCore(tree, parent);
        tree.ApplyStyles(start, styles);
    }

    private void BuildCore(WidgetTree tree, ulong parent)
    {
        tree.Add(new(Root, Kind.Column, parent) { Background = PageColor }).Part("navigator");
        if (stack.Count == 0) return;
        var top = stack[^1];
        if (ShowAppBar)
        {
            tree.Add(new(Bar, Kind.Row, Root) { Height = AppBarHeight, Padding = 8, Gap = 8, Background = AppBarColor }).Part("navigator.appBar");
            float button = AppBarHeight - 16;
            if (CanGoBack)
                tree.Add(new(BackButton, Kind.Button, Bar)
                {
                    Width = button, Radius = button / 2, Padding = 0, FontSize = FontSize * 1.5f, Background = 0x00000001, BorderWidth = -1,
                    Foreground = AccentColor
                }, "‹", UiStrings.Get("common.back")).Part("navigator.back");
            else tree.Add(new(BackButton, Kind.Spacer, Bar) { Width = TitleAlign == TextAlign.Center ? button : 4 });
            tree.Add(new(first + 3, Kind.Text, Bar)
            {
                AlignY = .5f, FontSize = FontSize, Style = FontStyle.Bold, Overflow = TextOverflow.Ellipsis, Align = TitleAlign,
                Foreground = TextColor
            }, top.Title).Part("navigator.title");
            tree.Add(new(Actions, Kind.Row, Bar) { Width = -1, MinWidth = TitleAlign == TextAlign.Center ? button : 0, Gap = 6 });
            top.Actions?.Invoke(tree, Actions);
            tree.Add(new(first + 6, Kind.Box, Root) { Height = 1, Background = LineColor }).Part("navigator.line");
        }
        tree.Add(new(Body, Kind.Stack, Root) { Options = Options.ClipChildren });
        bool moving = progress < 1 || starting || peeking;
        if (moving && stack.Count > (leaving is null ? 1 : 0))
        {
            // The page underneath: the one being left behind by a push, or the one returned to.
            int under = leaving is null ? stack.Count - 2 : stack.Count - 1;
            AddPage(tree, under, stack[under], false);
            if (leaving is null) AddPage(tree, stack.Count - 1, top, true);
            else AddPage(tree, stack.Count, leaving, true);
        }
        else AddPage(tree, stack.Count - 1, top, false);
        if (CanGoBack && AllowSwipeBack && (!moving || peeking))
            tree.Add(new(Edge, Kind.Box, Body) { Width = EdgeWidth, ZIndex = 50, Options = Options.PointerEvents | Options.ExcludeSemantics });
    }

    private void AddPage(WidgetTree tree, int depth, Page page, bool above)
    {
        ulong id = PageId(depth);
        tree.Add(new(id, Kind.Stack, Body)
        {
            Background = PageColor, ShadowColor = above ? 0x00000070u : 0, ShadowBlur = 28, ShadowX = -6, ZIndex = above ? 2 : 1,
            Options = above || leaving is null ? Options.None : Options.ExcludeSemantics
        }).Part("navigator.page");
        page.Build(tree, id);
    }

    /// <param name="seconds">The frame time; negative measures it.</param>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref clock, seconds);
        if (canvas.TryGetBounds(Body, out var body) && body.Width > 0) width = body.Width;
        if (swiping && (!AllowSwipeBack || !Ui.Exists(canvas, Edge)))
        {
            // The drag's edge left the screen, so its release never comes.
            Finish();
            if (stack.Count > 0 && Ui.Exists(canvas, PageId(stack.Count - 1))) Ui.Pose(canvas, PageId(stack.Count - 1), AnimationChannels.X, 0);
            Changed?.Invoke();
        }
        if (starting && stack.Count > 0 && Ui.Exists(canvas, PageId(pushing ? stack.Count - 1 : stack.Count)))
        {
            starting = false;
            int above = pushing ? stack.Count - 1 : stack.Count, under = pushing ? stack.Count - 2 : stack.Count - 1;
            Start(canvas, above, under, pushing ? 1f : 0f, pushing);
        }
        if (!starting && progress < 1)
        {
            progress = Math.Min(1, progress + dt / Math.Max(.01f, length));
            if (progress >= 1)
            {
                leaving = null;
                peeking = false;
                Changed?.Invoke();
            }
        }
    }

    // Sets where the pages start and lets the native animation carry them to where they end.
    private void Start(WidgetCanvas canvas, int above, int under, float from, bool push)
    {
        ulong top = PageId(above), back = PageId(under);
        if (Transition == PageTransition.Fade)
        {
            Ui.Pose(canvas, top, AnimationChannels.Opacity, push ? 0 : 1);
            Ui.Pose(canvas, top, AnimationChannels.Opacity, push ? 1 : 0, length, Curve.EaseOut);
            return;
        }
        Ui.Pose(canvas, top, AnimationChannels.X, from * width);
        Ui.Pose(canvas, top, AnimationChannels.X, push ? 0 : width, length, Curve.EaseOut);
        if (under < 0) return;
        Ui.Pose(canvas, back, AnimationChannels.X, push ? 0 : -.3f * width * (1 - from));
        Ui.Pose(canvas, back, AnimationChannels.X, push ? -.3f * width : 0, length, Curve.EaseOut);
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        switch (e.Type)
        {
            case EventType.Click when e.Id == BackButton:
                Back();
                return true;
            case EventType.PointerDown when e.Id == Edge && CanGoBack && !Busy:
                canvas.ClaimPointer(Edge);
                peeking = swiping = true;
                swipeStart = lastX = e.X;
                swipeOffset = swipeVelocity = 0;
                lastTime = Ui.Now;
                // The page underneath is built now, so it shows while the top one moves aside.
                Changed?.Invoke();
                return true;
            case EventType.PointerMove when e.Id == Edge && swiping:
            {
                swipeOffset = Math.Clamp(e.X - swipeStart, 0, width);
                double now = Ui.Now;
                if (now - lastTime > 1e-4) swipeVelocity = swipeVelocity * .5f + (float)((e.X - lastX) / (now - lastTime)) * .5f;
                lastX = e.X;
                lastTime = now;
                Ui.Pose(canvas, PageId(stack.Count - 1), AnimationChannels.X, swipeOffset);
                Ui.Pose(canvas, PageId(stack.Count - 2), AnimationChannels.X, -.3f * width * (1 - swipeOffset / width));
                return true;
            }
            case EventType.PointerUp when e.Id == Edge && swiping:
            {
                swiping = false;
                if (Ui.Now - lastTime > .1) swipeVelocity = 0; // held still before letting go
                float share = swipeOffset / Math.Max(1, width);
                bool back = share > .4f || (swipeVelocity > 600 && share > .05f);
                int top = stack.Count - 1;
                length = Duration * Math.Max(.25f, back ? 1 - share : share);
                if (back)
                {
                    leaving = stack[top];
                    stack.RemoveAt(top);
                    Ui.Pose(canvas, PageId(top), AnimationChannels.X, width, length, Curve.EaseOut);
                    Ui.Pose(canvas, PageId(top - 1), AnimationChannels.X, 0, length, Curve.EaseOut);
                    PageChanged?.Invoke(stack[^1].Key);
                }
                else
                {
                    Ui.Pose(canvas, PageId(top), AnimationChannels.X, 0, length, Curve.EaseOut);
                    Ui.Pose(canvas, PageId(top - 1), AnimationChannels.X, -.3f * width, length, Curve.EaseOut);
                }
                progress = 0;
                Changed?.Invoke();
                return true;
            }
            default:
                return e.Id >= first && e.Id < first + 16;
        }
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        PageColor = p.Background;
        AppBarColor = p.Panel;
        TextColor = p.Text;
        AccentColor = p.Accent;
        LineColor = p.Line;
        Changed?.Invoke();
    }
}
