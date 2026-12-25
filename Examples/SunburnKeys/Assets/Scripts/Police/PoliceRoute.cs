using System;
using System.Collections.Generic;
using Funke;

/// <summary>The way of a police car over the lanes of the town, without waiting for lights. Works for a real car and for one that is only a point on the road.</summary>
public sealed class PoliceRoute
{
    public Lane? Lane { get; private set; }
    public float S { get; private set; }
    public readonly List<Lane> Rest = new();
    private static int s_Asked;
    /// <summary>Metres from the car to its lane.</summary>
    public float Away { get; private set; }
    public Vector3 Point => Lane?.Point(S) ?? Vector3.Zero;
    public Vector3 Way => Lane?.Direction(S) ?? new Vector3(0f, 0f, 1f);
    /// <summary>Metres to the end of the way.</summary>
    public float Left { get { float d = (Lane?.Length ?? 0f) - S; foreach (Lane l in Rest) d += l.Length; return MathF.Max(0f, d - (m_Cut > 0f ? m_Cut : 0f)); } }
    private float m_Cut;

    public void Put(Lane lane, float s) { Lane = lane; S = s; Rest.Clear(); Away = 0f; m_Cut = 0f; }
    /// <summary>The road next to a point that leads this way, or any when it does not matter.</summary>
    public static Lane? Nearest(Vector3 p, Vector3? forward, out float at, out float away)
    {
        Lane? best = null; at = 0f; away = float.MaxValue; float good = float.MaxValue;
        foreach (Lane l in RoadMap.Current?.Lanes ?? Array.Empty<Lane>())
        {
            if (l.Kind != LaneKind.Road || l.Length < 12f || CarEyes.Flat(l.Point(l.Length * 0.5f), p) - l.Length * 0.5f > good) continue;
            float s = l.Near(p, out float d), cost = d + (forward is { } f ? (1f - Vector3.Dot(l.Direction(s), f)) * 7f : 0f); if (cost < good) { good = cost; best = l; at = s; away = d; }
        }
        return best;
    }
    /// <summary>Looks for the way to a point. One car a frame; the others ask again.</summary>
    public bool Find(Vector3 from, Vector3? forward, Vector3 goal)
    {
        if (s_Asked == Time.FrameCount || RoadMap.Current is not { } map) return false; s_Asked = Time.FrameCount;
        Lane? start = forward == null && Lane != null ? Lane : Nearest(from, forward, out _, out _), end = Nearest(goal, null, out float to, out _); if (start == null || end == null) return false;
        float at = start == Lane && forward == null ? S : start.Near(from, out _), best = float.MaxValue, enough = CarEyes.Flat(from, goal) * 1.4f + 50f;
        // They turn around, or stop on the other side of the road, when that is much shorter.
        Try(start, at, end, to, 0f); if (best > enough && end.Against is { } over) Try(start, at, over, over.Near(goal, out _), 15f);
        if (best > enough && start.Against is { } back) { float s = back.Near(from, out _); Try(back, s, end, to, 40f); if (best > enough && end.Against is { } both) Try(back, s, both, both.Near(goal, out _), 55f); }
        if (best == float.MaxValue) return false; Lane = m_Best.From; S = m_Best.At; Rest.Clear(); Rest.AddRange(m_Way); m_Cut = m_Best.Cut; return true;
        void Try(Lane a, float s, Lane b, float t, float more)
        {
            if (!map.Route(a, s, b, t, m_Try)) return; float d = more - s + a.Length - (b.Length - t); foreach (Lane l in m_Try) d += l.Length; if (d >= best) return; best = d; m_Way.Clear(); m_Way.AddRange(m_Try); m_Best = (a, s, b.Length - t);
        }
    }
    private readonly List<Lane> m_Try = new(), m_Way = new();
    private (Lane From, float At, float Cut) m_Best;
    /// <summary>A real car: where along the way it is now.</summary>
    public void Follow(Vector3 p) { if (Lane == null) return; S = Lane.Near(p, S, 14f, out float d); Away = d; Turn(1.5f); }
    /// <summary>A point: so many metres further.</summary>
    public void Move(float metres) { if (Lane == null) return; S += metres; Turn(0f); S = MathF.Min(S, Lane!.Length); }
    private void Turn(float early)
    {
        while (Rest.Count > 0 && Lane is { } l)
        {
            Lane next = Rest[0]; bool beside = next == l.Left || next == l.Right; if (!beside && S < l.Length - early) return;
            float over = MathF.Max(0f, S - l.Length); S = beside ? next.Near(l.Point(S), S * next.Length / l.Length, 25f, out _) : over; Lane = next; Rest.RemoveAt(0);
        }
    }
    public bool Done => Lane == null || Rest.Count == 0 && S > Lane.Length - MathF.Max(m_Cut, 2f);
    /// <summary>A point on the way, this many metres ahead.</summary>
    public Vector3 Ahead(float metres)
    {
        if (Lane is not { } l) return Vector3.Zero; float s = S + metres; int i = 0; while (s > l.Length && i < Rest.Count) { Lane next = Rest[i++]; if (next == l.Left || next == l.Right) { s = next.Near(l.Point(l.Length), out _); l = next; break; } s -= l.Length; l = next; }
        s = MathF.Min(s, l.Length); return l.Point(s);
    }
    /// <summary>How fast the next curves can be taken by somebody in a hurry.</summary>
    public float Limit(float v)
    {
        if (Lane is not { } l) return 10f; float reach = 14f + v * v / 22f, cap = l.Cap(MathF.Min(S, l.Length), MathF.Min(S + reach, l.Length), 0f, 9f), off = l.Length - S; for (int i = 0; i < Rest.Count && off < reach; i++) { cap = MathF.Min(cap, Rest[i].Cap(0f, MathF.Min(reach - off, Rest[i].Length), off, 9f)); off += Rest[i].Length; }
        return cap * 1.5f;
    }
}
