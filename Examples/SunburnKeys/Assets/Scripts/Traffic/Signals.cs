using System;
using System.Collections.Generic;
using Funke;

public enum Lamp { Red, Yellow, Green }

/// <summary>Traffic lights of all junctions. Groups take turns; one that nobody waits for is left out, so the highway keeps its green.</summary>
public class Signals : EntityScript
{
    [ToolTip("Seconds of green for: straight on, turning left, the side road.")] public List<float> Green = new() { 13f, 6f, 12f };
    public float Yellow = 2.2f, AllRed = 1.6f;
    [ToolTip("Green goes on at most this many seconds while nobody else waits.")] public float Longest = 60f;

    private sealed class Junction { public int Id, Group; public float Time; public readonly List<Lane>[] Lanes = { new(), new(), new() }; public readonly List<Zebra>[] Zebras = { new(), new(), new() }; public bool Ending; public Vector3 Middle; }
    private readonly List<Junction> m_All = new();
    public static Signals? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnStart()
    {
        if (RoadMap.Current is not { } map) return;
        foreach (Lane l in map.Lanes) if (l.Row.Rule == LaneRule.Light) { Junction j = Of(l.Row.Junction) ?? New(l); j.Lanes[l.Row.Group].Add(l); }
        foreach (Zebra z in map.Zebras) if (z.Lights >= 0) Of(z.Lights)?.Zebras[z.Group].Add(z);
    }
    private Junction? Of(int id) => m_All.Find(j => j.Id == id);
    private Junction New(Lane l) { Junction j = new() { Id = l.Row.Junction, Middle = l.Point(l.Length * 0.5f) }; m_All.Add(j); return j; }

    public override void OnUpdate()
    {
        foreach (Junction j in m_All)
        {
            j.Time += Time.DeltaTime; float green = Green[j.Group];
            if (!j.Ending) { if (j.Time < green) continue; if (Next(j) == j.Group && j.Time < Longest) continue; j.Ending = true; j.Time = 0f; }
            else if (j.Time >= Yellow + AllRed) { j.Group = Next(j); j.Ending = false; j.Time = 0f; }
        }
    }
    private static int Next(Junction j)
    {
        for (int k = 1; k <= 2; k++)
        {
            int g = (j.Group + k) % 3; foreach (Zebra z in j.Zebras[g]) if (z.Wanted) return g;
            foreach (Lane l in j.Lanes[g]) if (l.Origin != null) foreach (TownCar c in l.Origin.Cars) if (c.Route.Count > 0 && c.Route[0] == l && c.Lane.Length - c.S < 45f) return g;
            // The player waits for lights too, in whatever car.
            if (Player.Current?.Car is { } car) foreach (Lane l in j.Lanes[g]) if (l.Origin is { } o && Vector3.Distance(car.Position, o.Point(o.Length - 4f)) < 5f) return g;
        }
        return j.Ending ? 0 : j.Group;
    }
    public Lamp State(int junction, int group) => Of(junction) is not { } j ? Lamp.Green : j.Group != group ? Lamp.Red : !j.Ending ? Lamp.Green : j.Time < Yellow ? Lamp.Yellow : Lamp.Red;
    /// <summary>Can somebody still walk across who needs this many seconds?</summary>
    public bool Walk(int junction, int group, float seconds) => Of(junction) is not { } j || j.Group == group && !j.Ending && Green[group] + Yellow + AllRed - j.Time > seconds;
    public int Nearest(Vector3 at) { int best = -1; float d = float.MaxValue; foreach (Junction j in m_All) if (Vector3.Distance(at, j.Middle) is var e && e < d) { d = e; best = j.Id; } return best; }
}
