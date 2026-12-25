using System;
using Funke;

/// <summary>A helicopter: the rotor needs a moment to turn fast enough, then it climbs, sinks and stays where it is. Badly hit, it comes down by itself.</summary>
public class HelicopterRide : Ride
{
    [Header("Flying")]
    [ToolTip("Metres a second up and down, and the greatest height above the sea.")] public float Climb = 8f, Ceiling = 42f;
    [ToolTip("Seconds until the rotor carries it.")] public float SpinUp = 1.7f;
    [ToolTip("Degrees that it tips forwards and to the side.")] public float Tips = 12f, Leans = 13f;
    [ToolTip("Metres that the rotor reaches, and how high above the ground it turns.")] public float Reach = 4.3f, Above = 3.1f;
    [Header("When it burns")] public float Falls = 4.5f;
    /// <summary>0 the rotor stands, 1 it carries.</summary>
    public float Spin { get; private set; }
    private readonly Drowning m_Water = new() { Floats = 1.4f, Down = 5f };
    private float m_Turn, m_Steered, m_Feel;

    public override bool Rests => (Height < 1f || Stuck) && (!m_Water.On || m_Water.Seconds < m_Water.Floats);
    public override void Placed() { m_Water.Reset(); m_Turn = 0f; Pitch = Roll = 0f; Spin = Car is { Driven: true } c && c.Position.Y > 2f ? 1f : 0f; }
    public override void OnStart() { if (Car != null) Car.Hit += Crash; }
    public override void OnDestroy() { if (Car != null) Car.Hit -= Crash; }
    /// <summary>The rotor against a wall is the end of it.</summary>
    private void Crash(CarBody car, Collision3D hit, float power) { if (Height > 1.5f && power > 11f) car.Damage?.Explode(); }

    /// <summary>The rotor against a wall: two rays in every step, further around each time.</summary>
    private Vector3 Blades(CarBody car, Vector3 v)
    {
        m_Feel += 0.75f; Vector3 hub = new(0f, Above, 0f), tip = new(MathF.Cos(m_Feel) * Reach, 0f, MathF.Sin(m_Feel) * Reach);
        foreach (Vector3 end in new[] { hub + tip, hub - tip }) if (Feelers.Touch(car, hub, end, out Vector3 at, out Vector3 away)) return Feelers.Scrape(car, v, at, away, 11f, 3f);
        return v;
    }
    public override void Step(Rigidbody3D body, CarData d, float dt)
    {
        CarBody car = Car!; Vector3 at = car.Position, v = body.LinearVelocity, f = car.Forward, side = TownCar.Right(f), up = Quaternion.Euler(car.Transform3D!.Rotation) * Vector3.Up; bool dead = car.Damage is { Wrecked: true }, burns = car.Damage is { Burns: true }, on = car.Driven && !dead;
        if (m_Water.On || at.Y < Sea.Level - 0.25f && Sea.At(at)) { m_Water.Begin(car); m_Water.Step(car, body, 0.7f, dt); (Pitch, Roll, Rise) = (m_Water.Pitch, m_Water.Roll, m_Water.Rise); Spin = Mathf.MoveTowards(Spin, 0f, dt); Height = 0f; return; }
        Spin = Mathf.MoveTowards(Spin, on ? 1f : 0f, dt / (on ? SpinUp : 3.5f)); float below = MathF.Max(Sea.Floor(at + Vector3.Up * 0.8f, 90f, Entity), Sea.Level - 0.4f); Height = MathF.Max(0f, at.Y - below); Watch(v, car.Lift < 0f || !on, dt); bool down = Height < 0.25f, carries = Spin > 0.92f && on;
        // Up and down: slower close to the ground, so landing is soft.
        float rise = carries ? car.Lift * Climb * (car.Lift < 0f ? Mathf.Clamp(0.18f + Height / 5f, 0f, 1f) : Mathf.Clamp01((Ceiling - at.Y) / 4f)) : -9f * (1f - 0.55f * Spin); if (burns && !down) rise = MathF.Min(rise, -Falls); if (down && rise <= 0f) rise = -0.6f;
        v.Y = Mathf.MoveTowards(v.Y, rise, dt * (carries ? 14f : 9.8f)); if (v.Y < -7.5f && Height < 0.6f) { car.Damage?.Explode(); return; }
        float ahead = Vector3.Dot(v, f), slip = Vector3.Dot(v, side), pedal = carries && !down ? car.Throttle : 0f, want = pedal > 0f ? d.TopSpeed * pedal * car.Condition : d.Reverse * pedal, rate = down ? 12f : MathF.Abs(pedal) < 0.05f ? d.Coasting : pedal * ahead < 0f ? d.Braking : d.Acceleration;
        ahead = Mathf.MoveTowards(ahead, want, rate * dt); slip = Mathf.MoveTowards(slip, 0f, (down ? 12f : d.Grip) * dt); m_Steered = Mathf.MoveTowards(m_Steered, carries && !down ? car.Steering : 0f, dt * 4f);
        float turn = -m_Steered * d.TurnRate * Mathf.Deg2Rad + (burns && !down ? 1.6f * MathF.Sin(Time.ElapsedTime * 1.7f) : 0f) + (dead && !down ? 4f : 0f); m_Turn = Mathf.Lerp(m_Turn, turn, 1f - MathF.Exp(-d.TurnResponse * dt));
        Vector3 to = f * ahead + side * slip + Sea.Back(at) * dt * 4f; to.Y = v.Y; if (Spin > 0.4f && !dead) to = Blades(car, to); body.LinearVelocity = to; body.AngularVelocity = Vector3.Cross(up, Vector3.Up) * 5f + new Vector3(0f, m_Turn, 0f); car.Moved(ahead, 0f, m_Steered, pedal < 0f && ahead > 1f);
        float soft = 1f - MathF.Exp(-4f * dt), share = ahead / d.TopSpeed; Pitch = Mathf.Lerp(Pitch, down ? 0f : -share * Tips - pedal * 3f, soft); Roll = Mathf.Lerp(Roll, down ? 0f : -m_Steered * (0.35f + 0.65f * share) * Leans, soft);
    }
}
