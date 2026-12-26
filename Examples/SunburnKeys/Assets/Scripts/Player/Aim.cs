using System;
using Funke;

/// <summary>What the player points at. People and cars near the cursor are aimed at exactly, because they are only a few texels wide.</summary>
public static class Aim
{
    private const float k_Chest = 1.15f;
    public static Vector3 At(Vector2 mouse, float help, PersonHealth self, CarBody? own)
    {
        if (PixelCamera.Current is not { } view) return Vector3.Zero;
        Vector2 at = mouse / view.PixelSize; Vector3 best = view.FromScreen(at, k_Chest); float near = help;
        foreach (PersonHealth h in PersonHealth.All) if (h != self && !h.Dead && h.Entity.IsEnabled) { Vector3 p = h.Position + new Vector3(0f, h.Fall is { IsDown: true } ? 0.4f : k_Chest, 0f); float d = (view.ToScreen(p) - at).Length(); if (d < near) { near = d; best = p; } }
        if (near < help) return best;
        if (PoliceHelicopter.Current is { Here: true, Falls: false } sky && (view.ToScreen(sky.Middle) - at).Length() < sky.Size / view.Texel) return sky.Middle;
        // A car: the shot goes where the cursor is, at the height of its doors.
        foreach (CarBody c in CarBody.All) if (c != own && c.Entity.IsEnabled) { Vector3 p = view.FromScreen(at, c.Position.Y + 0.85f); if (c.Distance(p) < 0.4f) return p; }
        return best;
    }
    /// <summary>For a thumb: the nearest person who is not hidden. front: how far in front, 1 is straight ahead and -1 anywhere.</summary>
    public static Vector3? Nearest(Vector3 from, Vector3 way, float front, PersonHealth? self)
    {
        Vector3? best = null; float near = 16f;
        foreach (PersonHealth h in PersonHealth.All) if (h != self && !h.Dead && h.Entity.IsEnabled) { Vector3 p = h.Position + new Vector3(0f, k_Chest, 0f), d = p - from; d.Y = 0f; float l = d.Length(); if (l > 0.3f && l < near && Vector3.Dot(d / l, way) > front && !Steer.Blocked(from, p)) { near = l; best = p; } }
        return best;
    }
    /// <summary>For the stick: whoever stands closest to this direction.</summary>
    public static Vector3 Along(Vector3 from, Vector3 way, float far, PersonHealth? self, CarBody? own)
    {
        Vector3 best = from + way * far + new Vector3(0f, k_Chest, 0f); float good = 0.93f;
        void Try(Vector3 p) { Vector3 d = p - from; d.Y = 0f; float l = d.Length(); if (l is < 0.5f or > 28f) return; float fit = Vector3.Dot(d / l, way) - l * 0.0012f; if (fit > good && !Steer.Blocked(from, p)) { good = fit; best = p; } }
        foreach (PersonHealth h in PersonHealth.All) if (h != self && !h.Dead && h.Entity.IsEnabled) Try(h.Position + new Vector3(0f, k_Chest, 0f));
        if (PoliceHelicopter.Current is { Here: true, Falls: false } sky && CarEyes.Flat(sky.Middle, from) is var gap && gap < 34f) { Vector3 d = sky.Middle - from; d.Y = 0f; if (gap < 2f || Vector3.Dot(d / gap, way) > good) return sky.Middle; }
        foreach (CarBody c in CarBody.All) if (c != own && c.Driven && c.Entity.IsEnabled) Try(c.Position + new Vector3(0f, 0.85f, 0f));
        return best;
    }
}
