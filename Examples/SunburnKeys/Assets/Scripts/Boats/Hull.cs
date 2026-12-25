using System;
using Funke;

/// <summary>What boats and the floats of a plane have in common: they slide sideways, lean, bob and do not get onto the land.</summary>
public sealed class Hull
{
    private float m_Bob, m_Turn, m_Steered;
    /// <summary>How the picture lies in the water.</summary>
    public float Bob => MathF.Sin(m_Bob);
    public float Sway => MathF.Sin(m_Bob * 0.63f + 1.3f);
    public void Reset() { m_Turn = m_Steered = 0f; }

    /// <summary>One step on the water. Returns the speed ahead.</summary>
    public float Step(CarBody car, Rigidbody3D body, CarData d, float draft, float dt)
    {
        Vector3 v = body.LinearVelocity, f = car.Forward, side = TownCar.Right(f), up = Quaternion.Euler(car.Transform3D!.Rotation) * Vector3.Up; float ahead = Vector3.Dot(v, f), slip = Vector3.Dot(v, side), top = MathF.Min(d.TopSpeed * car.Condition, car.SpeedLimit), pedal = car.Driven ? car.Throttle : 0f; m_Bob += dt * 2.1f;
        bool brakes = pedal < -0.05f && ahead > 0.5f || car.Driven && car.Handbrake; float want = car.Driven && car.Handbrake ? 0f : pedal > 0.05f ? top * pedal : pedal < -0.05f ? MathF.Max(-d.Reverse, -top) : 0f;
        ahead = Mathf.MoveTowards(ahead, want, dt * (brakes ? d.Braking : MathF.Abs(pedal) < 0.05f || ahead > want && pedal > 0f ? d.Coasting : d.Acceleration * Mathf.Lerp(1f, 0.35f, Mathf.Clamp01(ahead / MathF.Max(top, 1f))))); slip = Mathf.MoveTowards(slip, 0f, d.Grip * dt);
        m_Steered = Mathf.MoveTowards(m_Steered, car.Driven ? car.Steering : 0f, dt * 3.5f); float pace = MathF.Abs(ahead), turn = -m_Steered * d.TurnRate * Mathf.Deg2Rad * Mathf.Clamp01(pace / 6f) * (ahead < -0.3f ? -1f : 1f); m_Turn = Mathf.Lerp(m_Turn, turn, 1f - MathF.Exp(-d.TurnResponse * dt));
        v = f * ahead + side * slip + Sea.Back(car.Position) * dt * 3f; v = Shallows(car, d, v, draft); v.Y = Mathf.Clamp((Sea.Level - car.Position.Y) * 5f, -3f, 3f);
        body.LinearVelocity = v; body.AngularVelocity = Vector3.Cross(up, Vector3.Up) * 6f + new Vector3(0f, m_Turn, 0f); ahead = Vector3.Dot(v, f); car.Moved(ahead, MathF.Abs(slip), m_Steered, brakes); return ahead;
    }
    /// <summary>Bow, stern and sides feel for the ground: where it is too shallow, there is no way on.</summary>
    private static Vector3 Shallows(CarBody car, CarData d, Vector3 v, float draft)
    {
        Vector3 f = car.Forward, side = TownCar.Right(f), me = car.Position; float half = d.Half;
        for (int i = 0; i < 6; i++)
        {
            Vector3 way = i switch { 0 => f * half, 1 => f * -half, 2 => f * (half * 0.6f) + side * d.Track, 3 => f * (half * 0.6f) - side * d.Track, 4 => f * (half * -0.7f) + side * d.Track, _ => f * (half * -0.7f) - side * d.Track }, p = me + way;
            float over = Sea.Floor(new Vector3(p.X, Sea.Level + 0.15f, p.Z), 3f) - (Sea.Level - draft); if (over <= 0f) continue;
            way = way.Normalized(); float into = Vector3.Dot(v, way); if (into > 0f) v -= way * into; v -= way * MathF.Min(over * 4f, 1.6f);
        }
        return v;
    }
}
