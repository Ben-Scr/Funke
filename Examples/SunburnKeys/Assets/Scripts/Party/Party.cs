using System;
using System.Collections.Generic;
using Funke;

/// <summary>Playing together. Everybody has the whole game to themselves, with their own traffic, people and police; in a room they also see each other, their cars and their shots.
/// Nobody is the host: each tells the others where they are, and decides alone what a hit does to them.</summary>
public static class Party
{
    private const float k_Every = 1f / 15f;
    private static readonly string[] s_First = { "SUNNY", "LAZY", "SALTY", "LUCKY", "SPEEDY", "SNEAKY", "PINK", "WILD", "SLEEPY", "FANCY", "ROCKY", "MINTY" }, s_Second = { "PELICAN", "GATOR", "CRAB", "FLAMINGO", "IGUANA", "MANATEE", "PARROT", "TURTLE", "GECKO", "DOLPHIN", "HERON", "SHARK" };

    /// <summary>The player is in a room, alone or not.</summary>
    public static bool On => PartyLink.Code != "";
    public static IReadOnlyList<Friend> Friends => s_Friends;
    public static string Name { get { if (s_Name == "") { s_Name = PartyState.Clean(PlayerPrefs.GetString("keys.name", ""), 18); if (s_Name == "") Rename(); } return s_Name; } }

    private static readonly List<Friend> s_Friends = new();
    private static readonly Dictionary<string, CarBody> s_Cars = new();
    private static readonly List<CarBody> s_Made = new();
    private static readonly List<PartyState.Event> s_Events = new();
    private static readonly Dictionary<ulong, Mesh> s_Meshes = new();
    private static readonly PartyState s_Me = new();
    private static string s_Name = "", s_Clothes = "", s_Tag = ""; private static float s_Next; private static int s_Number, s_Count, s_Colors; private static bool s_Was; private static PersonLook? s_Watched;
    [ResetOnPlay] private static void Forget() { s_Friends.Clear(); s_Cars.Clear(); s_Made.Clear(); s_Events.Clear(); s_Meshes.Clear(); s_Name = s_Clothes = s_Tag = ""; s_Next = 0f; s_Number = s_Count = s_Colors = 0; s_Was = false; s_Watched = null; }

    public static void Rename() { int seed = Guid.NewGuid().GetHashCode() & 0x7fffffff; s_Name = s_First[seed % s_First.Length] + " " + s_Second[seed / 97 % s_Second.Length]; PlayerPrefs.SetString("keys.name", s_Name); }
    public static void Leave() { PartyLink.Leave(); End(); }
    /// <summary>Puts the player next to a friend.</summary>
    public static bool Visit(Friend f)
    {
        if (Player.Current is not { Health.Dead: false } p || Room.Current != null) return false; Vector3 at = f.Position; at.Y = MathF.Max(at.Y, 0.05f) + 0.05f;
        p.Travel(at + new Vector3(p.Car != null ? 5f : 1.6f, 0f, 0f)); return true;
    }

    // ---- what the rest of the game tells
    private static void Note(char kind, params string[] what) { if (!On) return; s_Events.Add(new PartyState.Event(++s_Number, kind, what)); if (s_Events.Count > 10) s_Events.RemoveAt(0); s_Next = MathF.Min(s_Next, 0.02f); }
    private static void Swing(string clip, float seconds) => Note('K', clip, PartyState.Num(seconds));
    public static void Shot(WeaponData w, Vector3 from, Vector3 to) { if (On && Armoury.Current?.Weapons.IndexOf(w) is > 0 and var i) Note('S', PartyState.Num(i), PartyState.N(from), PartyState.N(to)); }
    /// <summary>A friend was hit here. Explosions happen in everybody's town, so they are not told.</summary>
    public static void Hit(Friend f, Hurt h) { if (!h.ByPlayer || h.How is Blow.Blast or Blow.Car or Blow.Fire) return; f.Struck = Time.ElapsedTime; Note('H', f.Who, PartyState.Num(h.Amount), PartyState.Num((int)h.How), PartyState.N(h.At), PartyState.N(h.Way)); }
    public static void Hit(CarBody car, Hurt h) { if (h.ByPlayer && h.How is not (Blow.Blast or Blow.Fire) && IdOf(car) is { } id) Note('C', id, PartyState.Num(h.Amount), PartyState.Num((int)h.How), PartyState.N(h.At), PartyState.N(h.Way)); }

