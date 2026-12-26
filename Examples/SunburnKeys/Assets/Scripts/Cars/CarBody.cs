using System;
using System.Collections.Generic;
using Funke;
using Funke.Physics;

/// <summary>The driving itself, for every car: four springs, tyres, motor. A driver script only sets the pedals.</summary>
public class CarBody : EntityScript
{
    public CarData? Data;

    /// <summary>-1 brakes and reverses, 1 is full throttle.</summary>
    public float Throttle { get; set; }
    /// <summary>-1 is left, 1 is right.</summary>
    public float Steering { get; set; }
    public bool Handbrake { get; set; }
    /// <summary>For aircraft: 1 climbs, -1 sinks.</summary>
    public float Lift { get; set; }
    /// <summary>Indicators: -1 left, 1 right, 2 both.</summary>
    public int Blink { get; set; }
    /// <summary>The blue and red lights on the roof.</summary>
    public bool Siren { get; set; }
    /// <summary>Somebody sits in it. A car without a driver holds its handbrake.</summary>
    public bool Driven { get; set; }
    /// <summary>Drivers of the town can ask for less than the car could do.</summary>
    public float SpeedLimit { get; set; } = float.MaxValue;
    public VehicleKind Kind => Data?.Kind ?? VehicleKind.Car;
    /// <summary>What moves it when it is not a car on its wheels, and how high it is above the ground.</summary>
    public Ride? Ride { get; set; }
    public float Height => Ride?.Height ?? 0f;
    /// <summary>What it has been through. A flat tyre pulls to its side, -1 to 1; Condition is how much of its speed is left.</summary>
    public CarDamage? Damage { get; set; }
    public float Pull { get; set; }
    public float Condition { get; set; } = 1f;
    /// <summary>Another player drives it, or left it there: it goes where they say, see Friend. It still pushes and can be pushed.</summary>
    public bool Guided { get; set; }
    private Vector3 m_To, m_ToTurn, m_ToSpeed; private float m_ToSpin, m_ToSteer, m_ToAge; private bool m_ToBrakes;
    public void Guide(Vector3 at, Vector3 turn, Vector3 v, float spin, float steered, bool brakes) { m_To = at; m_ToTurn = turn; m_ToSpeed = v; m_ToSpin = spin; m_ToSteer = steered; m_ToBrakes = brakes; m_ToAge = 0f; }
    /// <summary>Radians a second to the left.</summary>
    public float Spin => m_Body != null && Entity.IsEnabled ? m_Body.AngularVelocity.Y : 0f;
    private void Follow(Quaternion q, Vector3 at, float dt)
    {
        m_ToAge += dt; bool late = m_ToAge > 0.4f; if (late) m_ToSpeed = Vector3.Zero; if (late) m_ToSpin = 0f; m_To += m_ToSpeed * dt; Vector3 off = m_To - at;
        if (off.Length() > 7f) { Place(m_To, m_ToTurn.Y); return; }
        Quaternion to = Quaternion.Euler(m_ToTurn), back = new(-q.X, -q.Y, -q.Z, q.W), d = to * back; float sign = d.W < 0f ? -14f : 14f;
        m_Body!.LinearVelocity = m_ToSpeed + off * 7f; m_Body.AngularVelocity = new Vector3(d.X, d.Y, d.Z) * sign + new Vector3(0f, m_ToSpin, 0f);
        Vector3 side = new(-Forward.Z, 0f, Forward.X); ForwardSpeed = Vector3.Dot(m_ToSpeed, Forward); Slip = MathF.Abs(Vector3.Dot(m_ToSpeed, side)); Steered = m_ToSteer; Braking = m_ToBrakes; Grounded = m_To.Y < 1f || Ride == null ? 4 : 0; AirTime = 0f; m_HitPause -= dt; m_Before = m_ToSpeed;
        for (int i = 0; i < 4; i++) { m_Length[i] = m_Rest; m_Floor[i] = at.Y; }
    }
    public static readonly List<CarBody> All = new();
    [ResetOnPlay] private static void Forget() => All.Clear();

