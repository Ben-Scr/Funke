using System;
using Funke;

/// <summary>Where a blow lands: on the nearest person in front, otherwise on a car.</summary>
public static class Melee
{
    public static void Land(Arms who, WeaponData w)
    {
        if (who.Walker is not { Transform3D: { } own } walker) return;
        Vector3 at = own.Position, f = walker.Facing; PersonHealth? best = null; float near = w.Range;
        foreach (PersonHealth h in PersonHealth.All)
        {
            if (h == who.Health || h.Dead || !h.Entity.IsEnabled) continue;
            Vector3 to = h.Position - at; if (MathF.Abs(to.Y) > 2f) continue; to.Y = 0f; float d = to.Length(); if (d < near && (d < 0.7f || Vector3.Dot(to / d, f) > 0.4f)) { near = d; best = h; }
        }
        Blow how = w.HitSound == "Blade" ? Blow.Blade : w == Armoury.Fists ? Blow.Fist : Blow.Club;
        if (best != null)
        {
            Vector3 way = best.Position - at; way.Y = 0f; way = way.Length() > 0.1f ? way.Normalized() : f; best.Take(new Hurt(w.Damage * who.Strength, how, best.Position + new Vector3(0f, 1.35f, 0f), way, who.Health));
            if (!best.Dead) { if (Dice.Roll() < w.KnockDown) best.Fall?.Push(way * 4f); else best.Walker?.Nudge(way * w.Push); }
            Sfx.Play(w.HitSound, w.Volume, at); if (who == Player.Current?.Arms || best == Player.Current?.Health) CameraFollow.Current?.Bump(w.Kick); Alarm.Raise(Fright.Hurt, at, 12f); return;
        }
        foreach (CarBody c in CarBody.All)
            if (c.Entity.IsEnabled && c.Level(at) && c.Distance(at + f * 0.5f) < 0.75f) { Vector3 point = at + f * 0.9f + new Vector3(0f, 0.9f, 0f); c.Damage?.Take(new Hurt(w.Damage * w.OnCars * who.Strength, how, point, f, who.Health)); Sfx.Play("Metal", 0.5f, at); Effects.Play("Spark", point, f * -1f, 3); return; }
    }
}