    // ---- what friends tell
    public static void Struck(Friend by, Hurt h)
    {
        if (Player.Current is not { Health: { Dead: false } health } p || p.Car == null && !p.HasControl && !GameOn) return; by.Struck = -9f; health.Take(h); if (health.Dead) Screens.Current?.Say($"{by.Name} KNOCKED YOU OUT", 4f); else p.Person?.Nudge(h.Way * 1.5f);
    }
    /// <summary>In a menu the town goes on, but nobody should be hurt before they have begun.</summary>
    private static bool GameOn => Screens.Current is { Began: true };
    public static void CarStruck(string id, Hurt h) { if (CarOf(id) is { Guided: false } car && Player.Current is { } p && (p.Car == car || p.Last == car)) car.Damage?.Take(h); }
    public static Friend? Driver(CarBody car) { foreach (Friend f in s_Friends) if (f.Car == car && f.Drives) return f; return null; }

    // ---- cars have the same name in every town
    public static CarBody? CarOf(string id) => s_Cars.TryGetValue(id, out CarBody? c) ? c : null;
    private static string? IdOf(CarBody car) { foreach ((string id, CarBody c) in s_Cars) if (c == car) return id; return null; }
    /// <summary>Does this player leave the car to a friend? Two who got in at once: the one with the smaller name keeps it.</summary>
    public static bool Yields(CarBody car, PartyState.Ride r, Friend to)
    {
        if (Player.Current is not { } p || car.Guided) return true;
        if (p.Car == car) { if (!r.Driven || string.CompareOrdinal(PartyLink.Me, to.Who) < 0) return false; p.Leave(true); return true; }
        return p.Last != car || r.Driven;
    }
    public static CarBody? Make(PartyState.Ride r)
    {
        // The same car often stands parked in this town as well: then it is that one.
        foreach (CarBody c in CarBody.All) if (!c.Guided && !c.Driven && c.Entity.IsEnabled && CarEyes.Flat(c.Position, r.At) < 6f && KindOf(c) == r.Kind && Hex(c) == r.Paint && Traffic.Current?.Of(c) == null && IdOf(c) == null) { s_Cars[r.Id] = c; return c; }
        if (ParkedCars.Current?.Kinds is not { } kinds || kinds.Find(e => e.Name == r.Kind || e.Name.StartsWith(r.Kind)) is not { } kind || Entity.Instantiate3D(kind, r.At).GetComponent<CarBody>() is not { } car) return null;
        if (car.Data is not { OwnColor: true } && car.Entity.GetComponent<CarLook>() is { Body: { } paint }) paint.Color = SaveGame.Colour(r.Paint); s_Cars[r.Id] = car; s_Made.Add(car); return car;
    }
    private static int Hex(CarBody car) => SaveGame.Hex(car.Entity.GetComponent<CarLook>()?.Body?.Color ?? Color.White);
    private static string KindOf(CarBody car) { string n = car.Entity.Name; int dot = n.IndexOf('.'); return PartyState.Clean(dot > 0 ? n[..dot] : n, 24); }

    public static Mesh? Mesh(ulong id)
    {
        if (s_Meshes.Count == 0 && TownPeople.Current is { } town) { foreach (List<WardrobeData> all in new[] { town.Wardrobes, town.Uniforms }) foreach (WardrobeData w in all) foreach (List<Mesh> part in new[] { w.Heads, w.Hats, w.Tops, w.Legs, w.Feet }) foreach (Mesh m in part) s_Meshes[m.UUID] = m; }
        if (Player.Current?.Clothes?.Now is { } own) foreach (Mesh? m in new[] { own.Head, own.Top, own.Legs, own.Feet }) if (m != null) s_Meshes[m.UUID] = m;
        return id != 0 && s_Meshes.TryGetValue(id, out Mesh? known) ? known : null;
    }

