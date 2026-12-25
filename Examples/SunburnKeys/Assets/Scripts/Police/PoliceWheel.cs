using System;
using Funke;

/// <summary>The driver of a police car: over the roads in a hurry, close behind the player, or slowly through the search area.</summary>
public sealed class PoliceWheel
{
    public readonly PoliceRoute Route = new();
    private readonly PoliceCar m_Car;
    private readonly WildDriving m_Wild = new();
    private float m_Think, m_Ram, m_Slow, m_Visit, m_Speed = 12f;
    private Vector3 m_Way, m_Lead, m_Goal;
    /// <summary>A point on the road that would come into the picture without its car stops until there is room for it.</summary>
    public bool Waits { get; set; }
    /// <summary>It cannot get any further.</summary>
    public bool Lost => m_Wild.Tries > 4;
    public PoliceWheel(PoliceCar car) => m_Car = car;
    /// <summary>A new job: look at everything again.</summary>
    public void Fresh() { m_Think = m_Slow = m_Visit = m_Ram = 0f; m_Way = new Vector3(0f, 999f, 0f); }
    /// <summary>It hit the player's car: a moment to look at it, then again.</summary>
    public void Hit(float power) { if (m_Car.Job == Job.Chase && m_Ram <= 0f && power > 2f) m_Ram = 0.9f; }

    /// <summary>To the player: over the roads, and across everything once they are close.</summary>
    public void After(Wanted w, Player p, float dt)
    {
        UnitData unit = m_Car.Unit; CarBody body = m_Car.Body; Vector3 goal = w.Last; float far = CarEyes.Flat(m_Car.Position, goal); m_Ram -= dt;
        // On the water or in the air: along the roads below, and the crew gets out where the shore is near.
        if (p.Car is { Height: > 3f } || Sea.At(goal) && goal.Y < 0.8f)
        {
            if (m_Car.Job == Job.Chase) m_Car.Take(Job.Go); bool shore = m_Car.Shown && p.Car is not { Height: > 3f } && !unit.StaysInside && w.State == Alert.Seen && (Route.Done || Sea.Ahead(body, 1f)) && far < 45f;
            if (shore) { m_Car.Hold(); if (MathF.Abs(body.ForwardSpeed) < 3.5f) m_Car.GetOut(p.Position); return; } Follow(goal, unit.Hurry, dt); return;
        }
        if (!(m_Car.Shown && w.State == Alert.Seen && far < 42f && (m_Car.Job == Job.Chase && far < 30f || !Steer.Blocked(m_Car.Position, goal)))) { if (m_Car.Job == Job.Chase) m_Car.Take(Job.Go); Follow(goal, unit.Hurry, dt); return; }
        m_Car.Take(Job.Chase); StarRow row = w.Row!; CarBody? his = p.Car; float speed = his?.Velocity.Length() ?? 0f; m_Slow = speed < 2.6f ? m_Slow + dt : 0f; m_Think -= dt;
        if (!unit.StaysInside && (his == null ? far < 13f : far < 11f && m_Slow > 0.7f)) { m_Car.Hold(); if (MathF.Abs(body.ForwardSpeed) < 3.5f) m_Car.GetOut(p.Position); return; }
        if (m_Ram > 0f) { body.Throttle = 0f; body.Steering = 0f; body.Handbrake = m_Ram > 0.5f; return; }
        // Where the player will be, the further away the more.
        Vector3 lead = goal + w.Going * Mathf.Clamp(far / 26f, 0f, 0.8f); if (m_Think <= 0f) { m_Think = 0.2f; m_Lead = PlayerTrail.Current?.Toward(m_Car.Position, lead) ?? lead; }
        float limit = his == null ? MathF.Max(5f, far * 1.1f) : row.Rams || unit.StaysInside ? float.MaxValue : speed + Mathf.Clamp((far - 7.5f) * 1.1f, -5f, 9f); m_Wild.Drive(body, m_Lead, dt, MathF.Max(2f, limit), true, row.Rams ? his : null);
    }

    /// <summary>Over the roads to a point, whatever the lights say.</summary>
    public void Follow(Vector3 goal, float speed, float dt)
    {
        bool shown = m_Car.Shown; CarBody body = m_Car.Body; m_Think -= dt;
        if (m_Think <= 0f && (Route.Lane == null || CarEyes.Flat(goal, m_Way) > 18f || m_Way.Y > 100f || Route.Done || shown && Route.Away > 9f)) { if (Route.Find(m_Car.Position, shown ? m_Car.Forward : null, goal)) { m_Way = goal; m_Think = 1.1f + 0.5f * Dice.Roll(); } }
        if (!shown) { m_Speed = Mathf.MoveTowards(m_Speed, MathF.Min(speed, 19f), 9f * dt); if (!Waits) Route.Move(m_Speed * dt); return; }
        Route.Follow(m_Car.Position); float v = m_Speed = MathF.Abs(body.ForwardSpeed), limit = MathF.Min(speed, Route.Limit(v)); Vector3 to = Route.Done ? goal : Route.Ahead(Mathf.Clamp(4.5f + v * 0.5f, 5f, 15f)); m_Wild.Drive(body, to, dt, MathF.Max(limit, 3f), true);
    }

    /// <summary>Nobody sees the player: from one part of the area to another. Now and then the crew gets out to look at the yards.</summary>
    public void Look(Wanted w, float dt)
    {
        bool there = Route.Done && m_Visit > 0f && m_Think <= 0f;
        if (there && m_Car.Shown && Dice.Chance(0.6f) && !m_Car.Unit.StaysInside) { m_Visit = 0f; m_Car.GetOut(w.Last); return; }
        if (m_Visit <= 0f || there) { float a = Dice.Roll() * MathF.Tau, r = MathF.Sqrt(Dice.Roll()) * w.Radius * 0.9f; m_Goal = w.Last + new Vector3(MathF.Cos(a), 0f, MathF.Sin(a)) * r; m_Visit = 14f; m_Think = 0f; m_Way.Y = 999f; }
        m_Visit -= dt; Follow(m_Goal, m_Car.Shown ? m_Car.Unit.Calm : m_Car.Unit.Calm * 1.4f, dt);
    }
}
