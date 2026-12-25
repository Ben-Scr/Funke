using System;
using System.Linq;
using Funke;

/// <summary>Writes the game to a file and puts everything back. One game at a time.</summary>
public class SaveGame : EntityScript
{
    public Player? Player;
    public string Slot = "keys";
    [ToolTip("Metres from the door of a safe house in which a car is kept.")] public float Garage = 20f;
    public const int Version = 1;
    public static SaveGame? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    /// <summary>Seconds of this game, all sittings together.</summary>
    public float Played { get; private set; }
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnUpdate() { if (Player is { HasControl: true }) Played += Time.DeltaTime; }

    public SaveFile? Read() { if (!SaveData.Exists(Slot)) return null; if (SaveData.TryLoadVersioned(Slot, Version, out SaveFile? f, out string? error)) return f; Log.Warn($"The saved game cannot be read: {error}"); return null; }

    /// <summary>home: where the player wakes up in it. Without one, the last safe house stays.</summary>
    public void Save(HomeRow? home = null)
    {
        if (Player is not { Person: { } person, Health: { } health, Arms: { } arms } || Wallet.Current is not { } wallet) return;
        SaveFile? before = Read(); HomeRow? at = home ?? Homes.All.Find(h => h.Id == before?.Home) ?? Homes.All.Find(h => h.Price <= 0); if (at == null) return;
        SaveFile f = new() { Home = at.Id, Place = at.Name, Played = Played, Cash = wallet.Cash, Health = health.Now, Vest = health.Vest, Homes = Homes.Own.ToList(), Car = home == null ? before?.Car : Ride(at) };
        foreach (Arms.Owned o in arms.All) f.Guns.Add(new SaveFile.Gun { Id = o.Data.Title, Loaded = o.Loaded, Spare = o.Spare });
        foreach (Arms.Owned o in Evidence.Kept) f.Evidence.Add(new SaveFile.Gun { Id = o.Data.Title, Loaded = o.Loaded, Spare = o.Spare });
        if (person.Entity.GetComponent<Outfit>() is { } outfit)
        {
            Clothes c = outfit.Now; f.Skin = Hex(c.Skin); f.Second = Hex(c.Second); f.TopSecond = Hex(c.TopSecond);
            foreach ((Mesh? m, Color k) in new[] { (c.Head, c.HeadColor), (c.Top, c.TopColor), (c.Legs, c.LegsColor), (c.Feet, c.FeetColor) }) f.Clothes.Add(new SaveFile.Part { Mesh = (m?.UUID ?? 0).ToString(), Color = Hex(k) });
        }
        SaveData.SaveVersioned(Slot, f, Version); Log.Info($"[Save] {f.Place}, ${f.Cash}, {f.Guns.Count} weapons, {f.Homes.Count} homes, car {f.Car?.Kind}");
    }
    /// <summary>What stands in front of the door: cars and bikes only.</summary>
    private SaveFile.Ride? Ride(HomeRow at)
    {
        CarBody? car = Player!.Car ?? Player.Last; if (car == null || !car.Entity.IsEnabled || car.Damage is { Wrecked: true } || car.Kind is not (VehicleKind.Car or VehicleKind.Bike) || CarEyes.Flat(car.Position, new Vector3(at.X, 0f, at.Z)) > Garage) return null;
        return new SaveFile.Ride { Kind = car.Entity.Name, X = car.Position.X, Z = car.Position.Z, Yaw = MathF.Atan2(-car.Forward.X, -car.Forward.Z) * Mathf.Rad2Deg, Paint = Hex(car.Entity.GetComponent<CarLook>()?.Body?.Color ?? Color.White) };
    }

    /// <summary>Puts the player back to where the file ends.</summary>
    public bool Load()
    {
        if (Read() is not { } f || Player is not { Person: { } person, Health: { } health, Arms: { } arms }) return false;
        Played = f.Played; Wallet.Current?.Set(f.Cash); health.Set(f.Health); health.Vest = f.Vest; foreach (string h in f.Homes) Homes.Take(h);
        Wanted.Current?.Clear(); Evidence.Forget(); foreach (SaveFile.Gun g in f.Evidence) if (Armoury.Current?.Weapons.Find(w => w.Title == g.Id) is { } w) Evidence.Kept.Add(new Arms.Owned { Data = w, Loaded = g.Loaded, Spare = g.Spare });
        arms.Empty(); foreach (SaveFile.Gun g in f.Guns) if (Armoury.Current?.Weapons.Find(w => w.Title == g.Id) is { } w) { arms.Give(w, w.Magazine); Arms.Owned o = arms.All.Find(x => x.Data == w)!; o.Loaded = g.Loaded; o.Spare = g.Spare; }
        if (f.Clothes.Count == 4 && person.Entity.GetComponent<Outfit>() is { } outfit)
        {
            Clothes c = outfit.Now; Mesh? M(int i, Mesh? else_) => ulong.TryParse(f.Clothes[i].Mesh, out ulong id) && id != 0 ? Mesh.FromAssetUUID(id) ?? else_ : else_; Color K(int i) => Colour(f.Clothes[i].Color);
            outfit.Wear(new Clothes { Head = M(0, c.Head), Top = M(1, c.Top), Legs = M(2, c.Legs), Feet = M(3, c.Feet), HeadColor = K(0), TopColor = K(1), LegsColor = K(2), FeetColor = K(3), Skin = Colour(f.Skin), Second = Colour(f.Second), TopSecond = Colour(f.TopSecond) });
        }
        if (Homes.All.Find(h => h.Id == f.Home) is { } home) Player.Travel(new Vector3(home.X, 0.05f, home.Z));
        if (f.Car is { } ride) { if (ParkedCars.Current?.Bring(ride.Kind, new Vector3(ride.X, 0.1f, ride.Z), ride.Yaw, Colour(ride.Paint)) is { } car) Player.Owns(car); else Log.Warn($"The saved car is missing: {ride.Kind}"); }
        return true;
    }
    public void Delete() { if (SaveData.Exists(Slot)) SaveData.Delete(Slot); }
    public static int Hex(Color c) => (int)Tint.Pack(c);
    public static Color Colour(int hex) => new((hex >> 16 & 255) / 255f, (hex >> 8 & 255) / 255f, (hex & 255) / 255f);
}
