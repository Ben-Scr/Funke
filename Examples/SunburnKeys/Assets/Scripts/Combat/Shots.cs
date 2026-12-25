using System;
using Funke;
using Funke.Physics;

/// <summary>Bullets: they arrive at once, and what they hit decides what happens.</summary>
public static class Shots
{
    private static PhysicsLayer? s_Layers;
    private static PhysicsLayer Layers => s_Layers ??= PhysicsLayer.FromName("World") | PhysicsLayer.FromName("Car") | PhysicsLayer.FromName("Prop") | PhysicsLayer.FromName("Person");
    [ResetOnPlay] private static void Forget() => s_Layers = null;

    /// <summary>muzzle: metres from the middle of the person or car to where the bullet is first seen. car: the one it is fired from.</summary>
    public static void Fire(Vector3 from, Vector3 way, float muzzle, WeaponData w, PersonHealth? by, CarBody? car, float unsteady)
    {
        Vector3 mouth = from + way * muzzle; Effects.Play("Flash", mouth, way, 5); Sfx.Play(w.Sound, w.Volume, from); if (by != null && by == Player.Current?.Health) Crimes.Happen(Crime.Gunfire, from); Alarm.Raise(Fright.Shot, from, w.Loud); if (by != null && by == Player.Current?.Health) CameraFollow.Current?.Bump(w.Kick);
        Vector3 last = mouth; QueryFilter3D filter = new(Layers, false, car?.Entity ?? by?.Entity);
        for (int i = 0; i < w.Pellets; i++)
        {
            float turn = (Dice.Roll() + Dice.Roll() - 1f) * (w.Spread + unsteady) * Mathf.Deg2Rad, c = MathF.Cos(turn), s = MathF.Sin(turn); Vector3 d = new(way.X * c - way.Z * s, way.Y, way.X * s + way.Z * c);
            bool hit = Physics3D.Raycast(from, d, out RaycastHit3D what, w.Range, filter); Vector3 end = hit ? what.Point : from + d * w.Range; float far = w.Range; PoliceHelicopter? sky = by == null ? null : PoliceHelicopter.Current; bool above = sky?.Meets(from, d, hit ? what.Distance : w.Range, out far) == true && TownPeople.Current?.IsOfficer(by!) != true; if (above) end = from + d * far;
            last = end; if (Vector3.Distance(from, end) > muzzle) Tracers.Current?.Draw(mouth, end);
            if (above) sky!.Take(new Hurt(w.Damage * w.OnCars, Blow.Bullet, end, d, by)); else if (hit) Arrive(what, d, w, by);
        }
        if (by != null && by == Player.Current?.Health) Party.Shot(w, mouth, last);
    }
    private static void Arrive(RaycastHit3D hit, Vector3 way, WeaponData w, PersonHealth? by)
    {
        // The police do not harm each other: there are too many of them around one person. Without a shooter it is one of their vehicles.
        bool law = by == null || TownPeople.Current?.IsOfficer(by) == true; Entity e = hit.Entity; Hurt h = new(w.Damage, Blow.Bullet, hit.Point, way, by);
        if (e.GetComponent<PersonHealth>() is { } person) { if (law && TownPeople.Current?.IsOfficer(person) == true) return; person.Take(h); if (!person.Dead) { if (Dice.Roll() < w.KnockDown) person.Fall?.Push(way * 4f); else person.Walker?.Nudge(way * w.Push); } Sfx.Play("Thud", 0.4f, hit.Point); return; }
        if (e.GetComponent<CarBody>() is { } car) { if (!law || Dispatch.Current?.Of(car) == null) car.Damage?.Take(h with { Amount = w.Damage * w.OnCars }); Effects.Play("Spark", hit.Point, hit.Normal, 5); Sfx.Play("Metal", 0.55f, hit.Point); return; }
        if (e.GetComponent<Rigidbody3D>() is { BodyType: BodyType.Dynamic } body) { body.AddForceAtPosition(way * (w.Push * 14f), hit.Point, ForceMode3D.Impulse); Effects.Play("Spark", hit.Point, hit.Normal, 3); }
        else Effects.Play("Dust", hit.Point, hit.Normal, 4);
        Sfx.Play("Ricochet", 0.4f, hit.Point);
    }
}
