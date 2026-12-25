using System;
using Funke;
using Funke.Physics;

/// <summary>Driving straight at a point without lanes or rules, as angry drivers and the police do: feels for walls, backs up when stuck. Remembers one car.</summary>
public sealed class WildDriving
{
    private static PhysicsLayer? s_World, s_Both;
    [ResetOnPlay] private static void Forget() { s_World = null; s_Both = null; }
    /// <summary>Seconds that it has been standing although it wants to move, and that it still backs up.</summary>
    public float Stuck { get; private set; }
    public float Back { get; set; }
    /// <summary>How often it had to back up since it last got going.</summary>
    public int Tries { get; private set; }
    private float m_Went;

    /// <summary>others: steers around other cars as well, but not around this one.</summary>
    public void Drive(CarBody car, Vector3 to, float dt, float limit, bool others = false, CarBody? but = null)
    {
        float v = car.ForwardSpeed; car.Handbrake = false; car.SpeedLimit = limit; if (MathF.Abs(v) > 5f) { if ((m_Went += dt) > 1.5f) Tries = 0; } else m_Went = 0f;
        if (Back > 0f) { Back -= dt; car.Throttle = -1f; car.Steering = -car.SteerTo(to, 2f); return; }
        Stuck = MathF.Abs(v) < 1.2f && limit > 1.5f ? Stuck + dt : 0f; if (Stuck > 0.9f) { Stuck = 0f; Tries++; Back = 0.9f + 0.4f * Dice.Roll(); return; }
        if (Sea.Ahead(car, 0.75f)) { car.Steering = car.SteerTo(to, 1.7f); car.Throttle = v > 1.5f ? -1f : 0f; car.Handbrake = v > 6f; if (v < 2f) { Stuck = 0f; Tries++; Back = 1.1f; } return; }
        float steer = car.SteerTo(to, 1.7f), turn = MathF.Abs(steer), reach = 5f + MathF.Abs(v) * 0.55f; Vector3 f = car.Forward, side = TownCar.Right(f), from = car.Position + new Vector3(0f, 0.9f, 0f) + f * 2f;
        float left = Free(from - side * 0.8f, (f - side * 0.22f).Normalized(), reach, car, others, but), right = Free(from + side * 0.8f, (f + side * 0.22f).Normalized(), reach, car, others, but), ahead = CarEyes.Flat(to, car.Position);
        if (MathF.Min(left, right) < MathF.Min(reach, ahead) * 0.98f) steer = Mathf.Clamp(steer * 0.35f + (right > left ? 1f : -1f) * (1f - MathF.Min(left, right) / reach) * 1.8f, -1f, 1f);
        car.Steering = steer; car.Throttle = turn > 0.85f && MathF.Abs(v) > 13f || others && MathF.Min(left, right) < 3f + MathF.Abs(v) * 0.16f && MathF.Abs(v) > 9f ? -0.5f : 1f;
    }
    private static float Free(Vector3 from, Vector3 way, float far, CarBody self, bool others, CarBody? but)
    {
        s_World ??= PhysicsLayer.FromName("World"); s_Both ??= s_World.Value | PhysicsLayer.FromName("Car");
        return Physics3D.Raycast(from, way, out RaycastHit3D hit, far, new QueryFilter3D(others ? s_Both.Value : s_World.Value, false, self.Entity)) && hit.Normal.Y < 0.6f && (but == null || hit.Entity != but.Entity) ? hit.Distance : far;
    }
}
