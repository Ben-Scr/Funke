using System.Collections.Generic;
using Funke;

/// <summary>Remembers where the player went. Whoever follows them, an angry driver or later the police, takes the same way around corners.</summary>
public class PlayerTrail : EntityScript
{
    public Player? Player;
    [ToolTip("Metres between two points, and how many are kept.")] public float Step = 3f;
    public int Keep = 90;
    private readonly List<Vector3> m_Points = new();
    public static PlayerTrail? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }

    public override void OnUpdate()
    {
        if (Player == null) return;
        Vector3 at = Player.Position; float far = m_Points.Count == 0 ? float.MaxValue : CarEyes.Flat(at, m_Points[^1]); if (far < Step) return;
        if (far > 40f) m_Points.Clear(); m_Points.Add(at); if (m_Points.Count > Keep) m_Points.RemoveAt(0);
    }
    /// <summary>The point nearest to the player that can be reached from here in a straight line, or the player when nothing is in between.</summary>
    public Vector3 Toward(Vector3 from, Vector3 goal)
    {
        if (!Steer.Blocked(from, goal)) return goal;
        for (int i = m_Points.Count - 1; i >= 0; i -= i > 12 ? 3 : 1) if (CarEyes.Flat(m_Points[i], from) is > 4f and < 70f && !Steer.Blocked(from, m_Points[i])) return m_Points[i];
        return goal;
    }
}
