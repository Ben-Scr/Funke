using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using Funke;

/// <summary>For tests: real milliseconds of every frame, and what the loader did in it.</summary>
public class FrameProbe : EntityScript
{
    public static FrameProbe? Current { get; private set; }
    private readonly List<(double Ms, string Note)> m_Frames = new();
    private long m_Then; private int m_Collected, m_Full, m_Middle; private double m_Pause; private long m_Bytes; private float m_Fastest; private string m_Note = "";

    public override void OnAwake() { Current = this; m_Bytes = GC.GetTotalAllocatedBytes(); SceneManager.SceneLoaded += Came; SceneManager.SceneUnloaded += Went; }
    public override void OnDestroy() { SceneManager.SceneLoaded -= Came; SceneManager.SceneUnloaded -= Went; if (Current == this) Current = null; }
    private void Came(Scene s) => m_Note += $" +{s.Name}";
    private void Went(Scene s) => m_Note += $" -{s.Name}";
    public void Restart() { m_Frames.Clear(); m_Then = 0; if (TownLoader.Current is { } t) { t.Slowest = 0f; t.Nearest = 999f; } m_Fastest = 0f; m_Bytes = GC.GetTotalAllocatedBytes(); }

    public override void OnUpdate()
    {
        long now = Stopwatch.GetTimestamp(); int collected = GC.CollectionCount(0); double pause = GC.GetTotalPauseDuration().TotalMilliseconds; if (collected != m_Collected) { m_Collected = collected; m_Note += string.Create(CultureInfo.InvariantCulture, $" gc{(GC.CollectionCount(2) != m_Full ? 2 : GC.CollectionCount(1) != m_Middle ? 1 : 0)}({pause - m_Pause:0.0})"); m_Full = GC.CollectionCount(2); m_Middle = GC.CollectionCount(1); } m_Pause = pause; m_Fastest = Mathf.Max(m_Fastest, Player.Current?.Car?.ForwardSpeed ?? 0f);
        if (m_Then != 0) m_Frames.Add(((now - m_Then) * 1000.0 / Stopwatch.Frequency, m_Note)); m_Then = now; m_Note = "";
    }
    public void Tell(string name)
    {
        if (m_Frames.Count == 0) return;
        List<double> all = new(); double sum = 0, scenes = 0; int over = 0; List<string> moves = new();
        foreach ((double ms, string note) in m_Frames) { all.Add(ms); sum += ms; if (ms > 16.7) over++; if (note.Contains("Piece")) scenes = Math.Max(scenes, ms); if (note.Contains("Piece") || ms > 12) moves.Add(string.Create(CultureInfo.InvariantCulture, $"frame {all.Count} {ms:0.0} ms{note}")); }
        all.Sort(); double At(double p) => all[Math.Min(all.Count - 1, (int)(all.Count * p))];
        Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Probe] {name} frames={all.Count} mean={sum / all.Count:0.00} median={At(.5):0.00} p99={At(.99):0.00} max={all[^1]:0.0} over16.7={over} worstWithPiece={scenes:0.0} fastest={m_Fastest:0.0} KB/frame={(GC.GetTotalAllocatedBytes() - m_Bytes) / 1024.0 / m_Frames.Count:0.0} loaded={TownLoader.Current?.Loaded} slowestPiece={TownLoader.Current?.Slowest:0.000}s missingNearerThan={TownLoader.Current?.Nearest:0}m"));
        foreach (string m in moves) Log.Info($"[Probe] {name} {m}");
    }
}

/// <summary>For tests: takes the camera over the town in a straight line, as a plane would.</summary>
public class Flight : EntityScript
{
    public float Speed;
    public override void OnUpdate() { if (Transform3D is { } t && t.Position.X < 195f) t.Position += new Vector3(Speed * Time.DeltaTime, 0f, 0f); }
}

/// <summary>For tests: drives along the highway in its lane.</summary>
public class HighwayDriver : EntityScript
{
    public float Speed = 30f, Lane = 6.9f; public bool East = true;
    public override void OnUpdate()
    {
        if (Player.Current is not { Car: { } car } p || p.Entity.GetComponent<PlayerDriver>() is not { } hands || TownLoader.Current?.Town is not { } town) return;
        float x = car.Position.X + (East ? 1f : -1f) * (6f + Mathf.Abs(car.ForwardSpeed) * 0.45f); List<Vector2> way = town.Highway; int i = 1; while (i < way.Count - 1 && way[i].X < x) i++;
        Vector2 a = way[i - 1], b = way[i], d = b - a; float t = Mathf.Clamp01((x - a.X) / d.X); Vector2 n = new Vector2(-d.Y, d.X) * ((East ? Lane : -Lane) / d.Length());
        Vector3 goal = new(a.X + d.X * t + n.X, 0f, a.Y + d.Y * t + n.Y); bool end = East ? car.Position.X > 185f : car.Position.X < -185f;
        car.SpeedLimit = Speed; hands.Script = end ? (car.ForwardSpeed > 1f ? -1f : 0f, 0f, true) : (1f, car.SteerTo(goal), false);
    }
}
