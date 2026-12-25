using System;
using Funke;

/// <summary>A tower on the roof of a car. It turns to what it is told to look at and rests looking ahead.</summary>
public class CarTurret : EntityScript
{
    public Entity? Tower;
    [ToolTip("Degrees a second, and metres from its axis to the end of the barrel.")] public float Turns = 95f, Barrel = 2.9f;
    private Vector3 m_At;
    private float m_Yaw, m_Until;
    /// <summary>Where a shot begins, and whether the barrel already points there.</summary>
    public Vector3 Muzzle => Tower?.Transform3D is { } t ? t.WorldPosition + t.WorldRotation * new Vector3(0f, 0.36f, -Barrel) : Vector3.Zero;
    public bool Ready { get; private set; }
    public void Aim(Vector3 at) { m_At = at; m_Until = Time.ElapsedTime + 1.5f; }

    public override void OnUpdate()
    {
        if (Transform3D is not { } own || Tower?.Transform3D is not { } t) return; float want = 0f; if (Time.ElapsedTime < m_Until) { Vector3 d = m_At - own.Position, f = own.WorldRotation * new Vector3(0f, 0f, -1f); want = MathF.IEEERemainder((MathF.Atan2(-d.X, -d.Z) - MathF.Atan2(-f.X, -f.Z)) * Mathf.Rad2Deg, 360f); }
        float off = MathF.IEEERemainder(want - m_Yaw, 360f); m_Yaw += Mathf.Clamp(off, -Turns * Time.DeltaTime, Turns * Time.DeltaTime); Ready = MathF.Abs(off) < 14f; t.LocalRotation = Quaternion.Euler(0f, MathF.Round(m_Yaw / 5.625f) * 5.625f, 0f);
    }
}
