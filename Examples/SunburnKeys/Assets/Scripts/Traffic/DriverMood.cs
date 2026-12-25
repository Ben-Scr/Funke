using System;
using Funke;
using Funke.Physics;
using Random = Funke.Random;

/// <summary>Tempers behind the wheel: honking at what stands in the way, driving around it, and what a driver does when the player crashes into them.</summary>
public static class DriverMood
{
    private static readonly Random s_Random = new(7u);
    private static readonly string[] s_Rant = { "LEARN TO DRIVE!", "ARE YOU BLIND?", "LOOK AT MY CAR!", "YOU'LL PAY FOR THAT!" }, s_Honk = { "HEY!", "MOVE IT!", "COME ON!" }, s_Flee = { "THIS ONE IS CRAZY!", "GET AWAY!", "HELP!" };
    public static void Rant(Citizen c) { Speech.Say(c.Body?.Entity, CitizenFear.One(s_Rant), 3f); Sfx.Play("Shout", 0.55f, c.Position); }
    public static void Honk(TownCar c, bool angry = false) => Sfx.Play(angry ? "HornLong" : "Horn", 0.5f, c.Body.Position);

    public static void Crash(TownCar c, Collision3D hit, float power)
    {
        bool player = Player.Current?.Car is { } car && hit.Other.GetComponent<CarBody>() == car; if (c.Police) { if (player && c.State != CarState.Lost) Dispatch.Current?.Of(c.Body)?.Crash(power); return; } if (player && power > 3f && c.State == CarState.Driving) Crimes.Happen(Crime.Crash, c.Body.Position, c); if (c.State == CarState.Chase) { CarChase.Hit(c, player, power); return; }
        if (c.State != CarState.Driving || !player) return;
        TemperData t = Drivers.Of(c).Temper; c.Anger += power; Honk(c, power > 4f);
        if (c.Anger < t.Fuse) { c.Pause = 1.4f; Speech.Say(c.Body.Entity, CitizenFear.One(s_Honk)); return; }
        Answer(c, t.Crashed);
    }
    public static void Answer(TownCar c, CrashReply r)
    {
        switch (r)
        {
            case CrashReply.Honk: c.Pause = 1.4f; Speech.Say(c.Body.Entity, CitizenFear.One(s_Honk)); break;
            case CrashReply.Flee: c.Rush = 10f; Speech.Say(c.Body.Entity, CitizenFear.One(s_Flee)); break;
            case CrashReply.Chase: CarChase.Begin(c); break;
            default: c.State = CarState.Upset; c.Pause = 1.1f; break;
        }
    }
    /// <summary>A bullet hit the car. Some go through the windows.</summary>
    public static void Shot(TownCar c, Hurt h)
    {
        if (c.Police) { if (c.State != CarState.Lost) Dispatch.Current?.Of(c.Body)?.Shot(h); return; }
        if (c.State is not (CarState.Driving or CarState.Chase) || h.How != Blow.Bullet) return; if (h.ByPlayer) Crimes.Happen(Crime.Shooting, c.Body.Position, c);
        if (Dice.Chance(0.4f) && (c.DriverHealth -= h.Amount * 1.6f) <= 0f) { if (h.ByPlayer) Crimes.Happen(Crime.Killing, c.Body.Position, c.Body); Citizen d = Drivers.Of(c); d.Vanish(); Effects.Wound(h.At, h.Way); Honk(c, true); Traffic.Current!.Leave(c); CarHands.Hold(c.Body); c.Body.Driven = false; return; }
        if (c.State == CarState.Chase || !h.ByPlayer) return;
        if (Drivers.Of(c).Temper.Crashed == CrashReply.Chase) CarChase.Begin(c); else c.Rush = 12f;
    }
    /// <summary>A driver who stopped to argue.</summary>
    public static void Upset(TownCar c, float dt)
    {
        CarHands.Hold(c.Body); c.Rest();
        if (c.Pause > 0f) { if ((c.Pause -= dt) <= 0f) { if (Drivers.Of(c).Temper.Crashed == CrashReply.Fight) Drivers.Confront(c); else Drivers.GetOut(c, Player.Current?.Position ?? c.Body.Position); } return; }
        if (!c.Aboard) { if (c.Driver is not { Extra: false } || c.Driver.Doing is Doing.Run or Doing.Dead or Doing.Cower) { Traffic.Current!.Leave(c); } return; }
        c.State = CarState.Driving; c.Body.Driven = true; c.Body.Blink = 0;
    }

