using System;
using System.Collections.Generic;
using Funke;

/// <summary>The people who belong to the cars. They walk from the parked car to the door they came for, come back before it leaves, and get pulled out by thieves. Nobody walks while the car is out of sight.</summary>
public static class Drivers
{
    private static readonly string[] s_Robbed = { "MY CAR!", "THIEF!", "HEY! THAT'S MINE!" };
    /// <summary>Whoever drives it. They exist once somebody asks.</summary>
    public static Citizen Of(TownCar c) => c.Driver ??= TownPeople.Current!.Make(c.Id % 3);

    public static void Arrive(TownCar c)
    {
        c.Aboard = c.Called = false; if (!c.Shown || c.At is not { } spot || PathMap.Current is not { } map) { c.Driver?.Vanish(); return; }
        Citizen d = Of(c); d.Position = c.Body.Door(-1); Place goal = map.Places[spot.Row.Goal]; Sfx.Play("DoorShut", 0.4f, d.Position);
        List<Footstep> way = Steps(spot); if (goal.Row.Use == PlaceUse.Inside) way.Add(new Footstep(goal.At));
        d.Walk(way, e => { if (goal.Row.Use == PlaceUse.Inside) e.Vanish(); else { e.Facing = goal.Facing; e.Stay(float.MaxValue, "", TownPeople.Current!.Errand); } });
    }
    /// <summary>Calls the driver back. True when they sit in the car.</summary>
    public static bool Fetch(TownCar c)
    {
        if (c.Aboard) return true;
        if (!c.Shown || c.Driver is not { } d || c.At is not { } spot) { c.Driver?.Vanish(); return c.Aboard = true; }
        if (c.Called) return false;
        c.Called = true; List<Footstep> way = Steps(spot); way.Reverse(); if (d.Doing == Doing.Inside) d.Position = PathMap.Current!.Places[spot.Row.Goal].At; else way.RemoveAll(s => CarEyes.Flat(s.To, c.Body.Position) > CarEyes.Flat(d.Position, c.Body.Position));
        Board(c, d, way); return false;
    }
    private static List<Footstep> Steps(Spot s) { List<Footstep> way = new(); foreach (Vector3 p in s.Steps) way.Add(new Footstep(p)); return way; }
    private static void Board(TownCar c, Citizen d, List<Footstep> way) { way.Add(new Footstep(c.Body.Door(-1))); d.Walk(way, e => { e.Vanish(); c.Aboard = true; Sfx.Play("DoorShut", 0.4f, c.Body.Position); }); }

    /// <summary>The driver gets out to tell somebody what they think, and comes back.</summary>
    public static void GetOut(TownCar c, Vector3 at)
    {
        Citizen d = Of(c); c.Aboard = c.Called = false; c.Body.Driven = false; c.Body.Blink = 2; d.Position = c.Body.Door(-1); d.Facing = (at - d.Position).Normalized(); d.Free(); d.Danger = at; TownPeople.Current!.ShowNow(d); Sfx.Play("DoorOpen", 0.5f, d.Position);
        Vector3 to = at - d.Position; to.Y = 0f; float far = to.Length(); d.Walk(new[] { new Footstep(d.Position + to / MathF.Max(far, 0.1f) * Mathf.Clamp(far - 2.4f, 0f, 3f)) }, e => { DriverMood.Rant(e); e.Stay(3.6f, "Shout", f => Board(c, f, new List<Footstep>())); });
    }
    /// <summary>The driver gets out to fight.</summary>
    public static void Confront(TownCar c)
    {
        Citizen d = Out(c); c.State = CarState.Upset; c.Pause = 0f; c.Aboard = c.Called = false; c.Body.Driven = false; c.Body.Blink = 2; d.Owns = c; d.Danger = Player.Current?.Position ?? d.Position; Sfx.Play("DoorOpen", 0.5f, d.Position); CitizenFight.Begin(d);
    }
    private static Citizen Out(TownCar c) { Citizen d = Of(c); d.Free(); d.Position = c.Body.Door(-1); d.Facing = TownCar.Right(c.Body.Forward) * -1f; d.Doing = Doing.Stay; d.Left = 1f; TownPeople.Current!.ShowNow(d); return d; }
    /// <summary>Back to the car after a fight.</summary>
    public static void Return(TownCar c) { if (c.Driver is not { } d) return; d.Owns = null; Board(c, d, new List<Footstep>()); }
    /// <summary>The car burns: out and away.</summary>
    public static void Bail(TownCar c)
    {
        if (c.Police && c.State != CarState.Lost && Dispatch.Current?.Of(c.Body) is { } unit) { unit.Bail(); return; }
        if (c.State is CarState.Lost or CarState.Parked && !c.Aboard || TownPeople.Current == null || !c.Body.Driven) { Traffic.Current?.Leave(c); return; }
        Citizen d = Out(c); c.Body.Driven = false; d.Danger = c.Body.Position; Traffic.Current!.Leave(c); CitizenFear.Run(d, c.Body.Position, 8f);
    }
    /// <summary>Would they rather fight than let themselves be pulled out?</summary>
    public static bool Resists(TownCar c) => Of(c).Temper is { Robbed: Reply.Fight } t && Dice.Chance(t.Resists);
    /// <summary>Somebody pulls the driver out of the car.</summary>
    public static void ThrowOut(TownCar c)
    {
        if (TownPeople.Current is not { } people) return;
        Citizen d = Of(c); Vector3 side = TownCar.Right(c.Body.Forward) * -1f; d.Free(); d.Position = c.Body.Door(-1) + side * 0.5f; d.Danger = c.Body.Position; d.Doing = Doing.Down; d.Grudge = d.Temper.Robbed; d.Extra = true; people.ShowNow(d);
        d.Fall?.Push(side * 4.5f - c.Body.Forward * 1.5f, d.Temper.Robbed == Reply.Fight ? 1f : 1.7f); Speech.Say(d.Body?.Entity, CitizenFear.One(s_Robbed), 2.6f); Sfx.Play("Shout", 0.6f, d.Position); d.Saw = Crimes.Latest; Lose(c);
    }
    /// <summary>A crash throws the rider off their bike.</summary>
    public static void Throw(TownCar c, Vector3 v, float seconds, float harm)
    {
        if (TownPeople.Current is not { } people || !c.Aboard && c.State != CarState.Driving) return;
        Citizen d = Of(c); d.Free(); d.Position = c.Body.Position + v.Normalized() * 0.8f; d.Danger = c.Body.Position; d.Doing = Doing.Down; d.Grudge = d.Temper.Bumped; d.Extra = true; people.ShowNow(d);
        d.Fall?.Push(v, seconds); d.Health?.Take(new Hurt(harm, Blow.Car, d.Position + Vector3.Up, v.Normalized())); Traffic.Current?.Leave(c);
    }
    /// <summary>They have no car any more and go on as somebody on foot.</summary>
    public static void Lose(TownCar c) { if (c.Driver == null) return; c.Driver.Extra = true; if (c.Driver.Doing == Doing.Inside) c.Driver.Left = 5f; c.Driver.Next ??= TownPeople.Current!.Errand; c.Driver = null; c.Aboard = false; }
}
