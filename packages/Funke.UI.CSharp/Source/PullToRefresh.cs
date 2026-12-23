using System;

namespace Funke.UI.Widgets;

/// <summary>
/// Pull to refresh for a scroll view: dragging down while the list is at its top pulls the content down and shows an
/// indicator; let go past the threshold and Refresh fires while a spinner turns until EndRefresh. Build it inside a
/// WidgetView's Build, add your Scroll in its content callback, pass every event to HandleEvent, call Update every
/// frame and rebuild when Changed fires. It uses the widget keys from <c>firstId</c> up to <c>firstId + 15</c>.
/// </summary>
public sealed class PullToRefresh
{
    private readonly ulong first;
    private ulong scroll;
    private double clock;
    private float pull, target, baseY;
    private bool tracking, pulling, armed;

    public PullToRefresh(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 16) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((PullToRefresh)x).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>Pulling does not refresh. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    /// <summary>The user asked for fresh content. Call EndRefresh once it is there.</summary>
    public event Action? Refresh;

    /// <summary>How far to pull, in canvas units, before letting go refreshes.</summary>
    public float Threshold { get; set; } = 90;
    /// <summary>The space the spinner keeps open while refreshing.</summary>
    public float IndicatorHeight { get; set; } = 72;
    public float FontSize { get; set; } = 17;
    // Texts left null follow UiStrings, so they change with the language.
    public string PullText { get => pullText ?? UiStrings.Get("pullToRefresh.pull"); set => pullText = value; }
    public string ReleaseText { get => releaseText ?? UiStrings.Get("pullToRefresh.release"); set => releaseText = value; }
    public string RefreshingText { get => refreshingText ?? UiStrings.Get("pullToRefresh.refreshing"); set => refreshingText = value; }
    private string? pullText, releaseText, refreshingText;
    public uint TextColor { get; set; } = 0x8e9bb0ff;
    public uint AccentColor { get; set; } = 0x45c8aeff;

    public bool Refreshing { get; private set; }
    /// <summary>How far the content is pulled down now.</summary>
    public float Distance => pull;

    /// <summary>Starts refreshing from code, showing the spinner, without firing Refresh.</summary>
    public void BeginRefresh()
    {
        Refreshing = true;
        target = IndicatorHeight;
        Changed?.Invoke();
    }

    public void EndRefresh()
    {
        if (!Refreshing) return;
        Refreshing = false;
        target = 0;
        Changed?.Invoke();
    }

    private ulong Frame => first;
    private ulong Indicator => first + 1;
    private ulong Holder => first + 4;

    /// <param name="scrollId">The key of the Scroll widget <paramref name="content"/> adds.</param>
    /// <param name="content">Adds the scroll view under the given parent.</param>
    public void Build(WidgetTree tree, ulong parent, ulong scrollId, ContentBuilder content)
    {
        int start = tree.Count;
        BuildCore(tree, parent, scrollId, content);
        tree.ApplyStyles(start, styles);
        // Read-only is the container's alone: the controls inside are the app's.
        tree.ApplyState(start, enabled, false);
    }

    private void BuildCore(WidgetTree tree, ulong parent, ulong scrollId, ContentBuilder content)
    {
        ArgumentNullException.ThrowIfNull(tree);
        ArgumentNullException.ThrowIfNull(content);
        scroll = scrollId;
        tree.Add(new(Frame, Kind.Stack, parent) { Options = Options.PointerEvents | Options.ClipChildren }).Part("pullToRefresh");
        if (pull > 0 || Refreshing)
        {
            float shown = Math.Min(1, pull / Threshold);
            tree.Add(new(Indicator, Kind.Row, Frame)
            {
                Width = -1, Height = IndicatorHeight, AlignX = .5f, Y = pull - IndicatorHeight, Gap = 12,
                Options = Options.ExcludeSemantics
            }).Part("pullToRefresh.indicator");
            if (Refreshing)
                tree.Add(new(first + 2, Kind.Spinner, Indicator) { Width = 30, Height = 30, AlignY = .5f, Accent = AccentColor }).Part("pullToRefresh.spinner");
            else
                // The arrow turns over once letting go would refresh.
                tree.Add(new(first + 2, Kind.Text, Indicator)
                {
                    Width = 30, Height = 30, AlignY = .5f, FontSize = FontSize * 1.4f, Foreground = armed ? AccentColor : Ui.Fade(TextColor, (uint)(80 + 175 * shown))
                }, armed ? "↑" : "↓").Part(armed ? "pullToRefresh.arrow pullToRefresh.arrow.armed" : "pullToRefresh.arrow");
            tree.Add(new(first + 3, Kind.Text, Indicator) { Width = -1, AlignY = .5f, FontSize = FontSize, Foreground = TextColor },
                Refreshing ? RefreshingText : armed ? ReleaseText : PullText).Part("pullToRefresh.text");
        }
        tree.Add(new(Holder, Kind.Stack, Frame) { Y = pull });
        content(tree, Holder);
    }

    /// <param name="seconds">The frame time; negative measures it.</param>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref clock, seconds);
        if (tracking && (!enabled || !Ui.Exists(canvas, Frame)))
        {
            // The release never comes: let the content spring back.
            tracking = pulling = armed = false;
            target = Refreshing ? IndicatorHeight : 0;
        }
        if (pulling || pull == target) return;
        float next = pull + (target - pull) * Math.Min(1, dt * 12);
        if (MathF.Abs(next - target) < .5f) next = target;
        pull = next;
        Place(canvas);
        if (pull == target) Changed?.Invoke();
    }

    private void Place(WidgetCanvas canvas)
    {
        Ui.Place(canvas, Holder, y: pull);
        Ui.Place(canvas, Indicator, y: pull - IndicatorHeight);
    }

    private bool AtTop(WidgetCanvas canvas) => !canvas.TryGetScroll(scroll, out var metrics) || metrics.Offset <= .5f;

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        if (e.Id != Frame) return e.Id > first && e.Id < first + 16;
        switch (e.Type)
        {
            case EventType.PointerDown when !readOnly:
                tracking = true;
                pulling = false;
                baseY = e.Y;
                return true;
            case EventType.PointerMove when tracking:
            {
                if (!pulling)
                {
                    // A list scrolled away from its top scrolls first; the pull starts once it is back there.
                    if (!AtTop(canvas) || Refreshing) { baseY = e.Y; return true; }
                    if (e.Y - baseY < 6) { if (e.Y < baseY) baseY = e.Y; return true; }
                    pulling = true;
                    canvas.ClaimPointer(Frame);
                    baseY = e.Y - 6;
                }
                // The content follows the finger less and less the further it is pulled.
                float distance = Math.Max(0, e.Y - baseY);
                pull = distance < Threshold ? distance * .6f : Threshold * .6f + MathF.Sqrt(distance - Threshold) * 4;
                bool nowArmed = distance >= Threshold;
                if (nowArmed != armed || pull > 0 && !Ui.Exists(canvas, Indicator))
                {
                    armed = nowArmed;
                    Changed?.Invoke();
                }
                Place(canvas);
                return true;
            }
            case EventType.PointerUp when tracking:
                tracking = false;
                if (!pulling) return true;
                pulling = false;
                if (armed)
                {
                    armed = false;
                    Refreshing = true;
                    target = IndicatorHeight;
                    Refresh?.Invoke();
                }
                else target = Refreshing ? IndicatorHeight : 0;
                Changed?.Invoke();
                return true;
            default:
                return true;
        }
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        TextColor = p.MutedText;
        AccentColor = p.Accent;
        Changed?.Invoke();
    }
}
