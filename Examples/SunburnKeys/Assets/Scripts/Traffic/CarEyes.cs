using System;
using System.Collections.Generic;
using Funke;

/// <summary>What stands or moves in the way of a real car and is not on a lane: the player's car, people, cars that were left behind.</summary>
public static class CarEyes
{
    private static readonly List<CarBody> s_Cars = new();
    private static readonly List<(Vector3 At, Vector3 Soon, Vector3 Velocity)> s_People = new();
    /// <summary>aside: looks along a way this many metres to the right. from: begins this far ahead of the middle of the car. gap: metres to the nose. Returns what it is, or nothing.</summary>
    public static string Look(TownCar c, float far, float aside, out float gap, out float speed, float from = 1.4f)
    {
        gap = 999f; speed = 0f; Vector3 me = c.Body.Position; s_Cars.Clear(); s_People.Clear(); float around = far + 7f;
        foreach (CarBody b in CarBody.All) if (b != c.Body && b.Entity.IsEnabled && b.Level(me) && Flat(b.Position, me) < around && (Traffic.Current?.Of(b) is not { State: CarState.Driving or CarState.Parked } o || Swerves(o))) s_Cars.Add(b);
        foreach (Walker w in Walker.All) if (w.Entity.IsEnabled && w.Transform3D is { } t && Flat(t.Position, me) < around) { Vector3 v = w.Facing * w.Speed; s_People.Add((t.Position, t.Position + v * 0.6f, v)); }
        if (s_Cars.Count + s_People.Count == 0) return "";
        for (float d = from; d < far + c.Half; d += 0.9f)
        {
            Vector3 p = c.Ahead(d, aside), way = c.Ahead(d + 0.5f, aside) - p; way = way.Normalized();
            foreach (CarBody b in s_Cars) if (b.Distance(p) < 1.2f) { gap = d - c.Half; speed = MathF.Max(0f, Vector3.Dot(b.Velocity, way)); return Traffic.Current?.Of(b) is { } o && Swerves(o) ? "swerve" : b.Driven ? "player" : "thing"; }
            foreach ((Vector3 at, Vector3 soon, Vector3 v) in s_People) if (Flat(at, p) < 1.45f || d > 4f && Flat(soon, p) < 1.3f) { gap = d - c.Half - 0.4f; speed = MathF.Max(0f, Vector3.Dot(v, way)); return "person"; }
        }
        return "";
    }
    /// <summary>It drives around something, on a lane that is not its own.</summary>
    private static bool Swerves(TownCar c) => c.State == CarState.Driving && MathF.Abs(c.DodgeNow) > 1f;
    public static float Flat(Vector3 a, Vector3 b) { float x = a.X - b.X, z = a.Z - b.Z; return MathF.Sqrt(x * x + z * z); }
}