    public float ForwardSpeed { get; private set; }
    /// <summary>How fast the tyres slide sideways, in m/s.</summary>
    public float Slip { get; private set; }
    /// <summary>The tyres have lost their hold: smoke, marks and squealing.</summary>
    public bool Slides => Grounded > 1 && (Slip > 3.2f || Driven && Handbrake && Mathf.Abs(ForwardSpeed) > 6f);
    public int Grounded { get; private set; }
    public float AirTime { get; private set; }
    public bool Braking { get; private set; }
    public float Steered { get; private set; }
    // A switched off car has no body, and the engine would look through the whole world for it at every question.
    public Vector3 Velocity => m_Body != null && Entity.IsEnabled ? m_Body.LinearVelocity : Vector3.Zero;
    /// <summary>The velocity before the last crash.</summary>
    public Vector3 Before => m_Before;
    public Vector3 Forward { get; private set; } = new(0f, 0f, -1f);
    public Vector3 Position => Transform3D!.Position;
    /// <summary>Another thing was hit. The number is the change of speed in m/s.</summary>
    public event Action<CarBody, Collision3D, float>? Hit;
    /// <summary>All wheels are back on the ground, after this many seconds.</summary>
    public event Action<CarBody, float>? Landed;

    private Rigidbody3D? m_Body;
    private Vector3 m_Before;
    private QueryFilter3D m_Ground;
    private readonly Vector3[] m_Hubs = new Vector3[4];
    private readonly float[] m_Length = new float[4];
    private float m_HitPause;
    private int m_Settle;
    /// <summary>How far a wheel is pressed into the body, in metres. Negative hangs down.</summary>
    public float WheelLift(int wheel) => m_Rest - m_Length[wheel];
    /// <summary>The height of the ground under a wheel, when it last touched it.</summary>
    public float Floor(int wheel) => m_Floor[wheel];
    private readonly float[] m_Floor = new float[4];
    private float m_Rest;

    public override void OnDestroy() => All.Remove(this);
    public override void OnAwake()
    {
        All.Add(this);
        m_Body = GetComponent<Rigidbody3D>();
        m_Ground = new QueryFilter3D(PhysicsLayer.FromName("World"), false, Entity);
        if (Data is not { } d) return;
        for (int i = 0; i < 4; i++) { m_Rest = d.SpringTravel * 2f - 9.81f / d.SpringRate; m_Hubs[i] = new Vector3(i % 2 == 0 ? -d.Track : d.Track, d.WheelRadius + m_Rest, i < 2 ? -d.FrontAxle : -d.RearAxle); m_Length[i] = m_Rest; }
    }

