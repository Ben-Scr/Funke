using System.Collections.Generic;
using Funke;

/// <summary>Turns the rotors of a helicopter or the propeller of a plane.</summary>
public class Rotors : EntityScript
{
    public CarBody? Car;
    [ToolTip("Turns around its own Y, Z or X axis: the rotor on top, a propeller, the small rotor at the tail.")] public Entity? Top, Nose, Tail;
    [ToolTip("Degrees a second.")] public float Pace = 1300f;
    private float m_Spin, m_Angle;

    public override void OnUpdate()
    {
        if (Car == null) return; float dt = Time.DeltaTime; m_Spin = Car.Ride is HelicopterRide h ? h.Spin : Mathf.MoveTowards(m_Spin, Car.Driven ? 0.75f + 0.25f * Mathf.Abs(Car.Throttle) : 0f, dt * 0.8f); if (m_Spin <= 0f) return;
        m_Angle = (m_Angle + Pace * m_Spin * dt) % 3600f;
        if (Top?.Transform3D is { } t) t.LocalRotation = Quaternion.Euler(0f, m_Angle % 360f, 0f); if (Nose?.Transform3D is { } n) n.LocalRotation = Quaternion.Euler(0f, 0f, m_Angle % 360f); if (Tail?.Transform3D is { } s) s.LocalRotation = Quaternion.Euler(m_Angle * 1.3f % 360f, 0f, 0f);
    }
}
