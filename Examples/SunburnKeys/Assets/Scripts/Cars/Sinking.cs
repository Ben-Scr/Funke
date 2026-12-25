using System;
using Funke;

/// <summary>For cars and bikes: takes over from the wheels when they get into deep water.</summary>
public class Sinking : Ride
{
    [ToolTip("Metres of water that it drives through, slower and slower, before it floats.")] public float Deep = 0.8f;
    private readonly Drowning m_Water = new();
    public override bool Takes => m_Water.On;
    public override bool Rests => m_Water.Seconds < m_Water.Floats;
    private Rigidbody3D? m_Body;

    public override void OnStart() => m_Body = GetComponent<Rigidbody3D>();
    public override void Placed() { m_Water.Reset(); if (m_Body != null) m_Body.GravityScale = 1f; }
    public override void OnFixedUpdate()
    {
        if (Car == null || Transform3D == null || Takes || Sea.Level - Transform3D.Position.Y is not (> 0.2f and < 8f and var under) || m_Body is not { BodyType: BodyType.Dynamic } body) return;
        if (under < Deep) { Vector3 v = body.LinearVelocity; float slow = MathF.Exp(-3.2f * under * Time.FixedDeltaTime); body.LinearVelocity = new Vector3(v.X * slow, v.Y, v.Z * slow); return; }
        body.GravityScale = 0f; m_Water.Begin(Car);
    }
    public override void Step(Rigidbody3D body, CarData d, float dt) { m_Water.Step(Car!, body, 0.62f, dt); (Pitch, Roll, Rise) = (m_Water.Pitch, m_Water.Roll, m_Water.Rise); }
}
