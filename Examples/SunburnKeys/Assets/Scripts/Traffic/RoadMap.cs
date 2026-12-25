using System;
using System.Collections.Generic;
using Funke;

/// <summary>A place to park, with the ways in and out.</summary>
public sealed class Spot
{
    public readonly SpotRow Row; public readonly Lane Lane, Enter, Back, Joins; public readonly Lane? Out; public readonly Vector3 At; public readonly List<Vector3> Steps = new();
    /// <summary>Who stands there or is on the way to it.</summary>
    public TownCar? Taken;
    public Spot(SpotRow r, Lane[] lanes, List<Vector2> steps)
    {
        Row = r; Lane = lanes[r.Lane]; Enter = lanes[r.Enter]; Back = lanes[r.Back]; Out = r.Out >= 0 ? lanes[r.Out] : null; Joins = lanes[r.Joins]; At = new Vector3(r.X, 0f, r.Z);
        for (int i = 0; i < r.StepCount; i++) Steps.Add(new Vector3(steps[r.FirstStep + i].X, 0f, steps[r.FirstStep + i].Y));
    }
}

/// <summary>The roads while the game runs. Knows every lane and finds the way from one place to another.</summary>
public class RoadMap : EntityScript
{
    public RoadNet? Net;
    public static RoadMap? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public Lane[] Lanes { get; private set; } = Array.Empty<Lane>();
    public Spot[] Spots { get; private set; } = Array.Empty<Spot>();
    public Zebra[] Zebras { get; private set; } = Array.Empty<Zebra>();
    private readonly Dictionary<int, TownCar> m_Lots = new();
    private float[] m_Cost = Array.Empty<float>(); private Lane?[] m_Came = Array.Empty<Lane?>();
    private readonly PriorityQueue<Lane, float> m_Todo = new();

    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnAwake()
    {
        if (Net is not { } net) return;
        Current = this; Lane[] l = Lanes = new Lane[net.Lanes.Count]; Lane? At(int i) => i >= 0 ? l[i] : null;
        for (int i = 0; i < l.Length; i++) l[i] = new Lane(i, net.Lanes[i], net.Points);
        List<Lane.Crossing>[] cross = new List<Lane.Crossing>[l.Length];
        foreach (ConflictRow c in net.Conflicts) (cross[c.Lane] ??= new()).Add(new Lane.Crossing(l[c.Other], c));
        foreach (Lane a in l)
        {
            LaneRow r = a.Row; a.Origin = At(r.Origin); a.Left = At(r.Left); a.Right = At(r.Right); a.Against = At(r.Against); a.Next = new Lane[r.NextCount];
            for (int i = 0; i < r.NextCount; i++) a.Next[i] = l[net.Next[r.FirstNext + i]];
            if (cross[a.Id] is { } list) a.Crossings = list.ToArray();
        }
        Spots = new Spot[net.Spots.Count];
        for (int i = 0; i < Spots.Length; i++)
        {
            Spot s = Spots[i] = new Spot(net.Spots[i], l, net.Steps); float clear = 0f; while (clear < s.Enter.Length && (s.Lane.Near(s.Enter.Point(clear), out float e), e).e < 2.5f) clear += 0.3f; s.Lane.Branches.Add(new Lane.Branch(s.Enter, s.Row.S, true, clear + 2.5f)); Lane last = s.Out ?? s.Back; s.Joins.Branches.Add(new Lane.Branch(last, s.Row.At, false, 0f));
            float h = 0f; while (h < last.Length && (s.Joins.Near(last.Point(h), out float d), d).d > 5.4f) h += 0.4f; last.Hold = MathF.Max(h, 0.2f);
        }
        Zebras = new Zebra[net.Zebras.Count]; for (int i = 0; i < Zebras.Length; i++) Zebras[i] = new Zebra(net.Zebras[i]);
        foreach (CrossedRow c in net.Crossed) { Zebras[c.Zebra].Add(l[c.Lane], c.S); l[c.Lane].Zebras.Add((Zebras[c.Zebra], c.S)); }
        m_Cost = new float[l.Length]; m_Came = new Lane?[l.Length];
    }

    /// <summary>One car at a time moves in a car park. True when it is this one's turn.</summary>
    public bool Claim(int lot, TownCar car) { if (m_Lots.TryGetValue(lot, out TownCar? who) && who != car) return false; m_Lots[lot] = car; return true; }
    public void Release(int lot, TownCar car) { if (m_Lots.TryGetValue(lot, out TownCar? who) && who == car) m_Lots.Remove(lot); }

    /// <summary>The lanes from one lane to another, without the first. Neighbours in it mean: change lanes. Empty when there is no way.</summary>
    public bool Route(Lane from, float at, Lane to, float goal, List<Lane> way, float room = 4f)
    {
        way.Clear(); if (from == to && at < goal - room) return true;
        Array.Fill(m_Cost, float.MaxValue); Array.Clear(m_Came); m_Todo.Clear(); bool first = true;
        void Try(Lane? b, Lane a, float cost) { if (b == null || cost >= m_Cost[b.Id]) return; m_Cost[b.Id] = cost; m_Came[b.Id] = a; m_Todo.Enqueue(b, cost); }
        m_Todo.Enqueue(from, 0f);
        while (m_Todo.TryDequeue(out Lane? a, out float cost))
        {
            if (a == to && !first) break;
            if (!first && cost > m_Cost[a.Id]) continue;
            float begin = first ? at : 0f, left = a.Length - begin; first = false;
            foreach (Lane b in a.Next) Try(b, a, cost + left / a.Row.Limit + (b.Kind == LaneKind.Turn ? b.Row.Side < 0 ? 5f : 2f : 0f));
            if (a.Kind == LaneKind.Road && left > 40f) { Beside(a.Left); Beside(a.Right); }
            // Changing over takes some road, so a goal that comes too soon is reached on another way.
            void Beside(Lane? b) { if (b != to || goal > begin + 45f) Try(b, a, cost + 2f); }
        }
        if (m_Came[to.Id] == null) return false;
        Lane step = to; do { way.Add(step); step = m_Came[step.Id]!; } while (step != from && way.Count < 200);
        way.Reverse(); return true;
    }
}
