using System;
using System.Collections.Generic;
using Funke;
using Random = Funke.Random;

/// <summary>What people do when something happens: run, call somebody, shout, or jump out of the way.</summary>
public static class CitizenFear
{
    private static readonly Random s_Random = new(99u);
    private static readonly string[] s_Help = { "HELP!", "RUN!", "AAAH!", "OH NO!" }, s_Rude = { "HEY!", "ARE YOU CRAZY?", "I SAW THAT!", "STOP THAT!" }, s_Close = { "WATCH IT!", "WHOA!", "HEY!" }, s_Call = { "HELLO? POLICE?", "POLICE? COME QUICK!", "I WANT TO REPORT A CRIME!" }, s_Film = { "YOU WON'T BELIEVE THIS", "I'M FILMING THIS!" };
    /// <summary>One of these, but not what somebody else is just saying.</summary>
    /// <summary>What somebody angry says. Lines about a car are only for people who were driving one.</summary>
    public static string Angry(TemperData t, bool drives) => One(drives ? t.Angry : t.Angry.FindAll(l => !l.Contains("CAR")));
    public static string One(IReadOnlyList<string> of) { if (of.Count == 0) return "HEY!"; int i = s_Random.NextInt(0, of.Count); for (int k = 0; k < of.Count && Speech.All.Exists(l => l.Text == of[i]); k++) i = (i + 1) % of.Count; return of[i]; }

    public static void Hear(Citizen c, Fright what, Vector3 at)
    {
        if (c.Body == null || c.Officer != null || c.Doing is Doing.Down or Doing.Run or Doing.Inside or Doing.Fight or Doing.Dead or Doing.Cower) return;
        if (what == Fright.Shot && c.Nerve < 0.3f && Dice.Chance(0.45f)) { c.Free(); c.Danger = at; c.Doing = Doing.Cower; c.Left = 4f + 4f * Dice.Roll(); c.Picture?.Act("Cower"); if (Dice.Chance(0.4f)) Sfx.Play("Scream", 0.45f, c.Position); return; }
        float brave = c.Nerve + (what is Fright.Hurt or Fright.Shot ? 0f : what == Fright.Theft ? 0.2f : 0.5f), far = CarEyes.Flat(at, c.Position);
        if (what == Fright.Noise && far > 9f || c.Doing == Doing.Call && c.Nerve > 0.3f && far > 6f) return;
        if (brave < 0.62f || far < 3f && brave < 0.9f) Run(c, at, 5f + c.Nerve * 5f);
        else if (c.Saw is { } deed && far > 4f && Crimes.MayCall(deed)) Call(c);
        else { bool films = brave < 0.95f && far > 5f && what != Fright.Noise; c.Free(); c.Danger = at; c.Doing = Doing.Shout; c.Left = films ? 5f : 2.4f; c.Picture?.Act(films ? "Phone" : "Shout"); Speech.Say(c.Body?.Entity, One(films ? s_Film : s_Rude)); if (!films) Sfx.Play("Shout", 0.5f, c.Position); }
    }
    /// <summary>Tells the police what they saw. It counts when the call is over; until then it can be stopped.</summary>
    public static void Call(Citizen c)
    {
        if (c.Saw is not { } deed || c.Body == null) return; c.Free(); c.Danger = deed.At; c.Doing = Doing.Call; c.Left = Wanted.Current?.Rules?.CallSeconds ?? 4f; c.Picture?.Done(); c.Picture?.Act("Phone"); if (c.Picture != null) c.Picture.Panics = false; Speech.Say(c.Body.Entity, One(s_Call)); Sfx.Play("Dial", 0.45f, c.Position);
    }
    public static void Run(Citizen c, Vector3 from, float seconds, bool quiet = false)
    {
        c.Free(); c.Danger = from; c.Doing = Doing.Run; c.Left = seconds; c.Picture?.Done(); if (c.Body == null) return;
        if (!quiet && s_Random.NextFloat() < 0.55f) { Sfx.Play("Scream", 0.55f, c.Position); Speech.Say(c.Body?.Entity, One(s_Help)); }
        c.Facing = Away(c, from);
    }
    /// <summary>A driver honks at whoever stands in the way: they go on, and those who still stand there after a while jump.</summary>
    public static void MakeRoom(TownCar car, bool hard)
    {
        Vector3 way = car.Body.Forward;
        foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c.Body != null && c.Doing != Doing.Down && c.Position - car.Position is var to && Vector3.Dot(to, way) is > 0f and < 10f && MathF.Abs(Vector3.Dot(to, TownCar.Right(way))) < 2.2f) { if (hard) Leap(c, car.Position, way); else if (c.Doing == Doing.Stay) { TownPeople.Current!.Errand(c); return; } }
    }
    /// <summary>A car comes right at them: one leap to the side.</summary>
    public static void Leap(Citizen c, Vector3 car, Vector3 way)
    {
        Vector3 side = TownCar.Right(way.Normalized()); if (Vector3.Dot(c.Position - car, side) < 0f) side = -side;
        c.Free(); c.Doing = Doing.Run; c.Left = 1.1f; c.Danger = c.Position - side * 5f; c.Facing = side; c.Picture?.Done(); Speech.Say(c.Body?.Entity, One(s_Close)); Sfx.Play(s_Random.NextFloat() < 0.5f ? "Scream" : "Shout", 0.45f, c.Position);
    }

    public static void Step(Citizen c, float dt)
    {
        c.Left -= dt;
        if (c.Doing == Doing.Down) { Reply r = c.Grudge ?? Reply.Flee; c.Grudge = null; c.Doing = Doing.Stay; CitizenMood.Answer(c, r, c.Danger); return; }
        if (c.Body == null) c.Left = 0f;
        if (c.Left <= 0f && c.Saw is { } saw)
        {
            if (c.Doing == Doing.Call) { if (c.Body != null) Crimes.Called(saw); c.Saw = null; }
            else if (c.Body != null && Crimes.MayCall(saw)) { Call(c); return; }
            else if (saw.Known) c.Saw = null;
        }
        if (c.Left <= 0f) { c.Picture?.Done(); if (c.Picture != null) c.Picture.Panics = false; c.Next = null; c.Doing = Doing.Stay; c.Left = 0.6f; c.Next = TownPeople.Current!.Continue; return; }
        if (c.Body is not { } body) return;
        if (c.Doing != Doing.Run) { body.Wish = Vector3.Zero; body.Facing = (new Vector3(c.Danger.X, 0f, c.Danger.Z) - new Vector3(c.Position.X, 0f, c.Position.Z)).Normalized(); return; }
        if (c.Left % 0.7f < dt || body.Speed < 0.6f && c.Left % 0.2f < dt) c.Facing = Away(c, c.Danger);
        body.Running = true; if (c.Picture != null) c.Picture.Panics = c.Nerve < 0.4f; body.Wish = c.Facing * (0.78f + 0.2f * c.Nerve); body.Facing = c.Facing;
    }
    /// <summary>The way that leads furthest from the danger without running into a wall.</summary>
    private static Vector3 Away(Citizen c, Vector3 from) { Vector3 off = c.Position - from; off.Y = 0f; return Steer.Way(c.Position, off.Length() < 0.1f ? c.Facing : off, c.Body!.Entity, 7f, 1f); }
}
