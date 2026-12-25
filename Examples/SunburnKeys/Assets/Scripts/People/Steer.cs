using System;
using Funke;
using Funke.Physics;

/// <summary>Finds a way on foot without a map: looks around in a fan and takes the free direction that fits best.</summary>
public static class Steer
{
    private static PhysicsLayer? s_Solid, s_World;
    [ResetOnPlay] private static void Forget() { s_Solid = null; s_World = null; }
    private static PhysicsLayer Solid => s_Solid ??= PhysicsLayer.FromName("World") | PhysicsLayer.FromName("Car") | PhysicsLayer.FromName("Prop");

    /// <summary>far: metres that have to be free. loose: how much chance there is in it, for people who panic.</summary>
    public static Vector3 Way(Vector3 at, Vector3 want, Entity self, float far, float loose = 0f)
    {
        want.Y = 0f; if (want.Length() < 0.1f) return want; float start = MathF.Atan2(want.Z, want.X), best = float.MinValue; Vector3 way = want.Normalized();
        for (int i = 0; i < 9; i++)
        {
            float a = start + (i + 1) / 2 * (i % 2 == 0 ? 1f : -1f) * 0.5f; Vector3 d = new(MathF.Cos(a), 0f, MathF.Sin(a));
            float free = Physics3D.Raycast(at + new Vector3(0f, 0.7f, 0f) + d * 0.35f, d, out RaycastHit3D hit, far, new QueryFilter3D(Solid, false, self)) ? hit.Distance : far;
            if (i == 0 && free >= far && loose <= 0f) return d;
            float good = MathF.Min(free, 3f + loose * 4f) + 3f * MathF.Cos(a - start) + 1.2f * loose * Dice.Roll(); if (good > best) { best = good; way = d; }
        }
        return way;
    }
    /// <summary>Towards something close, around whatever is in between. side is the one they began to go around on, so they do not turn back half-way.</summary>
    public static Vector3 Around(Vector3 at, Vector3 want, Entity self, float far, ref float side)
    {
        want.Y = 0f; if (want.Length() < 0.1f) return want; float start = MathF.Atan2(want.Z, want.X), best = float.MinValue, turned = 0f; Vector3 way = want.Normalized(); QueryFilter3D solid = new(Solid, false, self);
        if (Physics3D.Raycast(at + new Vector3(0f, 0.7f, 0f), way, out RaycastHit3D first, MathF.Min(far, 6f), solid) && first.Entity.GetComponent<CarBody>() is { } car && CarDetour.Way(car, at, at + way * far, out Vector3 round)) return round;
        float Free(Vector3 d, float reach) => Physics3D.Raycast(at + new Vector3(0f, 0.7f, 0f), d, out RaycastHit3D hit, reach, solid) ? hit.Distance : reach;
        if (Free(way, MathF.Max(0.6f, MathF.Min(far, 5f) - 0.5f)) >= MathF.Min(far, 5f) - 0.55f) { side = 0f; return way; }
        for (int i = 1; i < 11; i++)
        {
            float turn = (i + 1) / 2 * (i % 2 == 0 ? 1f : -1f) * 0.42f; Vector3 d = new(MathF.Cos(start + turn), 0f, MathF.Sin(start + turn));
            float good = Free(d, 2.4f) * 1.5f + 2.2f * MathF.Cos(turn) + (side * turn > 0f ? 3.5f : 0f); if (good > best) { best = good; way = d; turned = turn; }
        }
        side = MathF.Sign(turned); return way;
    }
    /// <summary>Is there a wall between two points?</summary>
    public static bool Blocked(Vector3 a, Vector3 b) { Vector3 d = b - a; float far = d.Length(); return far > 0.5f && Physics3D.Raycast(a + new Vector3(0f, 1.1f, 0f), d / far, out _, far, new QueryFilter3D(s_World ??= PhysicsLayer.FromName("World"), false)); }
}
