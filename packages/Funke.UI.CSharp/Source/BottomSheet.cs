using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>
/// A panel that slides up from the bottom over a dimmed screen, like a phone's share sheet or a details panel. It
/// rests at one of its Detents (shares of the screen height); dragging its handle moves it between them, and a drag
/// down, a tap on the dimmed part or Escape closes it. Build it last inside a WidgetView's Build with a Stack covering
/// the screen as the overlay, pass every event to HandleEvent, call Update every frame and rebuild when Changed fires.
/// It uses the widget keys from <c>firstId</c> up to <c>firstId + 63</c>.
/// </summary>
public sealed class BottomSheet
{
    private readonly ulong first;
    private bool open, closing;
    private int detent;
    private double clock;
    private float closeTimer, height = 600, screen = 1080;
    private bool starting, dragging;
    private float grabY, dragOffset, velocity, lastY;
    private double lastTime;
    private ulong overlay;

    public BottomSheet(ulong firstId)
    {
        if (firstId == 0 || firstId > ulong.MaxValue - 64) throw new ArgumentOutOfRangeException(nameof(firstId));
        first = firstId;
        UiStrings.Track(this, static x => ((BottomSheet)x).Changed?.Invoke());
    }

    public event Action? Changed;
    /// <summary>Restyles the control's parts by class (see Funke-UI.md); null takes the tree's <see cref="WidgetTree.Styles"/>.</summary>
    public StyleSheet? Styles { get => styles; set { if (styles == value) return; styles = value; Changed?.Invoke(); } }
    private StyleSheet? styles;
    /// <summary>False dims the control and it takes no input.</summary>
    public bool Enabled { get => enabled; set { if (enabled == value) return; enabled = value; Changed?.Invoke(); } }
    /// <summary>The sheet cannot be dragged or dismissed by the user. Code can still change it.</summary>
    public bool ReadOnly { get => readOnly; set { if (readOnly == value) return; readOnly = value; Changed?.Invoke(); } }
    private bool enabled = true, readOnly;
    public event Action? Opened;
    /// <summary>The sheet finished closing.</summary>
    public event Action? Closed;
    /// <summary>The sheet settled at another detent: its index.</summary>
    public event Action<int>? DetentChanged;

    /// <summary>Adds the sheet's own widgets under its body.</summary>
    public ContentBuilder? Content { get; set; }
    /// <summary>Bold text under the handle; empty shows none.</summary>
    public string Title { get; set; } = "";
    /// <summary>Heights as shares of the overlay's height, lowest first.</summary>
    public List<float> Detents { get; } = [.5f, .92f];
    /// <summary>Wider screens center a sheet of at most this width.</summary>
    public float MaxWidth { get; set; } = 720;
    public float Radius { get; set; } = 24;
    public float Padding { get; set; } = 20;
    public float FontSize { get; set; } = 24;
    public float Duration { get; set; } = .3f;
    /// <summary>A drag down or a tap outside closes it; false keeps it open until Close.</summary>
    public bool Dismissible { get; set; } = true;
    public uint Background { get; set; } = 0x1a2232ff;
    public uint HandleColor { get; set; } = 0xffffff40;
    public uint TextColor { get; set; } = 0xeef2f8ff;

    public bool IsOpen => open && !closing;
    public int Detent => detent;
    private ulong Panel => first;
    private ulong Grip => first + 1;
    private ulong Body => first + 5;

    private void EnsureDetents()
    {
        if (Detents.Count == 0) Detents.Add(.5f);
    }

    public void Open(int detent = 0)
    {
        EnsureDetents();
        this.detent = Math.Clamp(detent, 0, Detents.Count - 1);
        if (open && !closing) { Changed?.Invoke(); return; }
        open = starting = true;
        closing = false;
        Changed?.Invoke();
        Opened?.Invoke();
    }

    public void Close()
    {
        if (!open || closing) return;
        closing = true;
        starting = true;
        closeTimer = Duration;
        Changed?.Invoke();
    }

    /// <summary>Moves an open sheet to another detent.</summary>
    public void SetDetent(int index)
    {
        EnsureDetents();
        index = Math.Clamp(index, 0, Detents.Count - 1);
        if (index == detent) return;
        detent = index;
        DetentChanged?.Invoke(index);
        Changed?.Invoke();
    }

    public void Build(WidgetTree tree, ulong overlay)
    {
        int start = tree.Count;
        BuildCore(tree, overlay);
        tree.ApplyStyles(start, styles);
        // Read-only is the container's alone: the controls inside are the app's.
        tree.ApplyState(start, enabled, false);
    }

    private void BuildCore(WidgetTree tree, ulong overlay)
    {
        ArgumentNullException.ThrowIfNull(tree);
        this.overlay = overlay;
        if (!open) return;
        EnsureDetents();
        detent = Math.Clamp(detent, 0, Detents.Count - 1);
        height = MathF.Round(screen * Math.Clamp(Detents[detent], .1f, 1));
        // The panel reaches past the bottom edge by its radius, so only its top corners show round.
        tree.Add(new(Panel, Kind.Column, overlay)
        {
            Options = Options.Modal, AlignX = .5f, AlignY = 1, Y = Radius, Width = 0, MaxWidth = MaxWidth, Height = height + Radius,
            Padding = 0, Background = Background, Radius = Radius, Foreground = TextColor,
            ShadowColor = 0x00000090, ShadowBlur = 30, ShadowY = -4
        }, "", Title.Length > 0 ? Title : UiStrings.Get("bottomSheet.name")).Part("bottomSheet");
        tree.Add(new(Grip, Kind.Column, Panel)
        {
            Height = Title.Length > 0 ? 34 + FontSize * 1.6f : 34, Padding = 12, Gap = 10,
            Options = Options.PointerEvents | Options.ExcludeSemantics
        });
        tree.Add(new(first + 2, Kind.Box, Grip) { Width = 44, Height = 5, AlignX = .5f, Radius = 2.5f, Background = HandleColor }).Part("bottomSheet.handle");
        if (Title.Length > 0)
            tree.Add(new(first + 3, Kind.Text, Grip) { Height = FontSize * 1.4f, FontSize = FontSize, Style = FontStyle.Bold }, Title).Part("bottomSheet.title");
        tree.Add(new(Body, Kind.Stack, Panel) { Padding = Padding, Options = Options.ClipChildren }).Part("bottomSheet.body");
        Content?.Invoke(tree, Body);
        tree.Add(new(first + 6, Kind.Spacer, Panel) { Height = Radius });
    }