    /// <summary>Waiting for something that is not a car of the town: honk, then look for a way around.</summary>
    public static void Wait(TownCar c, float dt)
    {
        if (c.Dodge != 0f) { if (CarEyes.Look(c, 11f, -c.DodgeNow, out _, out _, -4.4f) == "") c.Dodge = 0f; }
        if (c.Backing > 0f) { if ((c.Backing -= dt) <= 0f || !Behind(c)) c.Backing = 0f; return; }
        if (!c.Blocked || c.Stood < 1.6f) { c.Patience = 0f; return; }
        float before = c.Patience; c.Patience += dt; if ((int)(before / 3.1f + 0.9f) != (int)(c.Patience / 3.1f + 0.9f)) { Honk(c, c.Patience > 6f); CitizenFear.MakeRoom(c, c.Patience > 6f); if (s_Random.NextFloat() < 0.4f) Speech.Say(c.Body.Entity, CitizenFear.One(s_Honk)); }
        if (c.Patience < 1.8f || c.Dodge != 0f || c.Lane.Kind == LaneKind.Park || c.Shift != 0f) return;
        if (c.Gap < 4.2f) { if (Behind(c)) c.Backing = (5.4f - c.Gap) / 1.8f; return; }
        bool roads = c.Lane.Left != null || c.Lane.Right != null || c.Lane.Against != null;
        for (int i = -1; i < 2; i += 2) if (i * (roads ? 3.9f : 2.9f) is var side && Free(c, i) && CarEyes.Look(c, 12f, side, out _, out _, 2f) == "") { c.Dodge = side; return; }
    }
    /// <summary>Is there room to back up?</summary>
    private static bool Behind(TownCar c)
    {
        Vector3 at = c.Body.Position - c.Body.Forward * (c.Half + 1.6f); foreach (CarBody b in CarBody.All) if (b != c.Body && b.Entity.IsEnabled && b.Level(at) && b.Distance(at) < 1.3f) return false;
        foreach (Walker w in Walker.All) if (w.Entity.IsEnabled && w.Transform3D is { } t && CarEyes.Flat(t.Position, at) < 1.7f) return false;
        return true;
    }
    /// <summary>Is there a way past on this side, -1 left or 1 right? On the highway that is the next lane, elsewhere the other half of the road, where nobody may come.</summary>
    private static bool Free(TownCar c, int hand)
    {
        if (c.Lane.Left != null || c.Lane.Right != null) return (hand < 0 ? c.Lane.Left : c.Lane.Right) is { } next && CarTraffic.Beside(c, next);
        if (c.Lane.Against != null && hand > 0) return false;
        if (c.Lane.Against is not { } other) { foreach (Lane.Crossing x in c.Lane.Crossings) if (x.Other.Cars.Count + x.Other.Booked.Count > 0) return false; return true; }
        float s = other.Near(c.Position, out _); foreach (TownCar o in other.Cars) if (s - o.S is var d && d > -12f && d < 26f + o.Speed * 3f) return false;
        foreach (TownCar o in Traffic.Current!.Cars) if (o != c && o.Route.Count > 0 && (o.Route[0] == other || o.Route.Count > 1 && o.Route[1] == other) && CarEyes.Flat(o.Position, c.Position) < 45f && o.Speed > 0.5f) return false;      // about to turn into it
        return true;
    }
}