    public override void OnFixedUpdate()
    {
        if (m_Body == null || Data is not { } d || Transform3D == null) return;
        float dt = Time.FixedDeltaTime; Quaternion q = Transform3D.Rotation is var e ? Quaternion.Euler(e) : default;
        Vector3 at = Transform3D.Position, up = q * Vector3.Up, forward = q * new Vector3(0f, 0f, -1f), normal = Vector3.Zero, v = m_Body.LinearVelocity, w = m_Body.AngularVelocity;
        Forward = forward;
        // The physics body arrives one step after the transform; a spring that pushes at the new place would twist it at the old one.
        if (m_Settle > 0) { m_Settle--; m_Before = v; return; }
        if (Guided) { Follow(q, at, dt); return; }
        if (Ride is { Takes: true }) { m_HitPause -= dt; Ride.Step(m_Body, d, dt); m_Before = m_Body.LinearVelocity; return; }
        int down = 0; float reach = d.WheelRadius + d.SpringTravel * 2f;
        for (int i = 0; i < 4; i++)
        {
            Vector3 hub = at + q * m_Hubs[i];
            if (Physics3D.Raycast(hub, -up, out RaycastHit3D hit, reach, m_Ground))
            {
                float length = hit.Distance - d.WheelRadius, squeeze = d.SpringTravel * 2f - length, speed = Vector3.Dot(v + Vector3.Cross(w, hub - at), up);
                float push = Mathf.Max(0f, squeeze * d.SpringRate - speed * d.SpringDamping) * 0.25f;
                m_Body.AddForceAtPosition(up * push, hub, ForceMode3D.Acceleration);
                m_Length[i] = length; m_Floor[i] = hit.Point.Y; normal += hit.Normal; down++;
            }
            else m_Length[i] = Mathf.MoveTowards(m_Length[i], m_Rest + 0.15f, dt * 3f);
        }
        if (down >= 3 && AirTime > 0.25f) Landed?.Invoke(this, AirTime);
        Grounded = down; AirTime = down == 0 ? AirTime + dt : 0f; m_HitPause -= dt;
        if (down == 0) { Fly(d, w, up, dt); m_Before = v; Slip = 0f; ForwardSpeed = Vector3.Dot(v, forward); return; }

        normal = normal.Normalized(); float hold = down / 4f;
        Vector3 along = Vector3.ProjectOnPlane(forward, normal).Normalized(), side = Vector3.Cross(along, normal);
        float ahead = Vector3.Dot(v, along), slide = Vector3.Dot(v, side); ForwardSpeed = ahead; Slip = Mathf.Abs(slide);

        // Motor and brakes
        bool brake = Handbrake || !Driven; float top = Mathf.Min(d.TopSpeed * Condition, SpeedLimit), pedal = Driven ? Throttle : 0f, change;
        Braking = pedal < -0.05f && ahead > 0.5f;
        if (Mathf.Abs(pedal) < 0.05f) change = Mathf.MoveTowards(ahead, 0f, d.Coasting * dt) - ahead;
        else if (Braking) change = Mathf.MoveTowards(ahead, 0f, d.Braking * -pedal * dt) - ahead;
        else if (pedal < 0f) change = Mathf.MoveTowards(ahead, -Mathf.Min(d.Reverse, SpeedLimit), d.Acceleration * dt) - ahead;
        else if (ahead < -0.5f) change = Mathf.MoveTowards(ahead, 0f, d.Braking * dt) - ahead;
        else change = Mathf.MoveTowards(ahead, top * pedal, (ahead > top * pedal ? 7f : d.Acceleration * Mathf.Lerp(1f, 0.35f, Mathf.Clamp01(ahead / Mathf.Max(top, 1f))) * pedal) * dt) - ahead;
        if (brake) change -= Mathf.Sign(ahead) * Mathf.Min(Mathf.Abs(ahead), 5f * dt);

        // Tyres: they stop the slide as far as their grip goes, and hand part of it back as speed, so a drift doesn't end in a stop. Never beyond the top speed.
        float grip = (brake && Driven ? d.DriftGrip : d.Grip) * hold * (Driven && Player.Current?.Car == this ? Weather.Grip : 1f), stop = Mathf.Clamp(-slide, -grip * dt, grip * dt);
        if (Driven && (Handbrake || Mathf.Abs(slide) > 4f)) change += Mathf.Clamp(Mathf.Abs(stop) * 0.55f, 0f, Mathf.Max(0f, top - Mathf.Abs(ahead))) * Mathf.Sign(ahead) * (Throttle > 0.1f ? 1f : 0f);
        m_Body.AddForce(along * (change * hold) + side * stop, ForceMode3D.VelocityChange);

        // Steering: full lock at town speed, less when fast because the tyres could not follow
        Steered = Mathf.MoveTowards(Steered, Mathf.Clamp(Steering + Pull * Mathf.Clamp01(Mathf.Abs(ahead) / 9f), -1f, 1f), dt * 6f);
        float pace = Mathf.Abs(ahead), limit = d.TurnRate * Mathf.Deg2Rad, rate = Mathf.Min(limit * Mathf.Clamp01(pace / 6f), d.Grip * 1.12f / Mathf.Max(pace, 1f)) * (Handbrake ? d.DriftTurn : 1f);
        float want = -Steered * rate * (ahead < -0.3f ? -1f : 1f), spin = Vector3.Dot(w, normal), help = 1f - MathF.Exp(-d.TurnResponse * dt);
        m_Body.AddTorque(normal * ((want - spin) * help * hold), ForceMode3D.VelocityChange);
        Vector3 lean = Vector3.Cross(up, normal);
        m_Body.AddTorque((lean * 40f - (w - normal * spin) * 6f) * (dt * hold), ForceMode3D.VelocityChange);
        m_Before = v;
    }