    /// <param name="seconds">The frame time; negative measures it.</param>
    public void Update(WidgetCanvas canvas, float seconds = -1)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        float dt = Ui.Step(ref clock, seconds);
        if (dragging && (!open || !enabled || !Ui.Exists(canvas, Grip)))
        {
            // The release never comes: back to the detent.
            dragging = false;
            if (IsOpen && Ui.Exists(canvas, Panel)) Ui.Pose(canvas, Panel, AnimationChannels.Y, 0, Duration * .7f, Curve.EaseOut);
        }
        if (!open) return;
        // Detents are shares of the overlay's height.
        if (!dragging && canvas.TryGetBounds(overlay, out var area) && area.Height > 0 && MathF.Abs(area.Height - screen) > .5f)
        {
            screen = area.Height;
            Changed?.Invoke();
        }
        if (starting && Ui.Exists(canvas, Panel))
        {
            starting = false;
            if (closing) Ui.Pose(canvas, Panel, AnimationChannels.Y, height + Radius + 40, Duration * .8f, Curve.EaseIn);
            else
            {
                Ui.Pose(canvas, Panel, AnimationChannels.Y, height + Radius);
                Ui.Pose(canvas, Panel, AnimationChannels.Y, 0, Duration, Curve.EaseOut);
            }
        }
        if (closing)
        {
            closeTimer -= dt;
            if (closeTimer <= 0)
            {
                open = closing = false;
                Changed?.Invoke();
                Closed?.Invoke();
            }
        }
    }

    public bool HandleEvent(WidgetCanvas canvas, in WidgetEvent e)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!enabled) return false;
        switch (e.Type)
        {
            case EventType.Cancel when e.Id == Panel:
                if (Dismissible && !readOnly) Close();
                return true;
            case EventType.PointerDown when e.Id == Grip && IsOpen && !readOnly:
                canvas.ClaimPointer(Grip);
                dragging = true;
                grabY = lastY = e.Y;
                dragOffset = velocity = 0;
                lastTime = Ui.Now;
                return true;
            case EventType.PointerMove when e.Id == Grip && dragging:
            {
                float offset = e.Y - grabY;
                // Upward the sheet resists: it cannot leave its tallest detent far behind.
                dragOffset = offset >= 0 ? offset : -MathF.Sqrt(-offset) * 4;
                double now = Ui.Now;
                if (now - lastTime > 1e-4) velocity = velocity * .5f + (float)((e.Y - lastY) / (now - lastTime)) * .5f;
                lastY = e.Y;
                lastTime = now;
                Ui.Pose(canvas, Panel, AnimationChannels.Y, dragOffset);
                return true;
            }
            case EventType.PointerUp when e.Id == Grip && dragging:
            {
                dragging = false;
                if (Ui.Now - lastTime > .1) velocity = 0; // held still before letting go
                float moved = e.Y - grabY;
                // The detent nearest to where the sheet was let go, nudged by a fast flick.
                float released = height - moved - velocity * .15f;
                EnsureDetents();
                int best = 0;
                for (int i = 1; i < Detents.Count; ++i)
                    if (MathF.Abs(Detents[i] * screen - released) < MathF.Abs(Detents[best] * screen - released)) best = i;
                if (Dismissible && released < Detents[0] * screen * .55f)
                {
                    closing = true;
                    closeTimer = Duration * .8f;
                    Ui.Pose(canvas, Panel, AnimationChannels.Y, height + Radius + 40, Duration * .8f, Curve.EaseOut);
                    Changed?.Invoke();
                    return true;
                }
                if (best != detent)
                {
                    // The rebuilt panel has the new height; it starts where the finger left it and settles.
                    float shown = height - Math.Max(0, moved);
                    detent = best;
                    float next = MathF.Round(screen * Detents[best]);
                    Ui.Pose(canvas, Panel, AnimationChannels.Y, next - shown);
                    Ui.Pose(canvas, Panel, AnimationChannels.Y, 0, Duration, Curve.EaseOut);
                    DetentChanged?.Invoke(best);
                    Changed?.Invoke();
                }
                else Ui.Pose(canvas, Panel, AnimationChannels.Y, 0, Duration * .7f, Curve.EaseOut);
                return true;
            }
            default:
                return e.Id >= first && e.Id < first + 64;
        }
    }

    /// <summary>Takes the palette's colors, for a light or dark look.</summary>
    public void Apply(UiPalette p)
    {
        ArgumentNullException.ThrowIfNull(p);
        Background = p.Panel;
        HandleColor = Ui.Fade(p.MutedText, 0x80);
        TextColor = p.Text;
        Changed?.Invoke();
    }
}
