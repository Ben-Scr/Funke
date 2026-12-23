using System;
using System.Diagnostics;

namespace Funke.UI.Widgets;

/// <summary>Adds widgets under <paramref name="content"/>: a page, a sheet's body, a swipe row's face.</summary>
public delegate void ContentBuilder(WidgetTree tree, ulong content);

internal static class Ui
{
    private static readonly Stopwatch s_Clock = Stopwatch.StartNew();
    public static double Now => s_Clock.Elapsed.TotalSeconds;
    public static uint Fade(uint color, uint alpha) => color & 0xffffff00 | alpha;

    /// <summary>The text's first characters and "…" when it is longer; an emoji is never cut in half.</summary>
    public static string Shorten(string text, int length) =>
        text.Length <= length ? text : text[..(char.IsHighSurrogate(text[length - 1]) ? length - 1 : length)] + "…";

    /// <summary>Seconds since the last call, from the caller's value when it gives one.</summary>
    public static float Step(ref double last, float seconds)
    {
        double now = Now;
        float step = seconds >= 0 ? seconds : last == 0 ? 0 : (float)Math.Min(now - last, .1);
        last = now;
        return step;
    }

    // Widgets moved or scrolled out of sight have no bounds but still exist, so these ask the canvas directly and
    // skip only widgets that are gone.
    /// <summary>Moves a widget's local offset without a rebuild.</summary>
    public static void Place(WidgetCanvas canvas, ulong id, float? x = null, float? y = null)
    {
        try
        {
            var geometry = canvas.GetGeometry(id);
            if (x is { } left) geometry.X = left;
            if (y is { } top) geometry.Y = top;
            canvas.SetGeometry(id, geometry);
        }
        catch (ArgumentException) { }
    }

    /// <summary>A number with as many decimals as the step needs, at least two and at most six.</summary>
    public static string StepText(double value, double step, bool thousands = false)
    {
        int decimals = 2;
        for (double scaled = Math.Abs(step) * 100; decimals < 6 && Math.Abs(scaled - Math.Round(scaled)) > 1e-6; scaled *= 10) ++decimals;
        return value.ToString((thousands ? "#,0." : "0.") + new string('#', decimals), System.Globalization.CultureInfo.InvariantCulture);
    }

    public static bool Exists(WidgetCanvas canvas, ulong id)
    {
        try { canvas.GetGeometry(id); return true; }
        catch (ArgumentException) { return false; }
    }

    public static void Pose(WidgetCanvas canvas, ulong id, AnimationChannels channel, float value, float duration = 0, Curve easing = Curve.Smooth)
    {
        if (!Exists(canvas, id)) return;
        var to = new WidgetPose();
        if (channel == AnimationChannels.X) to.X = value;
        else if (channel == AnimationChannels.Y) to.Y = value;
        else if (channel == AnimationChannels.Opacity) to.Opacity = value;
        canvas.Animate(id, new WidgetAnimation { To = to, Duration = duration, Easing = easing, Channels = channel });
    }
}

/// <summary>Steps once on press, then again and again while held, faster over time.</summary>
internal sealed class Repeater
{
    private Action? step;
    private double next, interval;
    // A press that stepped already; its Click, which follows the release, must not step again.
    public bool Pressed;

    public void Start(Action action)
    {
        step = action;
        Pressed = true;
        interval = .09;
        next = Ui.Now + .45;
        action();
    }

    public void Stop() => step = null;

    public void Tick()
    {
        // The click of a released press comes before the next tick; a press that ended elsewhere has none.
        if (step is null) { Pressed = false; return; }
        if (Ui.Now < next) return;
        step();
        interval = Math.Max(.03, interval * .9);
        next = Ui.Now + interval;
    }
}

/// <summary>Where a picker's popover opens: under its button, or above it when it does not fit below.</summary>
internal sealed class PopupAnchor
{
    public bool Open;
    public ulong Overlay;
    public float X, Y;

    public void Place(WidgetCanvas canvas, ulong button, float width, float height)
    {
        if (!canvas.TryGetBounds(button, out var anchor)) return;
        canvas.TryGetBounds(Overlay, out var area);
        X = Math.Clamp(anchor.X - area.X, 0, Math.Max(0, area.Width - width));
        Y = anchor.Y + anchor.Height + 8 - area.Y;
        if (area.Height > 0 && Y + height > area.Height && anchor.Y - area.Y - 8 - height >= 0) Y = anchor.Y - area.Y - 8 - height;
    }

    public Widget Panel(ulong id, float width, uint background, uint border)
    {
        return new Widget(id, Kind.Column, Overlay)
        {
            Options = Options.Popover, X = X, Y = Y, Width = width, Height = -1, ZIndex = 3000, Background = background,
            BorderWidth = 1, BorderColor = border, ShadowColor = 0x00000090, ShadowBlur = 24, ShadowY = 8, Radius = 16
        };
    }
}
