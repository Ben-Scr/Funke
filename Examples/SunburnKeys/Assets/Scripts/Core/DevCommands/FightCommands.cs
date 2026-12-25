using System.Globalization;
using System.Linq;
using Funke;

/// <summary>Tests: weapons, tempers, angry drivers and burning cars.</summary>
public static class FightCommands
{
    private static float F(string s) => float.Parse(s, CultureInfo.InvariantCulture);
    /// <summary>A weapon by its number, 0 are the fists.</summary>
    [DevCommand("arm")] public static void Arm(string index) => ModEvents.Arm((int)F(index));
    /// <summary>Aims at the nearest person (person), car (car), the police helicopter (sky) or a point of the ground beside the player (6,-3), and holds the trigger: 1 or 0.</summary>
    [DevCommand("aim.at")] public static void At(string what, string fire)
    {
        if (PlayerArms.Current is not { } arms || Player.Current is not { } p) return;
        Vector3 at = p.Position + new Vector3(0f, 1.1f, 0f);
        if (what == "person") { if (PersonHealth.All.Where(h => h != p.Health && !h.Dead && h.Entity.IsEnabled).OrderBy(h => CarEyes.Flat(h.Position, p.Position)).FirstOrDefault() is { } h) at = h.Position + new Vector3(0f, 1.1f, 0f); }
        else if (what == "car") { if (CarBody.All.Where(c => c != p.Car && c.Entity.IsEnabled).OrderBy(c => c.Distance(p.Position)).FirstOrDefault() is { } c) at = c.Position + new Vector3(0f, 0.8f, 0f); }
        else if (what == "sky") { if (PoliceHelicopter.Current is { } h) at = h.Middle; }
        else { string[] v = what.Split(','); at += new Vector3(F(v[0]), 0f, F(v[1])); }
        arms.Script = (at, fire == "1");
    }
    /// <summary>An effect beside the player: name, metres east, up and south, and how many particles.</summary>
    [DevCommand("fx")] public static void Fx(string name, string x, string y, string z, string count) => Effects.Play(name, Player.Current!.Position + new Vector3(F(x), F(y), F(z)), Vector3.Up, (int)F(count));
    [DevCommand("aim.off")] public static void Off() { if (PlayerArms.Current is { } a) a.Script = null; }
    [DevCommand("event")] public static void Event(string name) { switch (name) { case "mob": ModEvents.Mob(); break; case "armed": ModEvents.ArmedMob(); break; case "hunt": ModEvents.Hunt(); break; case "calm": ModEvents.Calm(); break; case "knockout": ModEvents.KnockOut(); break; case "shots": ModEvents.Shots(); break; case "fire": ModEvents.Nearest()?.Damage?.Ignite(); break; case "burst": ModEvents.Nearest()?.Damage?.Explode(); break; case "tyre": ModEvents.Nearest()?.Damage?.Burst(1); break; case "mytyre": Player.Current?.Car?.Damage?.Burst(1); break; } }
    [DevCommand("mood")] public static void SetMood(string m) => Mods.SetMood(m == "wild" ? TownMood.Wild : m == "timid" ? TownMood.Timid : TownMood.Mixed);
    [DevCommand("safe")] public static void Safe(string on) => Mods.SetSafe(on == "1");
    [DevCommand("blood")] public static void Blood(string on) => GameSettings.Blood = on == "1";
    [DevCommand("fight.tell")] public static void Tell()
    {
        if (Player.Current is not { } p || TownPeople.Current is not { } t) return; CarBody? near = ModEvents.Nearest();
        Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] player {p.Health?.Now:0} at {p.Position.X:0.0},{p.Position.Z:0.0} {(p.Car != null ? $"in {p.Car.Entity.Name} {p.Car.Damage?.Now:0}" : "on foot")} with {p.Arms?.Now?.Title ?? "Fists"} {p.Arms?.Held?.Loaded}/{p.Arms?.Held?.Spare}; people {string.Join(", ", t.All.Where(c => c.Body != null).GroupBy(c => c.Doing).Select(g => $"{g.Key} {g.Count()}"))}; tempers {string.Join(", ", t.All.GroupBy(c => c.Temper.Title).Select(g => $"{g.Key} {g.Count()}"))}; hunting {string.Join(" ", CarChase.Now.Select(c => $"{c.Id} at {CarEyes.Flat(c.Position, p.Position):0} m {c.Body.ForwardSpeed:0.0} m/s"))}; nearest car {near?.Entity.Name} {near?.Damage?.Now:0} burns {near?.Damage?.Burns} wreck {near?.Damage?.Wrecked}"));
    }
}