    /// <summary>For a Ride: what it did in this step.</summary>
    public void Moved(float ahead, float slip, float steered, bool braking) { ForwardSpeed = ahead; Slip = slip; Steered = steered; Braking = braking; Grounded = 0; AirTime = 0f; }

    private void Fly(CarData d, Vector3 w, Vector3 up, float dt)
    {
        Vector3 lean = Vector3.Cross(up, Vector3.Up);
        m_Body!.AddTorque((lean * 9f - new Vector3(w.X, w.Y * 0.4f, w.Z) * 2.5f) * dt, ForceMode3D.VelocityChange);
    }

    public override void OnCollisionEnter3D(Collision3D collision)
    {
        if (m_Body == null || m_HitPause > 0f || Mathf.Abs(collision.Normal.Y) > 0.75f) return;
        Vector3 change = m_Body.LinearVelocity - m_Before; change.Y = 0f;
        float power = Mathf.Max(change.Length(), Mathf.Abs(Vector3.Dot(collision.RelativeVelocity, collision.Normal)) * 0.35f);
        if (power < 1f) return;
        m_HitPause = 0.12f; Hit?.Invoke(this, collision, power);
    }

    /// <summary>Puts the car somewhere else, standing still.</summary>
    public void Place(Vector3 at, float yaw, float speed = 0f)
    {
        if (Transform3D == null) return;
        Transform3D.Position = at; Transform3D.Rotation = new Vector3(0f, yaw, 0f); Forward = Quaternion.Euler(0f, yaw, 0f) * new Vector3(0f, 0f, -1f);
        m_Settle = 2; m_Before = Forward * speed; AirTime = 0f; Steered = 0f; Lift = 0f; m_HitPause = 0.3f; Ride?.Placed();
        if (m_Body != null) { m_Body.LinearVelocity = Forward * speed; m_Body.AngularVelocity = Vector3.Zero; }
    }

    /// <summary>The angle from the nose of the car to a point on the ground, -1 to 1 for the steering wheel.</summary>
    public float SteerTo(Vector3 target, float sharpness = 1.6f)
    {
        Vector3 d = target - Position; float right = d.X * -Forward.Z + d.Z * Forward.X, front = d.X * Forward.X + d.Z * Forward.Z;
        return Mathf.Clamp(MathF.Atan2(right, front) * sharpness, -1f, 1f);
    }
    /// <summary>Metres from a point to the outside of the car, seen from above.</summary>
    public float Distance(Vector3 p)
    {
        if (Data is not { } d) return float.MaxValue;
        Vector3 v = p - Position; float along = v.X * Forward.X + v.Z * Forward.Z - (d.FrontAxle + d.RearAxle) * 0.5f, side = v.X * -Forward.Z + v.Z * Forward.X;
        return new Vector2(Mathf.Max(Mathf.Abs(along) - (d.FrontAxle - d.RearAxle) * 0.5f - d.Overhang, 0f), Mathf.Max(Mathf.Abs(side) - d.Track - 0.1f, 0f)).Length();
    }
    /// <summary>Is this point at about its height, and not on a roof or in the street below it?</summary>
    public bool Level(Vector3 p) => MathF.Abs(p.Y - Position.Y) < 2.2f;
    /// <summary>The place beside a front door, on the left (-1) or right (1).</summary>
    public Vector3 Door(int side) => Position + new Vector3(-Forward.Z, 0f, Forward.X) * (side * ((Data?.Track ?? 1f) + 0.75f)) + Forward * 0.25f;
}
