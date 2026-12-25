using System.Globalization;
using Funke;

/// <summary>Tests: stands beside a car of the town and takes it.</summary>
public static class StealCommands
{
    /// <summary>Puts the player at the door of the nearest car that is driven (1) or parked by the traffic (0).</summary>
    [DevCommand("steal.at")] public static void At(string driven)
    {
        if (Player.Current is not { Person: { } w } p || Traffic.Current is not { } t) return;
        TownCar? best = null; foreach (TownCar c in t.Cars) if (c.Shown && c.State == (driven == "1" ? CarState.Driving : CarState.Parked) && (best == null || CarEyes.Flat(c.Position, p.Position) < CarEyes.Flat(best.Position, p.Position))) best = c;
        if (best == null) { Log.Info("[Test] no such car near"); return; }
        best.Pause = driven == "1" ? 3f : 0f; Vector3 door = best.Body.Door(-1); w.Place(new Vector3(door.X, 0.05f, door.Z), best.Body.Forward); p.View?.Follow(w.Entity, 2.6f, 0.9f, true); Log.Info($"[Test] beside {best.Id} {best.Lane.Row.Name}, doors {PlayerEntry.Of(best.Body)}");
    }
    /// <summary>Plays the welcome again, or skips a line (next).</summary>
    [DevCommand("talk")] public static void Talk(string what) { if (Talks.Current is not { } t) return; if (what == "next") t.Skip(); else if (t.Entity.GetComponent<FirstSteps>() is { } f && (what == "theft" ? f.Theft : f.Welcome) is { } talk) t.Play(talk); }
    [DevCommand("talk.tell")] public static void TalkTell() => Log.Info($"[Test] talk {Talks.Current?.Now?.Id} line {Talks.Current?.Index} {Talks.Current?.Line?.Wait} letters {Talks.Current?.Letters} folded {Talks.Current?.Folded} goal {Talks.Current?.Goal}");
    /// <summary>Lets the nearest cars stop for a while.</summary>
    [DevCommand("steal.halt")] public static void Halt(string seconds) { if (Traffic.Current is { } t && Player.Current is { } p) foreach (TownCar c in t.Cars) if (c.Shown && CarEyes.Flat(c.Position, p.Position) < 60f) c.Pause = float.Parse(seconds, CultureInfo.InvariantCulture); }
    /// <summary>Puts the player's car on the lane of the nearest car that drives on a narrow road (block, 1), on the highway (block, 0) or on any road (ram): so many metres ahead of it, standing.</summary>
    [DevCommand("block")] public static void Block(string metres, string narrow) => Before(metres, 0f, narrow == "1");
    /// <summary>The same, behind it and with this speed.</summary>
    [DevCommand("ram")] public static void Ram(string metres, string speed) => Before("-" + metres, float.Parse(speed, CultureInfo.InvariantCulture), false);
    private static void Before(string metres, float speed, bool narrow)
    {
        if (Player.Current is not { Car: { } car } p || Traffic.Current is not { } town) return;
        float m = float.Parse(metres, CultureInfo.InvariantCulture); TownCar? best = null;
        foreach (TownCar c in town.Cars) if (c.Shown && c.State == CarState.Driving && c.Speed > 3f && c.Lane.Kind == LaneKind.Road && c.S + m > 4f && c.S + m < c.Lane.Length - 12f && (!narrow || c.Lane.Against != null) && (speed > 0f || narrow || c.Lane.Left != null || c.Lane.Right != null) && (best == null || CarEyes.Flat(c.Position, car.Position) < CarEyes.Flat(best.Position, car.Position))) best = c;
        if (best == null) { Log.Info("[Test] no such car near"); return; }
        Vector3 at = best.Lane.Point(best.S + m), f = best.Lane.Direction(best.S + m); car.Place(at + new Vector3(0f, 0.05f, 0f), System.MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg, speed); p.View?.Follow(car.Entity, 3.8f, 1.6f, true); Watched = best;
        Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] {m} m from {best.Id} on {best.Lane.Row.Name}"));
    }
    private static TownCar? Watched;
    /// <summary>Puts the player's car in front of the nearest person who walks, so many metres away, coming at them with this speed.</summary>
    [DevCommand("aim")] public static void Aim(string metres, string speed)
    {
        if (Player.Current is not { Car: { } car } p || TownPeople.Current is not { } town) return;
        Citizen? best = null; foreach (Citizen c in town.All) if (c.Body != null && c.Doing == Doing.Walk && c.Body.Speed > 0.5f && (best == null || CarEyes.Flat(c.Position, car.Position) < CarEyes.Flat(best.Position, car.Position))) best = c;
        if (best == null) return;
        Vector3 f = best.Facing * -1f, at = best.Position - f * float.Parse(metres, CultureInfo.InvariantCulture); car.Place(at, System.MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg, float.Parse(speed, CultureInfo.InvariantCulture)); p.View?.Follow(car.Entity, 3.8f, 1.6f, true); Log.Info($"[Test] at somebody with nerve {best.Nerve:0.00}");
    }
    [DevCommand("watched")] public static void Tell2() { if (Watched is { } c && Player.Current is { } p) Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] {c.Id} {c.State} aboard {c.Aboard} on {c.Lane.Row.Name} v {c.Speed:0.0} {c.Why} stood {c.Stood:0.0} dodge {c.Dodge:0.0} rush {c.Rush:0.0} pause {c.Pause:0.0}, {CarEyes.Flat(c.Position, p.Position):0} m from the player, driver {c.Driver?.Doing}")); }
    /// <summary>Sets off the alarm of the nearest parked car.</summary>
    [DevCommand("alarm")] public static void Ring() { if (Player.Current?.Near is { } car) car.Entity.GetComponent<CarDoors>()?.Ring(2f); }
    [DevCommand("steal")] public static void Steal() { if (Player.Current is { Near: { } car } p) p.Entry?.Begin(car); else Log.Info("[Test] no door in reach"); }
    [DevCommand("steal.tell")] public static void Tell()
    {
        if (Player.Current is not { } p) return;
        TownCar? own = p.Car != null ? Traffic.Current?.Of(p.Car) : null; Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] player in {p.Car?.Entity.Name ?? "nothing"} of {own?.Id} {own?.State}, into {p.Entry?.Into?.Entity.Name} {p.Entry?.How} {p.Entry?.Share:0.00}, alarm {p.Car?.Entity.GetComponent<CarDoors>()?.Alarmed}, down {p.Fall?.IsDown}"));
    }
}
