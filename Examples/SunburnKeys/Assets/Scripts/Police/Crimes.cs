using System;
using System.Collections.Generic;
using Funke;

/// <summary>Everything the player does wrong goes through here. It only counts when police see it or when somebody who saw it finishes their call.</summary>
public static class Crimes
{
    public sealed class Deed
    {
        public Crime Kind; public string Name = ""; public Vector3 At; public float Points, When;
        /// <summary>The police know it.</summary>
        public bool Known;
        public readonly Description Looks = new();
    }
    private static readonly Dictionary<(Crime, object?), float> s_Again = new();
    private static readonly List<(Deed What, TownCar Who, float Left)> s_InCars = new();
    private static Deed? s_Latest;
    /// <summary>What has just happened, for somebody who comes out of a car only now.</summary>
    public static Deed? Latest => s_Latest is { Known: false } d && Time.ElapsedTime - d.When < 1f ? d : null;
    /// <summary>The last things that happened, for tests: what, who saw it.</summary>
    public static readonly List<string> Diary = new();
    [ResetOnPlay] private static void Forget() { s_Again.Clear(); s_InCars.Clear(); s_Latest = null; Diary.Clear(); }
    private static void Note(string line) { Diary.Add(line); if (Diary.Count > 12) Diary.RemoveAt(0); }

    /// <summary>victim: the same crime on the same one does not count twice in a row.</summary>
    public static void Happen(Crime kind, Vector3 at, object? victim = null)
    {
        if (Wanted.Current is not { Rules: { } rules } wanted || Mods.NoPolice || Player.Current is not { Health.Dead: false } p || rules.Of(kind) is not { } row) return;
        float now = Time.ElapsedTime; if (s_Again.TryGetValue((kind, victim), out float until) && now < until) return; s_Again[(kind, victim)] = now + row.Again;
        Deed d = Made(kind, p); s_Latest = d; bool loud = kind is Crime.Gunfire or Crime.Shooting or Crime.ShootPolice or Crime.Killing;
        if (kind is Crime.Trespass or Crime.ShootPolice or Crime.KillPolice || Dispatch.Current?.Sees(at) == true || Dispatch.Current?.Sees(p.Position) == true) { d.Known = true; Note($"{kind} seen by police"); wanted.Add(d, true); return; }
        // Shots are heard around the corner. They come to look, but nobody can say who it was.
        if (loud && Dispatch.Current?.Near(at, 48f) == true) { d.Known = true; d.Looks.Forget(); Note($"{kind} heard by police"); wanted.Add(d, false); return; }
        int saw = 0; foreach (Citizen c in TownPeople.Current?.All ?? new())
        {
            if (c.Body == null || c.Officer != null || c.Doing is Doing.Dead or Doing.Inside || CarEyes.Flat(c.Position, at) > rules.WitnessSees || Steer.Blocked(c.Position, at)) continue;
            saw++; if (!Dice.Chance(rules.CallShare) && c.Health != victim) continue; c.Saw = d;
            if (c.Doing is Doing.Walk or Doing.Stay && Counter.Of(c) == null && MayCall(d)) CitizenFear.Call(c);
        }
        if (victim is TownCar { Aboard: true } driver && Dice.Chance(0.4f)) { saw++; s_InCars.Add((d, driver, 5f)); Speech.Say(driver.Body.Entity, "I'M CALLING THE COPS!", 2.4f); }
        Note(saw == 0 ? $"{kind} seen by nobody" : $"{kind} seen by {saw}");
    }
    /// <summary>What it is, and how the player looks right now.</summary>
    public static Deed Made(Crime kind, Player p) { CrimeRow? row = Wanted.Current?.Rules?.Of(kind); Deed d = new() { Kind = kind, Name = row?.Name ?? kind.ToString(), At = p.Position, Points = row?.Points ?? 10f, When = Time.ElapsedTime }; d.Looks.Look(p); return d; }
    /// <summary>A few calls about the same thing are enough.</summary>
    public static bool MayCall(Deed d) { if (d.Known || Wanted.Current is not { Rules: { } rules }) return false; int n = 0; foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c.Doing == Doing.Call && c.Saw == d) n++; return n < rules.Callers; }
    /// <summary>A call went through to the end.</summary>
    public static void Called(Deed d) { if (d.Known || Mods.NoPolice) return; d.Known = true; Note($"{d.Kind} called in"); Wanted.Current?.Add(d, false); }

    public static void Step(float dt)
    {
        for (int i = s_InCars.Count - 1; i >= 0; i--)
        {
            (Deed what, TownCar who, float left) = s_InCars[i]; if (what.Known || who.State is CarState.Lost or CarState.Parked || !who.Shown || who.Body.Damage is { Wrecked: true }) { s_InCars.RemoveAt(i); continue; }
            if ((left -= dt) <= 0f) { s_InCars.RemoveAt(i); Called(what); } else s_InCars[i] = (what, who, left);
        }
    }

    // ---- what counts as what
    /// <summary>The player hurt somebody.</summary>
    public static void Hurt(PersonHealth who, Hurt h)
    {
        if (!h.ByPlayer || who == Player.Current?.Health || TownPeople.Current?.Of(who) is not { } c) return; bool police = c.Officer != null, gun = h.How is Blow.Bullet or Blow.Blade or Blow.Blast;
        if (who.Dead) Happen(police ? Crime.KillPolice : Crime.Killing, who.Position, who); else if (police) Happen(gun ? Crime.ShootPolice : Crime.Assault, who.Position, who); else Happen(gun ? Crime.Shooting : Crime.Assault, who.Position, who);
    }
    /// <summary>The player sits down in a car. Nobody wonders about an open one, unless it belongs to the police or the army.</summary>
    public static void Enter(CarBody car) { if (car.Data is { Official: true } && Player.Current?.Last != car) Happen(Crime.Theft, car.Position, car); }
}
