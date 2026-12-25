using System;
using System.Collections.Generic;
using Funke;

/// <summary>A driver who has had enough: leaves the lanes, comes after the player and rams them. When the player walks, they get out as well.</summary>
public static class CarChase
{
    /// <summary>All who are after the player right now.</summary>
    public static readonly List<TownCar> Now = new();
    private static readonly Dictionary<TownCar, Hunt> s_Hunts = new();
    private static readonly string[] s_Done = { "THAT'S FOR MY CAR!", "NOW WE'RE EVEN!", "LEARNED IT NOW?" };
    [ResetOnPlay] private static void Forget() { Now.Clear(); s_Hunts.Clear(); }
    private sealed class Hunt { public readonly WildDriving Wheel = new(); public float Left, Rest, Look, Home; public int Rams; public Vector3 To; public bool Over; }

    public static void Begin(TownCar c)
    {
        if (c.State == CarState.Chase || !c.Shown || Player.Current?.Health is not { Dead: false }) return;
        TemperData t = Drivers.Of(c).Temper; Traffic.Current!.LeaveRoad(c); c.State = CarState.Chase; c.Aboard = true; c.Body.Driven = true; c.Body.Blink = 0; c.Body.SpeedLimit = float.MaxValue;
        s_Hunts[c] = new Hunt { Left = t.ChaseSeconds, Rams = t.Rams, Rest = 0.7f, To = Player.Current.Position }; Now.Add(c); DriverMood.Honk(c, true); Speech.Say(c.Body.Entity, CitizenFear.Angry(t, true), 2.4f);
    }
    /// <summary>It hit something. Hitting the player is what they wanted.</summary>
    public static void Hit(TownCar c, bool player, float power)
    {
        if (!s_Hunts.TryGetValue(c, out Hunt? h) || !player || h.Over || h.Rest > 0f || power < 2f) return;
        h.Rest = 1f; h.Wheel.Back = 0f; if (--h.Rams > 0) { DriverMood.Honk(c, true); return; }
        Speech.Say(c.Body.Entity, CitizenFear.One(s_Done), 2.6f); h.Over = true; h.Home = 14f;
    }
    /// <summary>Enough: back to the road.</summary>
    public static void Stop(TownCar c) { if (s_Hunts.TryGetValue(c, out Hunt? h) && !h.Over) { h.Over = true; h.Home = 14f; } }
    /// <summary>Out of sight, or the car changed hands.</summary>
    public static void Forget(TownCar c) { Now.Remove(c); s_Hunts.Remove(c); }

    public static void Step(TownCar c, float dt)
    {
        CarBody car = c.Body; if (!s_Hunts.TryGetValue(c, out Hunt? h) || Player.Current is not { } p) { Traffic.Current!.Leave(c); return; }
        float v = car.ForwardSpeed, far = CarEyes.Flat(car.Position, p.Position); h.Left -= dt; h.Rest -= dt; h.Look -= dt;
        if (!h.Over && (h.Left <= 0f || far > 95f || p.Health is { Dead: true })) { h.Over = true; h.Home = 14f; }
        if (h.Over) { Home(c, h, dt); return; }
        if (p.Car == null && far < 12f) { CarHands.Hold(car); if (MathF.Abs(v) < 2.5f) { Forget(c); Drivers.Confront(c); } return; }
        if (h.Rest > 0f) { car.Throttle = 0f; car.Steering = 0f; car.Handbrake = h.Rest > 0.5f; return; }
        // Aim where the player will be, the further away the more.
        Vector3 goal = p.Position + (p.Car?.Velocity ?? Vector3.Zero) * Mathf.Clamp(far / 26f, 0f, 0.8f); if (h.Look <= 0f) { h.Look = 0.2f; h.To = PlayerTrail.Current?.Toward(car.Position, goal) ?? goal; } else if (CarEyes.Flat(h.To, goal) < 6f) h.To = goal;
        h.Wheel.Drive(car, h.To, dt, float.MaxValue);
    }

    /// <summary>Back to the nearest lane, and on with the day.</summary>
    private static void Home(TownCar c, Hunt h, float dt)
    {
        if ((h.Home -= dt) <= 0f) { Forget(c); Traffic.Current!.Leave(c); return; }
        CarBody car = c.Body; Lane? best = null; float at = 0f, near = 60f;
        foreach (Lane l in RoadMap.Current!.Lanes) if (l.Kind == LaneKind.Road && l.Length > 25f) { float s = l.Near(car.Position + car.Forward * 6f, out float away); if (s > l.Length - 14f) continue; away += (1f - Vector3.Dot(l.Direction(s), car.Forward)) * 5f; if (away < near) { near = away; best = l; at = s; } }
        if (best == null) { h.Home = 0f; return; }
        float own = best.Near(car.Position, out float off); if (off < 2.2f && Vector3.Dot(best.Direction(own), car.Forward) > 0.8f && own < best.Length - 8f) { Forget(c); c.Put(best, own, MathF.Max(0f, car.ForwardSpeed)); c.State = CarState.Driving; return; }
        h.Wheel.Drive(car, best.Point(MathF.Min(at + 5f, best.Length - 6f)), dt, 9f);
    }
}
