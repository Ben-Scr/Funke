using System;
using Funke;

/// <summary>The seaplane. On the water it is a boat; once it is fast enough it takes off by itself. Too slow it sinks, and on land it only slides to a stop.</summary>
public class PlaneRide : Ride
{
    [Header("Flying, in metres per second")]
    [ToolTip("It takes off at the first and sinks below the second. Without gas it keeps at least the third.")] public float TakesOff = 17f, Stall = 15f, Cruise = 23f;
    public float Climb = 7f, Sinks = 8f;
    [ToolTip("It climbs to the first height by itself, in metres above what is below. The second is the greatest above the sea.")] public float Low = 5.5f, Ceiling = 42f;
    [ToolTip("Degrees a second in a curve, and how far it leans into it.")] public float AirTurn = 62f, Leans = 34f;
    [ToolTip("Half of the wing in metres, and how high it is.")] public float Wing = 5.2f, WingUp = 2.7f;
    [Header("On the water and on land")]
    [ToolTip("Metres of water that the floats need.")] public float Draft = 0.36f;
    [ToolTip("How quickly land stops it, in m/s², and what a second of sliding costs.")] public float Slides = 9f, Scrapes = 16f;
    public bool Flies { get; private set; }
    private readonly Hull m_Hull = new();
    private readonly Drowning m_Water = new() { Floats = 3f };
    private float m_Turn, m_Steered, m_Spark;

    public override bool Rests => (!Flies || Stuck) && (!m_Water.On || m_Water.Seconds < m_Water.Floats);
    public override void Placed() { m_Water.Reset(); m_Hull.Reset(); Flies = Car is { Driven: true } c && c.Position.Y > 2f; m_Turn = 0f; Pitch = Roll = 0f; }
    public override void OnStart() { if (Car != null) Car.Hit += Crash; }
    public override void OnDestroy() { if (Car != null) Car.Hit -= Crash; }
    private void Crash(CarBody car, Collision3D hit, float power) { if (Flies && power > 8f) car.Damage?.Explode(); }

