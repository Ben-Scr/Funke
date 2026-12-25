using System;
using System.Collections.Generic;
using Funke;

/// <summary>A house one can walk or drive into. While the player is inside, its shell gives way to the room: floor, furniture and the walls that stand behind them.</summary>
public class Room : EntityScript
{
    [ToolTip("What one sees from outside.")] public Entity? Shell;
    [ToolTip("What one sees inside, with the people who are there.")] public Entity? Inside;
    [ToolTip("The upper parts of the walls: front, right, back, left. Those that would hide the room stay away.")] public List<Entity> Walls = new();
    [ToolTip("Width and depth in metres.")] public Vector2 Size;
    [ToolTip("The openings in the front and the back: metres to the right, metres to the front, width.")] public List<Vector3> Doors = new();
    /// <summary>The one the player is in.</summary>
    public static Room? Current { get; private set; }
    public static event Action<Room?>? Changed;
    public bool Open { get; private set; }
    [ResetOnPlay] private static void Forget() { Current = null; Changed = null; }
    private Vector3 m_At; private float m_Sin, m_Cos, m_Yaw;

    public override void OnStart()
    {
        if (Transform3D is not { } t) return;
        m_At = t.WorldPosition; Vector3 f = t.WorldRotation * new Vector3(0f, 0f, -1f); m_Yaw = MathF.Atan2(-f.X, -f.Z); m_Sin = MathF.Sin(m_Yaw); m_Cos = MathF.Cos(m_Yaw);
    }
    public override void OnDestroy() { if (Current == this) { Current = null; Changed?.Invoke(null); } }
    /// <summary>A place of the town seen from the middle of the house: to the right and to the front.</summary>
    public Vector2 Local(Vector3 p) { float x = p.X - m_At.X, z = p.Z - m_At.Z; return new Vector2(x * m_Cos - z * m_Sin, x * m_Sin + z * m_Cos); }
    private bool Holds(Vector2 p, float more) => MathF.Abs(p.X) < Size.X * 0.5f + more && MathF.Abs(p.Y) < Size.Y * 0.5f + more;
    private bool AtDoor(Vector2 p, float far) { foreach (Vector3 d in Doors) if (MathF.Abs(p.X - d.X) < d.Z * 0.5f + 0.2f && (p.Y - d.Y) * MathF.Sign(d.Y) is > -1f and var o && o < far) return true; return false; }

    public override void OnUpdate()
    {
        if (Player.Current is not { } player) return;
        Vector3 at = player.Position; if (MathF.Abs(at.X - m_At.X) + MathF.Abs(at.Z - m_At.Z) > 60f) { if (Open) Show(false); return; }
        Vector2 p = Local(at); float reach = player.Car != null ? 3.2f : 0.9f; bool open = at.Y < m_At.Y + 2.8f && (Holds(p, Open ? 0.2f : 0f) || AtDoor(p, Open ? reach + 0.6f : reach)); if (open != Open) Show(open);
    }
    private void Show(bool open)
    {
        Open = open; if (Shell != null) Shell.IsEnabled = !open; if (Inside != null) Inside.IsEnabled = open;
        // The camera stands in the south-east and looks down: a wall whose outside points there would hide the room.
        for (int i = 0; i < Walls.Count && open; i++) { float a = m_Yaw + new[] { 0f, 0.5f, 1f, 1.5f }[i] * MathF.PI; Vector2 to = new(MathF.Sin(a), MathF.Cos(a)); Walls[i].IsEnabled = to.X + to.Y < 0.1f; }
        if (open) Current = this; else if (Current == this) Current = null; Changed?.Invoke(Current);
    }
}
