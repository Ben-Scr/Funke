using System;
using Funke;

/// <summary>Up to a roof and down again. It stands at the foot of the wall; Top is the place on the roof.</summary>
public class Ladder : Usable
{
    [ToolTip("Where one arrives, seen from the foot: to the right, up, and into the wall.")] public Vector3 Top = new(0f, 8.2f, -1.6f);
    [ToolTip("Metres per second.")] public float Speed = 5.5f;
    private float m_Way = -1f;
    private bool m_Up;

    /// <summary>Usable asks for one place; a ladder has two ends, and the nearer one counts.</summary>
    public override string Label => m_Way >= 0f ? "" : High ? "CLIMB DOWN" : "CLIMB UP";
    private static bool High => Player.Current is { } p && p.Position.Y > 3f;
    private Vector3 Foot => Transform3D!.WorldPosition;
    private Vector3 Roof => Foot + Transform3D!.WorldRotation * Top;
    public override void OnUpdate()
    {
        if (Transform3D == null) return; Stand(High ? Roof : Foot); if (m_Way < 0f || Player.Current is not { Person: { } w, Look: { } look } p) return;
        m_Way += Time.DeltaTime * Speed; float high = Top.Y; Vector3 a = m_Up ? Foot : Roof, b = m_Up ? Roof : Foot; w.Facing = (new Vector3(Roof.X, 0f, Roof.Z) - new Vector3(Foot.X, 0f, Foot.Z)).Normalized();
        if (m_Way >= high || p.Fall is { IsDown: true }) { w.Held = false; look.Done(); w.Place(m_Way >= high ? b : w.Transform3D!.Position, w.Facing); m_Way = -1f; return; }
        float up = m_Up ? m_Way : high - m_Way; w.Held = true; w.Transform3D!.Position = new Vector3(Foot.X, Foot.Y + up, Foot.Z);
    }
    public override void Use() { if (Player.Current is not { Person: { } w } p) return; m_Up = !High; m_Way = 0f; w.Stop(); p.Look?.Act("Walk", true); Sfx.Play("Metal", 0.3f, w.Transform3D!.Position); }
}
