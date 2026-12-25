using System;
using System.Collections.Generic;
using Funke;
using Funke.Physics;

/// <summary>Everything the mod menu can set off. The test commands use the same functions.</summary>
public static class ModEvents
{
    private static readonly List<CarBody> s_Made = new();
    [ResetOnPlay] private static void Forget() => s_Made.Clear();
    private static Vector3 Here => Player.Current?.Position ?? Vector3.Zero;

    public static void Panic() => Alarm.Raise(Fright.Hurt, Here, 40f);
    public static void Theft() => Alarm.Raise(Fright.Theft, Here, 25f);
    public static void Shots() => Alarm.Raise(Fright.Shot, Here, 45f);
    /// <summary>Everybody near by goes for the player.</summary>
    public static void Mob() { foreach (Citizen c in TownPeople.Current?.All.ToArray() ?? System.Array.Empty<Citizen>()) if (c.Body != null && c.Doing is not (Doing.Dead or Doing.Down or Doing.Inside) && CarEyes.Flat(c.Position, Here) < 28f) CitizenFight.Begin(c); }
    /// <summary>The same, and everybody brings something: bats, knives and pistols.</summary>
    public static void ArmedMob()
    {
        if (Armoury.Current is not { } a) return; int i = 0; Mob();
        foreach (Citizen c in TownPeople.Current?.All.ToArray() ?? System.Array.Empty<Citizen>()) if (c.Doing == Doing.Fight && c.Arms is { } arms && a.Weapons.Count > 3) { WeaponData w = a.Weapons[1 + i++ % 3]; arms.Endless = true; arms.Give(w, w.Magazine); arms.Take(w); arms.Raise(true); }
    }
    /// <summary>The nearest driver comes after the player.</summary>
    public static void Hunt() { TownCar? best = null; foreach (TownCar c in Traffic.Current?.Cars ?? new()) if (c.Shown && c.State == CarState.Driving && c.Body != Player.Current?.Car && (best == null || CarEyes.Flat(c.Position, Here) < CarEyes.Flat(best.Position, Here))) best = c; if (best != null) CarChase.Begin(best); }
    public static void Calm()
    {
        foreach (Citizen c in TownPeople.Current?.All.ToArray() ?? System.Array.Empty<Citizen>()) if (c.Doing == Doing.Fight) CitizenFight.End(c, false); else if (c.Doing is Doing.Run or Doing.Cower or Doing.Shout or Doing.Call) c.Left = 0f;
        foreach (TownCar c in CarChase.Now.ToArray()) CarChase.Stop(c);
    }
    public static void KnockOut() { if (Mods.Safe) Mods.SetSafe(false); Player.Current?.Health?.Take(new Hurt(999f, Blow.Fist, Here, new Vector3(0f, 0f, 1f))); }
    /// <summary>A weapon by its number, with everything that belongs to it.</summary>
    public static void Arm(int index) { if (Player.Current?.Arms is not { } arms || Armoury.Current is not { } a) return; if (index > 0 && index < a.Weapons.Count) arms.Give(a.Weapons[index], a.Weapons[index].Found * 3); PlayerArms.Take(arms, index); }
    public static void Refill() { if (Player.Current?.Arms is { } arms) foreach (Arms.Owned o in arms.All.ToArray()) { o.Loaded = o.Data.Magazine; arms.Give(o.Data, o.Data.Most); } }
    public static CarBody? Nearest(bool own = false)
    {
        CarBody? best = null; foreach (CarBody c in CarBody.All) if (c.Entity.IsEnabled && (own || c != Player.Current?.Car) && c.Distance(Here) < 60f && (best == null || c.Distance(Here) < best.Distance(Here))) best = c;
        return best;
    }
    public static void Ring() { CarBody? best = null; foreach (CarBody c in CarBody.All) if (c.Entity.IsEnabled && !c.Driven && c.Distance(Here) < 60f && (best == null || c.Distance(Here) < best.Distance(Here))) best = c; best?.Entity.GetComponent<CarDoors>()?.Ring(12f); }
    /// <summary>A new car in front of the player. The oldest of them goes when there are more than six.</summary>
    public static void Bring(string kind)
    {
        if (Player.Current is not { } p || (ParkedCars.Current?.Kinds.Find(k => k.Name == kind + ".prefab" || k.Name == kind) ?? Traffic.Current?.Kinds.Find(k => k.Name.StartsWith(kind)) ?? ParkedCars.Current?.Kinds.Find(k => k.Name.StartsWith(kind)) ?? Dispatch.Current?.Units.Find(u => u.Car?.Name.StartsWith(kind) == true)?.Car) is not { } prefab) return;
        Vector3 f = p.Car?.Forward ?? p.Person?.Facing ?? new Vector3(0f, 0f, 1f), at = Here + f * (p.Car != null ? 8f : 4.5f); at.Y = MathF.Max(0f, Here.Y) + 0.1f;
        // Something is there already: a little further around.
        for (int i = 1; i < 8 && Physics3D.CheckCapsule(at + new Vector3(0f, 1.2f, 0f) + f * 1.2f, at + new Vector3(0f, 1.2f, 0f) - f * 1.2f, 1f, PhysicsLayer.FromName("Car") | PhysicsLayer.FromName("World")); i++) { float turn = i * 0.785f, c = System.MathF.Cos(turn), s = System.MathF.Sin(turn); at = Here + new Vector3(f.X * c - f.Z * s, 0f, f.X * s + f.Z * c) * (p.Car != null ? 8f : 5f); at.Y = MathF.Max(0f, Here.Y) + 0.1f; }
        if (Entity.Instantiate3D(prefab, at, new Vector3(0f, System.MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg + (p.Car != null ? 0f : 90f), 0f)).GetComponent<CarBody>() is not { } car) return;
        // A prefab has no values before it is placed, so what it is only shows now.
        if (car.Kind is VehicleKind.Boat or VehicleKind.Plane) { Afloat(p, car); return; }
        if (car.Entity.GetComponent<CarLook>() is { Body: { } paint } && car.Data is { OwnColor: false, Official: false } && Traffic.Current?.Paints is { Count: > 0 } paints) paint.Color = paints[s_Made.Count * 5 % paints.Count];
        Keep(p, car);
    }
    private static void Keep(Player p, CarBody car)
    {
        s_Made.RemoveAll(c => !CarBody.All.Contains(c)); s_Made.Add(car); if (s_Made.Count > 6 && s_Made.Find(c => c != p.Car) is { } old) { s_Made.Remove(old); old.Entity.Destroy(); }
    }
    /// <summary>On the nearest open water, with the player in it.</summary>
    private static void Afloat(Player p, CarBody made)
    {
        for (float r = 0f; r < 170f; r += 3f) for (int i = 0; i < 20; i++)
        {
            float a = i * MathF.Tau / 20f; Vector3 way = new(MathF.Cos(a), 0f, MathF.Sin(a)), at = Here + way * r; at.Y = Sea.Level; bool free = Sea.Back(at).Length() == 0f; for (int k = 0; k < 8 && free; k++) free = Sea.At(at + new Vector3(MathF.Cos(k * 0.785f), 0f, MathF.Sin(k * 0.785f)) * 9f); if (!free) continue;
            foreach (CarBody c in CarBody.All) if (c != made && c.Entity.IsEnabled && CarEyes.Flat(c.Position, at) < 14f) free = false; if (!free || !p.OnFoot && !p.Leave(true)) continue;
            made.Place(at, MathF.Atan2(-way.X, -way.Z) * Mathf.Rad2Deg); p.Sit(made); Keep(p, made); return;
        }
        made.Entity.Destroy(); Screens.Current?.Say("NO WATER NEAR BY");
    }
    /// <summary>The police lose sight of the player at once.</summary>
    public static void LoseThem() => Wanted.Current?.Lose();
    public static void RoadBlock() { if (Player.Current?.Car is not { } car || RoadBlocks.Current?.Build(car, true) != true) Screens.Current?.Say("ONLY WHILE YOU DRIVE ON A LONG ROAD"); }
    /// <summary>The nearest person has seen the player do something, and calls.</summary>
    public static void Witness()
    {
        Citizen? best = null; foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c is { Body: not null, Officer: null } && c.Doing is Doing.Walk or Doing.Stay && c.Body != null && c.Officer == null && Counter.Of(c) == null && (best == null || CarEyes.Flat(c.Position, Here) < CarEyes.Flat(best.Position, Here))) best = c;
        if (best == null || Player.Current is not { } p) return; best.Saw = Crimes.Made(Crime.Theft, p); CitizenFear.Call(best);
    }
    public static void HotPlace() { if (Wanted.Current is { Rules: { } r } w && Player.Current is { } p) { w.Looks.Look(p); w.Hots.Add(new Wanted.Hot { At = Here, Radius = r.HotRadius, Left = r.HotSeconds }); } }
    public static void Travel(Landmark to) => Player.Current?.Travel(new Vector3(to.X, 0.1f, to.Z));
}
