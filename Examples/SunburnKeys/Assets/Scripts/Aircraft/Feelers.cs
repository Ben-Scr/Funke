using System;
using Funke;
using Funke.Physics;

/// <summary>Wings and rotors reach further than the box that stands for the body. They feel for walls with rays.</summary>
public static class Feelers
{
    private static PhysicsLayer? s_World;
    [ResetOnPlay] private static void Forget() => s_World = null;

    /// <summary>From one point to another, both given as right, up and ahead of the aircraft: is there a wall? away: the way out of it.</summary>
    public static bool Touch(CarBody car, Vector3 from, Vector3 to, out Vector3 at, out Vector3 away)
    {
        Vector3 f = car.Forward, side = TownCar.Right(f), me = car.Position; Vector3 World(Vector3 p) => me + side * p.X + Vector3.Up * p.Y + f * p.Z;
        Vector3 a = World(from), way = World(to) - a; float far = way.Length(); at = away = Vector3.Zero;
        if (!Physics3D.Raycast(a, way / far, out RaycastHit3D hit, far, new QueryFilter3D(s_World ??= PhysicsLayer.FromName("World"), false, car.Entity))) return false;
        at = hit.Point; away = new Vector3(hit.Normal.X, 0f, hit.Normal.Z); away = away.Length() > 0.1f ? away.Normalized() : way * (-1f / far); return true;
    }
    /// <summary>Sparks, a little damage, and the speed that takes it out again. At speed it is the end.</summary>
    public static Vector3 Scrape(CarBody car, Vector3 v, Vector3 at, Vector3 away, float deadly, float harm)
    {
        float into = MathF.Max(0f, -Vector3.Dot(v, away)); if (into > deadly) { car.Damage?.Explode(); return v; }
        car.Damage?.Take(new Hurt(harm, Blow.Car, at, away)); if (Time.FrameCount % 3 == 0) Effects.Play("Spark", at, away, 5); if (Time.FrameCount % 9 == 0) Sfx.Play("Metal", 0.6f, at);
        return v + away * (into + 2.5f);
    }
}
