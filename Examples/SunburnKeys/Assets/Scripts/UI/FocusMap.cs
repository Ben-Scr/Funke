using System;
using System.Collections.Generic;
using Funke;
using Funke.UI.Widgets;

/// <summary>Moves the ring of a menu where the arrow points. On its own the interface only steps from one button to the next.</summary>
public static class FocusMap
{
    private static readonly (KeyCode Key, GamepadButton Button, Vector2 Way)[] s_Ways = { (KeyCode.Up, GamepadButton.DPadUp, new(0f, -1f)), (KeyCode.Down, GamepadButton.DPadDown, new(0f, 1f)), (KeyCode.Left, GamepadButton.DPadLeft, new(-1f, 0f)), (KeyCode.Right, GamepadButton.DPadRight, new(1f, 0f)) };
    /// <summary>The direction pressed in this frame, y down.</summary>
    public static Vector2 Pressed { get { foreach ((KeyCode k, GamepadButton b, Vector2 way) in s_Ways) if (Input.GetKeyDown(k) || Input.GetGamepadButtonDown(b)) return way; return Vector2.Zero; } }

    /// <summary>The nearest of these widgets in a direction. Up and down go round at the ends; otherwise it stays.</summary>
    public static ulong Next(WidgetCanvas canvas, IEnumerable<ulong> all, ulong from, Vector2 way)
    {
        if (!canvas.TryGetBounds(from, out WidgetRect a)) return from;
        ulong best = 0, round = 0; float least = float.MaxValue, far = float.MaxValue;
        foreach (ulong id in all)
        {
            if (id == from || !canvas.TryGetBounds(id, out WidgetRect b) || b.Width <= 0f) continue;
            float dx = b.X + b.Width * 0.5f - a.X - a.Width * 0.5f, dy = b.Y + b.Height * 0.5f - a.Y - a.Height * 0.5f, along = dx * way.X + dy * way.Y;
            bool flat = way.X != 0f; float aside = MathF.Abs(flat ? dy : dx), gap = MathF.Max(0f, aside - (flat ? a.Height + b.Height : a.Width + b.Width) * 0.5f), side = gap * 4f + aside * 0.15f;
            if (flat && gap > 0f) continue;
            if (along > 4f) { if (along + side < least) { least = along + side; best = id; } } else if (!flat && along + side < far) { far = along + side; round = id; }
        }
        return best != 0 ? best : round != 0 ? round : from;
    }
}
