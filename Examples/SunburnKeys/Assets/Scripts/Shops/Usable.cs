using System.Collections.Generic;
using Funke;

/// <summary>A spot where E does something: a counter, a bed, a spray booth. Player asks for the nearest one.</summary>
public abstract class Usable : EntityScript
{
    [ToolTip("Metres.")] public float Reach = 1.7f;
    private static readonly List<Usable> s_All = new();
    [ResetOnPlay] private static void Forget() => s_All.Clear();
    /// <summary>What E does here now. Nothing: there is nothing to do.</summary>
    public abstract string Label { get; }
    public virtual bool ByCar => false;
    public abstract void Use();
    public Vector3 At { get; private set; }
    /// <summary>For what can be used from more than one place.</summary>
    protected void Stand(Vector3 at) => At = at;
    private bool m_Here;

    public override void OnStart() { At = Transform3D?.WorldPosition ?? Vector3.Zero; }
    public override void OnEnable() { if (!m_Here) { m_Here = true; s_All.Add(this); } }
    public override void OnDisable() { m_Here = false; s_All.Remove(this); }
    public override void OnDestroy() { m_Here = false; s_All.Remove(this); }
    /// <summary>The nearest one in reach that has something to offer.</summary>
    public static Usable? Near(Player p)
    {
        Usable? best = null; float near = float.MaxValue; bool car = p.Car != null; if (car && p.Car!.Velocity.Length() > 3f) return null;
        foreach (Usable u in s_All) if (u.ByCar == car && System.MathF.Abs(u.At.Y - p.Position.Y) < 3f && CarEyes.Flat(u.At, p.Position) is var d && d < u.Reach && d < near && u.Label != "") { near = d; best = u; }
        return best;
    }
}
