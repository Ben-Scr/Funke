using System;
using System.Collections.Generic;
using Funke;

/// <summary>A zebra crossing: who walks on it, who waits, and which cars have to stop.</summary>
public sealed class Zebra
{
    private sealed class Foot { public Vector3 At; public float Way; public bool Walks; public object Who = null!; }
    public readonly Vector3 A, B; public readonly int Lights, Group; public readonly float Length;
    private readonly List<(Lane Lane, float S, float T)> m_Lanes = new();
    private readonly List<Foot> m_People = new();

    public Zebra(ZebraRow r) { A = new Vector3(r.AX, 0f, r.AZ); B = new Vector3(r.BX, 0f, r.BZ); Lights = r.Lights; Group = r.Group; Length = Vector3.Distance(A, B); }
    public void Add(Lane lane, float s) => m_Lanes.Add((lane, s, Along(lane.Point(s))));
    private float Along(Vector3 p) => Mathf.Clamp(Vector3.Dot(new Vector3(p.X, 0f, p.Z) - A, B - A) / Length, 0f, Length);
    public bool Wanted { get { foreach (Foot f in m_People) if (!f.Walks) return true; return false; } }

    /// <summary>Somebody stands before it or walks on it. to: the end he walks towards.</summary>
    public void Step(object who, Vector3 at, Vector3 to, bool walks)
    {
        Foot? f = m_People.Find(p => p.Who == who); if (f == null) m_People.Add(f = new Foot { Who = who });
        f.At = at; f.Way = MathF.Sign(Along(to) - Along(at)); f.Walks = walks;
    }
    public void Leave(object who) => m_People.RemoveAll(p => p.Who == who);

    /// <summary>Must a car on this lane let somebody cross?</summary>
    public bool Stops(Lane lane)
    {
        if (m_People.Count == 0) return false;
        foreach ((Lane l, _, float t) in m_Lanes) if (l == lane) foreach (Foot f in m_People)
        {
            if (!f.Walks && Lights >= 0) continue;
            float left = (t - Along(f.At)) * f.Way; if (left > -1.7f && left < (f.Walks ? 7.5f : 11f)) return true;
        }
        return false;
    }
    /// <summary>Is it safe to step onto it now?</summary>
    public bool Free(float seconds)
    {
        if (Lights >= 0) return Signals.Current?.Walk(Lights, Group, seconds) ?? true;
        foreach ((Lane lane, float s, _) in m_Lanes)
        {
            foreach (TownCar c in lane.Cars) if (Comes(c, s - c.S)) return false;
            if (lane.Origin != null) foreach (TownCar c in lane.Origin.Cars) if (c.Route.Count > 0 && c.Route[0] == lane && Comes(c, s + c.Exit - c.S)) return false;
        }
        return true;
    }
    private static bool Comes(TownCar c, float d) => d > -c.Half - 1.2f && d < c.Half + 1.5f + (c.Speed < 1.2f ? 0f : c.Speed * 2.4f);
}
