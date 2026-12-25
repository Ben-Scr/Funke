using System;
using System.Collections.Generic;
using Funke;

/// <summary>One lane while the game runs: where it goes, how fast its curves can be driven, and who is on it.</summary>
public sealed class Lane
{
    public readonly struct Crossing { public readonly Lane Other; public readonly float From, To, OtherFrom, OtherTo; public readonly Clash How; public Crossing(Lane other, ConflictRow r) { Other = other; From = r.From; To = r.To; OtherFrom = r.OtherFrom; OtherTo = r.OtherTo; How = r.How; } }
    /// <summary>A way into or out of a parking place that begins or ends on this lane.</summary>
    /// Clear: how far in a car must be so that its tail does not stand on the lane any more.
    public readonly record struct Branch(Lane Way, float At, bool Leaves, float Clear);

    public readonly int Id; public readonly LaneRow Row; public readonly float Length;
    public Lane? Origin, Left, Right, Against;
    public Lane[] Next = Array.Empty<Lane>();
    public Crossing[] Crossings = Array.Empty<Crossing>();
    public readonly List<Branch> Branches = new();
    public readonly List<(Zebra Zebra, float At)> Zebras = new();
    /// <summary>Who is on it, and who has decided to drive in next.</summary>
    public readonly List<TownCar> Cars = new(), Booked = new();
    /// <summary>On the way out of a parking place: where a car waits for a gap.</summary>
    public float Hold;
    public LaneKind Kind => Row.Kind;

    private readonly Vector3[] m_Points; private readonly float[] m_At, m_Caps;
    /// <summary>Sideways push that drivers like, in m/s².</summary>
    private const float Comfort = 4.6f;

    public Lane(int id, LaneRow row, List<Vector2> points)
    {
        Id = id; Row = row; int n = row.Count; m_Points = new Vector3[n]; m_At = new float[n]; m_Caps = new float[n];
        for (int i = 0; i < n; i++) { Vector2 p = points[row.First + i]; m_Points[i] = new Vector3(p.X, 0f, p.Y); if (i > 0) m_At[i] = m_At[i - 1] + Vector3.Distance(m_Points[i], m_Points[i - 1]); }
        Length = m_At[^1];
        for (int i = 0; i < n; i++)
        {
            int a = Math.Max(0, i - 2), b = Math.Min(n - 1, i + 2); m_Caps[i] = row.Limit; if (b - a < 2) continue;
            Vector3 u = m_Points[i] - m_Points[a], v = m_Points[b] - m_Points[i]; float turn = MathF.Abs(MathF.Atan2(u.X * v.Z - u.Z * v.X, Vector3.Dot(u, v))), arc = (m_At[b] - m_At[a]) * 0.5f;
            if (turn > 0.005f) m_Caps[i] = Mathf.Clamp(MathF.Sqrt(Comfort * arc / turn), 2.2f, row.Limit);
        }
    }
    private int Find(float s) { int lo = 0, hi = m_At.Length - 2; while (lo < hi) { int m = (lo + hi + 1) / 2; if (m_At[m] <= s) lo = m; else hi = m - 1; } return lo; }
    public Vector3 Point(float s) { int i = Find(s); return Vector3.Lerp(m_Points[i], m_Points[i + 1], Mathf.Clamp01((s - m_At[i]) / MathF.Max(m_At[i + 1] - m_At[i], 1e-4f))); }
    public Vector3 Direction(float s) { int i = Find(s); return (m_Points[i + 1] - m_Points[i]).Normalized(); }
    /// <summary>The speed at which a car can be here and still take every curve up to the end, plus the distance it has until s.</summary>
    public float Cap(float s, float to, float before, float brakes)
    {
        float best = float.MaxValue; for (int i = Find(s); i < m_At.Length && m_At[i] <= to + 1f; i++) { float d = MathF.Max(0f, m_At[i] - s) + before; best = MathF.Min(best, MathF.Sqrt(m_Caps[i] * m_Caps[i] + 2f * brakes * d)); }
        return best;
    }
    /// <summary>The station nearest to a point, searched around one that is known.</summary>
    public float Near(Vector3 p, float around, float window, out float away)
    {
        float best = float.MaxValue, at = around; int i = Find(MathF.Max(0f, around - window));
        for (; i < m_At.Length - 1 && m_At[i] <= around + window; i++)
        {
            Vector3 a = m_Points[i], d = m_Points[i + 1] - a; float dx = p.X - a.X, dz = p.Z - a.Z, len = d.X * d.X + d.Z * d.Z, t = Mathf.Clamp01((dx * d.X + dz * d.Z) / MathF.Max(len, 1e-6f)); float ex = dx - d.X * t, ez = dz - d.Z * t, e = ex * ex + ez * ez;
            if (e < best) { best = e; at = m_At[i] + (m_At[i + 1] - m_At[i]) * t; }
        }
        away = MathF.Sqrt(best); return at;
    }
    public float Near(Vector3 p, out float away) => Near(p, Length * 0.5f, Length, out away);
}
