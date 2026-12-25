using System;
using System.Collections.Generic;
using Funke;

/// <summary>A place to be, with at most one person sitting, lying or standing there.</summary>
public sealed class Place
{
    public readonly PlaceRow Row; public readonly Vector3 At, Facing; public Citizen? Taken;
    public Place(PlaceRow r) { Row = r; At = new Vector3(r.X, 0f, r.Z); float a = r.Yaw * Mathf.Deg2Rad; Facing = new Vector3(-MathF.Sin(a), 0f, -MathF.Cos(a)); }
}
/// <summary>One step of a way on foot, and the crossing it leads over, or none.</summary>
public readonly record struct Footstep(Vector3 To, Zebra? Over = null);

/// <summary>The footpaths while the game runs. Finds the way from one place to another.</summary>
public class PathMap : EntityScript
{
    public PathNet? Net;
    public static PathMap? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public Place[] Places { get; private set; } = Array.Empty<Place>();
    public Vector3[] Nodes { get; private set; } = Array.Empty<Vector3>();
    private List<(int To, float Length, int Zebra)>[] m_Next = Array.Empty<List<(int, float, int)>>();
    private float[] m_Cost = Array.Empty<float>(); private int[] m_Came = Array.Empty<int>(), m_Over = Array.Empty<int>();
    private readonly PriorityQueue<int, float> m_Todo = new();

    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnAwake()
    {
        if (Net is not { } net) return;
        Current = this; int n = net.Nodes.Count; Nodes = new Vector3[n]; m_Next = new List<(int, float, int)>[n]; m_Cost = new float[n]; m_Came = new int[n]; m_Over = new int[n];
        for (int i = 0; i < n; i++) { Nodes[i] = new Vector3(net.Nodes[i].X, 0f, net.Nodes[i].Y); m_Next[i] = new(); }
        foreach (PathEdge e in net.Edges) { float d = Vector3.Distance(Nodes[e.A], Nodes[e.B]); m_Next[e.A].Add((e.B, d, e.Zebra)); m_Next[e.B].Add((e.A, d, e.Zebra)); }
        Places = new Place[net.Places.Count]; for (int i = 0; i < Places.Length; i++) Places[i] = new Place(net.Places[i]);
    }
    public int Nearest(Vector3 p) { int best = 0; float d = float.MaxValue; for (int i = 0; i < Nodes.Length; i++) if (CarEyes.Flat(Nodes[i], p) is var e && e < d) { d = e; best = i; } return best; }

    /// <summary>The steps from one node to another, the first node included. False when there is no way.</summary>
    public bool Way(int from, int to, List<Footstep> way)
    {
        way.Clear(); Array.Fill(m_Cost, float.MaxValue); m_Todo.Clear(); m_Cost[from] = 0f; m_Came[from] = -1; Vector3 goal = Nodes[to]; m_Todo.Enqueue(from, CarEyes.Flat(Nodes[from], goal));
        // Looks first where the goal is: in the whole town that is a tenth of the work.
        while (m_Todo.TryDequeue(out int a, out float guess))
        {
            if (a == to) break;
            float cost = m_Cost[a]; if (guess > cost + CarEyes.Flat(Nodes[a], goal) + 0.01f) continue;
            foreach ((int b, float length, int zebra) in m_Next[a]) if (cost + length + (zebra >= 0 ? 8f : 0f) is var c && c < m_Cost[b]) { m_Cost[b] = c; m_Came[b] = a; m_Over[b] = zebra; m_Todo.Enqueue(b, c + CarEyes.Flat(Nodes[b], goal)); }
        }
        if (m_Cost[to] == float.MaxValue) return false;
        Zebra[]? zebras = RoadMap.Current?.Zebras;
        for (int i = to; i >= 0; i = m_Came[i]) way.Add(new Footstep(Nodes[i], m_Came[i] >= 0 && m_Over[i] >= 0 && zebras != null ? zebras[m_Over[i]] : null));
        way.Reverse(); return true;
    }
}