    // ---- every frame, called by Screens
    public static void Tick()
    {
        PartyLink.Tick(); if (On != s_Was) { s_Was = On; if (!On) End(); else { s_Clothes = ""; s_Next = 0f; } GameTime.Apply(); }
        Clean(); if (!On || Player.Current is not { } p || TownPeople.Current is not { Ready: true, Person: { } person }) return; float dt = Time.UnscaledDeltaTime;
        if (p.Look != s_Watched) { if (s_Watched != null) s_Watched.Struck -= Swing; s_Watched = p.Look; if (s_Watched != null) s_Watched.Struck += Swing; }
        HashSet<string> here = new(); foreach ((string who, string state, string clothes) in PartyLink.Others())
        {
            if (!here.Add(who)) continue; Friend? f = s_Friends.Find(x => x.Who == who); bool came = f == null; if (f == null) { if (s_Friends.Count >= 7) continue; f = new Friend(who, s_Colors++, person); s_Friends.Add(f); }
            f.Hear(state, clothes); if (came) Screens.Current?.Say($"{f.Name} IS HERE");
        }
        for (int i = s_Friends.Count - 1; i >= 0; i--) if (!here.Contains(s_Friends[i].Who)) { Screens.Current?.Say($"{s_Friends[i].Name} HAS LEFT"); s_Friends[i].Dispose(); s_Friends.RemoveAt(i); }
        foreach (Friend f in s_Friends) f.Tick(dt); if ((s_Next -= dt) > 0f) return; s_Next = k_Every; Tell(p);
    }
    private static void End() { foreach (Friend f in s_Friends) f.Dispose(); s_Friends.Clear(); s_Events.Clear(); }
    /// <summary>Cars that friends brought along go when nobody sees them any more.</summary>
    private static void Clean()
    {
        for (int i = s_Made.Count - 1; i >= 0; i--)
        {
            CarBody c = s_Made[i]; if (c.Guided || Player.Current is { } p && (p.Car == c || p.Last == c) || CameraFollow.Current is not { } view || CarEyes.Flat(c.Position, view.At) < 110f * CameraFollow.Wide) continue;
            s_Made.RemoveAt(i); if (IdOf(c) is { } id) s_Cars.Remove(id); c.Entity.Destroy();
        }
    }

    private static void Tell(Player p)
    {
        if (p.Person is not { Transform3D: { } t } person || p.Look is not { } look) return; PartyState s = s_Me; s.Name = Name; s.At = p.Car?.Position ?? t.Position; s.Speed = p.Car == null ? person.Velocity : Vector3.Zero; if (person.Speed < 0.05f) s.Speed = Vector3.Zero; Vector3 f = person.Facing; s.Facing = MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg; s.Pace = person.Speed;
        s.Health = p.Health?.Share ?? 1f; s.Dead = p.Health is { Dead: true }; s.Inside = !GameOn; s.Weapon = p.Arms?.Now is { } w && Armoury.Current is { } all ? all.Weapons.IndexOf(w) : 0; s.Act = look.Acts; s.Once = look.ActsOnce; s.Hold = look.Holds; s.Car = null;
        if ((p.Car ?? p.Last) is { Guided: false } car && car.Entity.IsEnabled)
        {
            if (s_Tag == "") s_Tag = Guid.NewGuid().ToString("N")[..8]; string? id = IdOf(car); if (id == null) s_Cars[id = s_Tag + "-" + ++s_Count] = car; CarDamage? d = car.Damage;
            s.Car = new PartyState.Ride { Id = id, Kind = KindOf(car), Paint = Hex(car), Driven = p.Car == car, Hand = car.Handbrake, Siren = car.Siren, Brakes = car.Braking, Wrecked = d is { Wrecked: true }, Burns = d is { Burns: true }, At = car.Position, Turn = car.Transform3D!.Rotation, Speed = car.Velocity, Throttle = car.Throttle, Steered = car.Steered, Spin = car.Spin, Health = d?.Now ?? 100f, Bits = d?.Bits ?? 0, Dents = (int)(d?.Dents ?? 0f) };
        }
        s.Events.Clear(); s.Events.AddRange(s_Events); PartyLink.Tell(s.Write()); if (p.Clothes?.Now is { } wears && PartyState.Write(wears) is var line && line != s_Clothes) PartyLink.Clothes(s_Clothes = line);
    }
}
