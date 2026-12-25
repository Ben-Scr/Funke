using System.Collections.Generic;
using Funke;

/// <summary>Short words above a person or a car. ShoutView draws them.</summary>
public static class Speech
{
    public sealed class Line { public Entity Who = null!; public string Text = ""; public float Left; }
    public static readonly List<Line> All = new();
    [ResetOnPlay] private static void Forget() => All.Clear();
    /// <summary>Somebody right beside them has just begun to talk: two boxes on top of each other cannot be read.</summary>
    private static bool Crowded(Entity who) { if (who.Transform3D is not { } t) return false; foreach (Line l in All) if (l.Who != who && l.Left > 0.9f && l.Who?.Transform3D is { } o && CarEyes.Flat(o.WorldPosition, t.WorldPosition) < 5f) return true; return false; }
    /// <summary>At most three at a time; the oldest makes room.</summary>
    public static void Say(Entity? who, string text, float seconds = 1.9f) { if (who == null || Crowded(who)) return; All.RemoveAll(l => l.Who == who); if (All.Count > 2) All.RemoveAt(0); All.Add(new Line { Who = who, Text = text, Left = seconds }); }
}
