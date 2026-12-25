using System.Collections.Generic;
using Funke;

/// <summary>Where the player wants to go: a mark set on the map, with the way along the streets. A goal of a conversation goes before it.</summary>
public static class Waypoint
{
    public static Vector3? Mark { get; private set; }
    public static Vector3? At => Talks.Current?.Goal ?? Mark;
    /// <summary>Points along the streets from the player to the mark.</summary>
    public static readonly List<Vector3> Way = new();
    private static readonly List<Lane> s_Lanes = new();
    private static float s_Next;
    [ResetOnPlay] private static void Forget() { Mark = null; Way.Clear(); s_Next = 0f; }
    public static void Set(Vector3? to) { Mark = to; s_Next = 0f; Way.Clear(); }

    /// <summary>Once a frame.</summary>
    public static void Tick()
    {
        if (Player.Current is not { } p) return;
        if (Mark is { } m && CarEyes.Flat(m, p.Position) < 12f) { Set(null); Sfx.Play("Bell", 0.5f); }
        if (At is not { } to) { Way.Clear(); return; }
        if (Time.RealtimeSinceStartup < s_Next) return; s_Next = Time.RealtimeSinceStartup + 1f; Find(p, to);
    }
    private static void Find(Player p, Vector3 to)
    {
        Way.Clear(); if (RoadMap.Current is not { } map) return;
        Vector3? along = p.Car is { } c && c.Velocity.Length() > 2f ? c.Forward : null; if (Nearest(map, p.Position, along) is not { } from || Nearest(map, to, null) is not { } goal || !map.Route(from.Lane, from.S, goal.Lane, goal.S, s_Lanes)) return;
        for (int i = 0; i < s_Lanes.Count; i++) { Lane l = s_Lanes[i]; float s = i == 0 ? from.S : 0f, end = i == s_Lanes.Count - 1 ? goal.S : l.Length; for (; s < end; s += 3f) Way.Add(l.Point(s)); }
    }
    private static (Lane Lane, float S)? Nearest(RoadMap map, Vector3 p, Vector3? along)
    {
        (Lane, float)? best = null; float near = float.MaxValue;
        foreach (Lane l in map.Lanes) { if (l.Kind == LaneKind.Park) continue; float s = l.Near(p, out float away); if (along is { } a) { Vector3 d = l.Direction(s); if (d.X * a.X + d.Z * a.Z < 0f) away += 25f; } if (away < near) { near = away; best = (l, s); } }
        return best;
    }
}
