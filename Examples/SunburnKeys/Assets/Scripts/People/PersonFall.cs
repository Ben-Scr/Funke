using System;
using Funke;

/// <summary>Knocks a person over when a car hits them, and gets them up again.</summary>
public class PersonFall : EntityScript
{
    public Walker? Walker;
    public PersonLook? Look;
    public PersonHealth? Health;
    [ToolTip("Metres per second at which a car throws somebody over.")] public float From = 3.2f;
    [ToolTip("Health that a car takes for every metre per second above that.")] public float Harm = 6f;
    [ToolTip("Seconds on the ground after a light hit, and more for every m/s.")] public float Lying = 1.4f, PerSpeed = 0.22f;
    [ToolTip("Metres that somebody can jump down, and the health that every metre below costs.")] public float Drop = 3.2f, DropHarm = 9f;
    public bool IsDown => m_Left > 0f;
    /// <summary>The car, and how fast it was.</summary>
    public event Action<PersonFall, CarBody, float>? Fell;
    private float m_Left, m_Safe, m_Top, m_Was;

    public override void OnEnable() { m_Left = 0f; m_Safe = 0.5f; }
    public override void OnUpdate()
    {
        if (Walker == null || Walker.Guided || Look == null || Transform3D == null || Health is { Dead: true }) return;
        float dt = Time.DeltaTime; m_Safe -= dt; Landing();
        if (m_Left > 0f) { m_Left -= dt; if (m_Left <= 0f) { Look.Done(); m_Safe = 0.6f; Walker.Thrown = false; } else if (m_Left < 0.8f) Look.Act("Rise", true); return; }
        if (m_Safe > 0f) return;
        Vector3 at = Transform3D.Position;
        foreach (CarBody c in CarBody.All)
        {
            Vector3 v = c.Velocity; v.Y = 0f; float speed = v.Length(); if (speed < From || !c.Entity.IsEnabled || c.Distance(at) > 0.55f || !c.Level(at)) continue;
            Vector3 to = at - c.Position; to.Y = 0f; if (Vector3.Dot(to, v) < 0f) continue;                  // it drives away from them
            Throw(v, speed, c); return;
        }
    }
    /// <summary>Down from a roof: that hurts, except into the water.</summary>
    private void Landing()
    {
        float y = Transform3D!.Position.Y; if (MathF.Abs(y - m_Was) > 1.6f) m_Top = y; m_Was = y; m_Top = MathF.Max(m_Top, y); if (Walker!.Body is not { IsGrounded: true }) return;
        float drop = m_Top - y; m_Top = y; if (drop < Drop || y < Sea.Level - 0.3f) return;
        Push(Walker.Facing * 1.5f, 1f + drop * 0.12f); Sfx.Play("Thud", 0.8f, Transform3D.Position); Health?.Take(new Hurt((drop - Drop) * DropHarm, Blow.Car, Transform3D.Position + Vector3.Up, Vector3.Up));
    }
    private void Throw(Vector3 v, float speed, CarBody car)
    {
        Vector3 way = v / speed, side = TownCar.Right(way) * (Vector3.Dot(Transform3D!.Position - car.Position, TownCar.Right(way)) >= 0f ? 1f : -1f);
        m_Left = Mathf.Min(Lying + speed * PerSpeed, 9f); Walker!.Throw(way * MathF.Min(speed * 1.05f, 17f) + side * 2.6f); Walker.Facing = way; Look!.Offset = Vector3.Zero; Look.Act("Fall", true);
        Sfx.Play("Ouch", 0.7f, Transform3D.Position); Sfx.Play("Hit", 0.45f, Transform3D.Position); Fell?.Invoke(this, car, speed); Alarm.Raise(Fright.Hurt, Transform3D.Position, 20f);
        Health?.Take(new Hurt((speed - From) * Harm, Blow.Car, Transform3D.Position + Vector3.Up, way, Player.Current is { } p && p.Car == car ? p.Health : null));
    }
    /// <summary>They do not get up any more.</summary>
    public void Lie(Vector3 v) { if (Walker is { Guided: true }) return; if (m_Left <= 0f && v.Length() > 0.1f) Walker!.Facing = v.Normalized(); m_Left = float.MaxValue; Walker?.Throw(v); if (Walker != null) Walker.Eyes = null; if (Look != null) { Look.Offset = Vector3.Zero; Look.Act("Fall", true); } }
    /// <summary>Up again at once, for a new start.</summary>
    public void Up() { m_Left = 0f; m_Safe = 1.5f; if (Walker != null) Walker.Thrown = false; Look?.Done(); }
    /// <summary>Pushed over by hand, not by a car.</summary>
    public void Push(Vector3 v, float seconds = 1.7f) { if (Health is { Dead: true } || Walker is { Guided: true }) return; m_Left = seconds; Walker?.Throw(v); if (Walker != null) Walker.Facing = v.Normalized(); if (Look != null) { Look.Offset = Vector3.Zero; Look.Act("Fall", true); } }
}
