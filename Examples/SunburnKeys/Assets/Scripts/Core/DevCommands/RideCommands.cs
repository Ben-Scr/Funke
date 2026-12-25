using System;
using System.Globalization;
using Funke;

/// <summary>Test commands for the water and the air.</summary>
public static class RideCommands
{
    private static float F(string s) => float.Parse(s, CultureInfo.InvariantCulture);
    /// <summary>1 climbs, -1 sinks. Works together with drive.</summary>
    [DevCommand("lift")] public static void Lift(string up) { if (Player.Current?.Entity.GetComponent<PlayerDriver>() is { } d) d.ScriptLift = F(up); }
    /// <summary>What the player sits in is put somewhere, also into the air, with a speed.</summary>
    [DevCommand("ride.at")] public static void At(string x, string y, string z, string yaw, string speed) { if (Player.Current is { Car: { } c } p) { c.Place(new Vector3(F(x), F(y), F(z)), F(yaw), F(speed)); p.View?.Follow(c.Entity, 3.8f, 1.6f, true); } }
    [DevCommand("ride.tell")] public static void Tell()
    {
        if (Player.Current is not { } p) return; Vector3 at = p.Position; string who = p.Person?.Entity.GetComponent<Swimmer>() is { Swims: true } ? "swims" : p.Fall is { IsDown: true } ? "lies" : "stands";
        Log.Info(p.Car is { } c ? $"[Tell] {c.Data?.Title}: at {at.X:0.0} {at.Y:0.00} {at.Z:0.0}, height {c.Height:0.0}, speed {c.ForwardSpeed:0.0}, health {c.Damage?.Now:0}, wrecked {c.Damage?.Wrecked}, rests {c.Ride?.Rests}, takes {c.Ride?.Takes}, sea {Sea.At(at)}, texel {PixelCamera.Current?.Texel:0.0000}" : $"[Tell] on foot, {who}: at {at.X:0.0} {at.Y:0.00} {at.Z:0.0}, health {p.Health?.Now:0}, sea {Sea.At(at)}, near {p.Near?.Data?.Title ?? "nothing"}, spot {p.Spot?.Label ?? "none"}");
    }
    /// <summary>What was made last or left last, although nobody sits in it.</summary>
    [DevCommand("ride.last")] public static void LastOne() { if (Player.Current?.Last is { } c) Log.Info($"[Tell] left {c.Data?.Title}: at {c.Position.X:0.0} {c.Position.Y:0.00} {c.Position.Z:0.0}, wrecked {c.Damage?.Wrecked}, driven {c.Driven}, enabled {c.Entity.IsEnabled}"); }
    [DevCommand("ride.hurt")] public static void Hurt(string much) { if (Player.Current?.Car is { } c) c.Damage?.Take(new Hurt(F(much), Blow.Bullet, c.Position, Vector3.Up)); }
    [DevCommand("sky.hit")] public static void Sky(string much) { if (PoliceHelicopter.Current is { } h) h.Take(new Hurt(F(much), Blow.Bullet, h.Middle, Vector3.Up, Player.Current?.Health)); }
    [DevCommand("sky.tell")] public static void SkyTell() { if (PoliceHelicopter.Current is { } h) Log.Info($"[Tell] police helicopter: here {h.Here}, health {h.Now:0}, falls {h.Falls}, at {h.Middle.X:0} {h.Middle.Y:0.0} {h.Middle.Z:0}"); }
    [DevCommand("boats.tell")] public static void Boats()
    {
        if (PoliceBoats.Current is not { } b) return; Vector3 me = Player.Current?.Position ?? default; Log.Info($"[Tell] police boats: {b.Out} out of {b.Units.Count}");
        foreach (PoliceBoats.Unit u in b.Units) if (u.Here) Log.Info($"[Tell]   {CarEyes.Flat(u.Body.Position, me):0} m away, speed {u.Body.ForwardSpeed:0.0}, sees {u.Eyes.Views}, health {u.Body.Damage?.Now:0}");
    }
}
