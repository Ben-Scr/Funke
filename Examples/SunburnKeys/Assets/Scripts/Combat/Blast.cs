using System;
using Funke;
using Funke.Physics;

/// <summary>An explosion: hurts and throws everybody near by, damages cars, which may go up as well, and throws loose things about.</summary>
public static class Blast
{
    // How often a car right beside it catches fire.
    private const float k_Catches = 0.7f;
    private static readonly OverlapHit3D[] s_Near = new OverlapHit3D[48];

    public static void At(Vector3 at, float radius, float damage, PersonHealth? by, CarBody? from = null)
    {
        Effects.Play("Fireball", at, Vector3.Up, 26); Effects.Play("Smoke", at + Vector3.Up, Vector3.Up, 20); Effects.Play("Spark", at, Vector3.Up, 24); Effects.Play("Debris", at, Vector3.Up, 16); if (at.Y < 3f && !Sea.At(at)) Effects.Scorch(new Vector3(at.X, 0f, at.Z), radius * 0.36f);
        Sfx.Play("Explosion", 1f, at); Alarm.Raise(Fright.Shot, at, 45f); CameraFollow.Current?.Bump(2.4f * Sfx.Near(at)); if (Player.Current is { } me) Mix.Deafen(1.1f - CarEyes.Flat(me.Position, at) / (radius * 2.5f));
        foreach (PersonHealth h in PersonHealth.All.ToArray()) if (h.Entity.IsEnabled && Reach(h.Position, at, radius) is > 0f and var s) h.Take(new Hurt(damage * s, Blow.Blast, h.Position + Vector3.Up, Way(h.Position, at), by));
        if (Player.Current is { Car: { } own } p && own != from && Reach(own.Position, at, radius) is > 0f and var near) p.Health?.Take(new Hurt(damage * near * 0.25f, Blow.Blast, own.Position, Vector3.Up, by));
        foreach (CarBody c in CarBody.All.ToArray())
        {
            if (c == from || !c.Entity.IsEnabled || Reach(c.Position, at, radius + 1.5f) is not (> 0f and var s)) continue;
            if (c.Entity.GetComponent<Rigidbody3D>() is { } body) body.LinearVelocity += Way(c.Position, at) * (9f * s) + new Vector3(0f, 3.5f * s, 0f); c.Damage?.Take(new Hurt(damage * 0.85f * s, Blow.Blast, c.Position + (at - c.Position).Normalized() * 1.5f, Way(c.Position, at), by));
            if (s > 0.5f && Dice.Chance(k_Catches)) c.Damage?.Ignite();
        }
        QueryResult3D found = Physics3D.OverlapSphere(at, radius, s_Near, PhysicsLayer.FromName("Prop"));
        for (int i = 0; i < Math.Min(found.Count, s_Near.Length); i++) if (s_Near[i].Entity.GetComponent<Rigidbody3D>() is { BodyType: BodyType.Dynamic, Entity.Transform3D: { } t } body) { float s = Reach(t.WorldPosition, at, radius + 1f); body.LinearVelocity += Way(t.WorldPosition, at) * (13f * s) + new Vector3(0f, 7f * s, 0f); body.AngularVelocity += new Vector3(Dice.Roll() - 0.5f, Dice.Roll() - 0.5f, Dice.Roll() - 0.5f) * (12f * s); }
    }
    /// <summary>1 in the middle, 0 at the edge.</summary>
    private static float Reach(Vector3 p, Vector3 at, float radius) => MathF.Abs(p.Y - at.Y) > radius ? 0f : Mathf.Clamp01(1.15f - CarEyes.Flat(p, at) / radius);
    private static Vector3 Way(Vector3 p, Vector3 at) { Vector3 d = p - at; d.Y = 0f; return d.Length() < 0.1f ? new Vector3(1f, 0f, 0f) : d.Normalized(); }
}
