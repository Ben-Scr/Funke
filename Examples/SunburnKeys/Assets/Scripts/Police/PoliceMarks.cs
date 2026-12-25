using System;
using System.Collections.Generic;
using Funke;

/// <summary>What the maps show of the police: where they are and what they can see.</summary>
public static class PoliceMarks
{
    /// <summary>Range 0: they only know what the radio says.</summary>
    public readonly record struct Mark(Vector3 At, Vector3 Way, float Range, bool Air, bool Foot);
    private static readonly List<Mark> s_All = new();
    private static int s_Frame = -1;
    [ResetOnPlay] private static void Forget() { s_All.Clear(); s_Frame = -1; }
    /// <summary>Those on their rounds only show up while the player is wanted, or in a hot place.</summary>
    public static List<Mark> All
    {
        get
        {
            if (s_Frame == Time.FrameCount) return s_All; s_Frame = Time.FrameCount; s_All.Clear(); if (Wanted.Current is not { Rules: { } rules } w || w.Stars == 0 && w.Hots.Count == 0) return s_All; bool seen = w.State == Alert.Seen;
            foreach (PoliceCar c in Dispatch.Current?.Cars ?? new()) if (c.Aboard > 0 && (c.Job != Job.Round || c.Shown)) s_All.Add(new Mark(c.Position, c.Forward, c.Shown && !seen ? rules.CarSees : 0f, false, false));
            foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c is { Officer: not null, Body: not null } && c.Doing != Doing.Dead) s_All.Add(new Mark(c.Position, c.Facing, seen ? 0f : rules.FootSees, false, true));
            if (PoliceHelicopter.Current is { Here: true } h) s_All.Add(new Mark(h.Position, h.Forward, seen ? 0f : rules.AirSees, true, false)); return s_All;
        }
    }
    /// <summary>Changes when one of them has moved on the map.</summary>
    public static void Hash(ref HashCode h)
    {
        if (Wanted.Current is not { } w) return; h.Add(w.Stars); h.Add(w.State); h.Add(w.Hots.Count); if (w.Stars == 0 && w.Hots.Count == 0) return; if (w.State == Alert.Lost) h.Add((int)w.Radius); h.Add((int)(Time.RealtimeSinceStartup * 3f));
        foreach (Mark m in All) { h.Add((int)m.At.X); h.Add((int)m.At.Z); h.Add((int)(MapArt.Angle(m.Way) * 3f)); }
    }
    public static uint Color(Mark m) => (int)(Time.RealtimeSinceStartup * 3f) % 2 == 0 ? 0x5f8df5ffu : m.Air ? 0xfbf3dcffu : 0xe0504affu;
}
