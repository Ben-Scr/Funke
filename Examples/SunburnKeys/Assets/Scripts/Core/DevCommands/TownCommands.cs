using System.Globalization;
using Funke;

/// <summary>Commands for money, shops, rooms and saved games. For tests and debug builds only.</summary>
public static class TownCommands
{
    [DevCommand("cash")] public static void Cash(string amount) => Wallet.Current?.Set(int.Parse(amount, CultureInfo.InvariantCulture));
    /// <summary>Presses E: takes what is offered here.</summary>
    [DevCommand("use")] public static void Use() { if (Player.Current?.Spot is { } s) s.Use(); else Log.Info("[Test] nothing to use here"); }
    [DevCommand("title")] public static void Title() => Screens.Current?.ShowTitle();
    [DevCommand("map")] public static void Map(string taxi) => Screens.Current?.ShowMap(taxi == "1");
    [DevCommand("phone")] public static void Phone(string on) => Screens.Current?.ShowPhone(on == "1");
    [DevCommand("options")] public static void Options() => Screens.Current?.ShowOptions();
    [DevCommand("close")] public static void Close() => Screens.Current?.Close();
    [DevCommand("mark")] public static void Mark(string place) { if (TownLoader.Current?.Town?.Landmarks.Find(l => l.Name.StartsWith(place.Replace('_', ' '))) is { } l) Waypoint.Set(new Vector3(l.X, 0f, l.Z)); }
    [DevCommand("save")] public static void Save() => SaveGame.Current?.Save(Homes.At(Player.Current?.Position ?? Vector3.Zero, 30f));
    [DevCommand("load")] public static void Load() => Log.Info($"[Test] loaded {SaveGame.Current?.Load()}");
    [DevCommand("service")] public static void Service() => Log.Info($"[Test] car service: {CarService.Bring()}");
    [DevCommand("ride")] public static void Ride(string x, string z) => Rest.Current?.Ride(new Vector3(float.Parse(x, CultureInfo.InvariantCulture), 0f, float.Parse(z, CultureInfo.InvariantCulture)));
    [DevCommand("town.tell")] public static void Tell()
    {
        if (Player.Current is not { } p) return; int people = 0, cars = 0; foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c.Body != null) people++; foreach (TownCar c in Traffic.Current?.Cars ?? new()) if (c.Shown) cars++;
        Log.Info($"[Test] cash {Wallet.Current?.Cash} health {p.Health?.Now:0} vest {p.Health?.Vest:0} weapons {p.Arms?.All.Count} homes {string.Join(",", Homes.Own)} room {Room.Current?.Entity.Name} spot '{p.Spot?.Label}' people {people} cars {cars} parked {ParkedCars.Current?.Shown}/{ParkedCars.Current?.Made} at {p.Position.X:0} {p.Position.Y:0.0} {p.Position.Z:0} last {p.Last?.Position.X:0} {p.Last?.Position.Z:0} way {Waypoint.Way.Count}");
    }
}