    public override void Step(Rigidbody3D body, CarData d, float dt)
    {
        CarBody car = Car!; Vector3 at = car.Position; bool dead = car.Damage is { Wrecked: true }, water = Sea.At(at); float below = MathF.Max(Sea.Floor(at + Vector3.Up * 0.8f, 90f, Entity) + 0.32f, Sea.Level); Height = MathF.Max(0f, at.Y - below);
        if (dead && (m_Water.On || water && Height < 0.4f)) { m_Water.Begin(car); m_Water.Step(car, body, 0.3f, dt); (Pitch, Roll, Rise) = (m_Water.Pitch, m_Water.Roll, m_Water.Rise); Height = 0f; return; }
        Watch(body.LinearVelocity, Flies, dt); if (Flies) { Air(car, body, d, dead, water, dt); return; }
        if (!water && Height < 0.6f || dead) { Slide(car, body, dead, dt); return; }
        float ahead = m_Hull.Step(car, body, d, Draft, dt); body.LinearVelocity = Wings(car, body.LinearVelocity, 14f); float share = Mathf.Clamp(ahead / TakesOff, -0.4f, 1f), calm = 1f - 0.7f * MathF.Abs(share); m_Steered = car.Steered; m_Turn = 0f; float soft = 1f - MathF.Exp(-6f * dt);
        Pitch = Mathf.Lerp(Pitch, share * 5f + m_Hull.Bob * 0.9f * calm, soft); Roll = Mathf.Lerp(Roll, car.Steered * share * 4f + m_Hull.Sway * 1.6f * calm, soft); Rise = 0.04f * m_Hull.Sway * calm + MathF.Max(0f, share) * 0.1f;
        if (ahead > TakesOff && car.Driven && car.Throttle > 0.1f && car.Lift >= 0f) { Flies = true; Effects.Play("Splash", at, Vector3.Up, 10); }
    }
    /// <summary>The tips of the wing against a house or a mast.</summary>
    private Vector3 Wings(CarBody car, Vector3 v, float deadly)
    {
        Vector3 root = new(0f, WingUp, 0.3f); for (int s = -1; s < 2; s += 2) if (Feelers.Touch(car, root, root + new Vector3(Wing * s, 0f, 0f), out Vector3 at, out Vector3 away)) return Feelers.Scrape(car, v, at, away, deadly, 4f);
        return v;
    }
    private void Air(CarBody car, Rigidbody3D body, CarData d, bool dead, bool water, float dt)
    {
        Vector3 at = car.Position, v = body.LinearVelocity, f = car.Forward, side = TownCar.Right(f), up = Quaternion.Euler(car.Transform3D!.Rotation) * Vector3.Up; bool burns = car.Damage is { Burns: true }, flown = car.Driven && !dead; float ahead = Vector3.Dot(v, f), slip = Vector3.Dot(v, side), gas = flown ? car.Throttle : 0f;
        float want = !flown ? 6f : gas > 0.05f ? Mathf.Lerp(Cruise, d.TopSpeed * car.Condition, gas) : gas < -0.05f ? 11f : MathF.Max(MathF.Min(ahead, d.TopSpeed), Cruise); ahead = Mathf.MoveTowards(ahead, want, dt * (gas < 0f ? 7f : flown ? d.Acceleration : 3f)); slip = Mathf.MoveTowards(slip, 0f, 14f * dt);
        // Up and down: by hand, up to the lowest height by itself, and down when it is too slow. Close to the water it flattens out.
        float lift = flown ? car.Lift : 0f, rise = lift > 0f ? lift * Climb * Mathf.Clamp01((Ceiling - at.Y) / 4f) : lift < 0f ? lift * Sinks * Mathf.Clamp(0.14f + Height / 7f, 0f, 1f) : Height < Low ? Mathf.Clamp((Low - Height) * 1.4f, 0f, 3.2f) : 0f;
        if (ahead < Stall) rise = MathF.Min(rise, -1.2f - (Stall - ahead) * 0.7f); if (burns) rise = MathF.Min(rise, -3.4f); if (dead) rise = -14f; v.Y = Mathf.MoveTowards(v.Y, rise, dt * 13f);
        m_Steered = Mathf.MoveTowards(m_Steered, flown ? car.Steering : 0f, dt * 3f); m_Turn = Mathf.Lerp(m_Turn, -m_Steered * AirTurn * Mathf.Deg2Rad + (dead ? 2f : 0f), 1f - MathF.Exp(-4f * dt));
        Vector3 to = f * ahead + side * slip + Sea.Back(at) * dt * 5f; to.Y = v.Y; body.LinearVelocity = Wings(car, to, 9f); body.AngularVelocity = Vector3.Cross(up, Vector3.Up) * 5f + new Vector3(0f, m_Turn, 0f); car.Moved(ahead, 0f, m_Steered, gas < 0f);
        float soft = 1f - MathF.Exp(-4f * dt); Pitch = Mathf.Lerp(Pitch, Mathf.Clamp(v.Y * 2.1f, -16f, 15f), soft); Roll = Mathf.Lerp(Roll, -m_Steered * Leans, soft); Rise = 0f;
        if (Height > 0.08f || v.Y > 0.2f) return;
        // Down again: hard, softly on the water, or on something that is not water.
        if (v.Y < -9f) { car.Damage?.Explode(); Flies = false; return; } Flies = false; m_Hull.Reset(); Sfx.Play(water ? "Splash" : "Hit", 0.7f, at); if (water) Effects.Play("Splash", new Vector3(at.X, Sea.Level, at.Z), Vector3.Up, 22);
    }
    /// <summary>On its floats over grass and asphalt.</summary>
    private void Slide(CarBody car, Rigidbody3D body, bool dead, float dt)
    {
        Vector3 v = body.LinearVelocity, flat = new(v.X, 0f, v.Z), up = Quaternion.Euler(car.Transform3D!.Rotation) * Vector3.Up; float speed = flat.Length(), next = Mathf.MoveTowards(speed, 0f, Slides * dt); if (speed > 0.1f) flat *= next / speed;
        body.LinearVelocity = new Vector3(flat.X, Height > 0.05f ? v.Y - 9.8f * dt : MathF.Min(v.Y, 0f), flat.Z); body.AngularVelocity = Vector3.Cross(up, Vector3.Up) * 5f + new Vector3(0f, body.AngularVelocity.Y * MathF.Exp(-2f * dt), 0f); car.Moved(next, 0f, 0f, false); float soft = 1f - MathF.Exp(-6f * dt); Pitch = Mathf.Lerp(Pitch, 0f, soft); Roll = Mathf.Lerp(Roll, 0f, soft); Rise = 0f;
        if (dead || speed < 2f) return; car.Damage?.Take(new Hurt(Scrapes * dt * Mathf.Clamp01(speed / 12f), Blow.Car, car.Position, Vector3.Up)); if ((m_Spark -= dt) > 0f) return; m_Spark = 0.05f; Effects.Play("Spark", car.Position - Vector3.Up * 0.25f, v.Normalized() * -1f + Vector3.Up, 3);
    }
}
