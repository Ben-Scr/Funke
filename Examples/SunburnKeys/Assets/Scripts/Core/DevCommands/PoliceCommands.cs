using System;
using System.Globalization;
using System.Linq;
using Funke;

/// <summary>Tests: crimes, stars, searches and who of the police is where.</summary>
public static class PoliceCommands
{
    private static float F(string s) => float.Parse(s, CultureInfo.InvariantCulture);
    [DevCommand("stars")] public static void Stars(string n) => Wanted.Current?.Set((int)F(n));
    [DevCommand("crime")] public static void Do(string kind) { if (Player.Current is { } p) Crimes.Happen(Enum.Parse<Crime>(kind, true), p.Position); }
    [DevCommand("police.off")] public static void Off(string on) => Mods.SetNoPolice(on == "1");
    [DevCommand("police.view")] public static void View(string on) => Mods.SetShowKnown(on == "1");
    [DevCommand("police.lose")] public static void Lose() => ModEvents.LoseThem();
    [DevCommand("police.call")] public static void Call() => ModEvents.Witness();
    [DevCommand("police.hot")] public static void Hot() => ModEvents.HotPlace();
    [DevCommand("police.block")] public static void Block() => ModEvents.RoadBlock();
    [DevCommand("police.arrest")] public static void Arrest() => PlayerFate.Current?.Arrest(0.1f);
    [DevCommand("police.tell")] public static void Tell()
    {
        if (Wanted.Current is not { } w || Dispatch.Current is not { } d || Player.Current is not { } p) return; string N(float v) => v.ToString("0.0", CultureInfo.InvariantCulture);
        Log.Info($"[Test] stars {w.Stars} points {N(w.Points)} {w.State} unseen {N(w.Unseen)} radius {N(w.Radius)} inside {w.Inside(p.Position)} faded {N(w.Faded)} hot {w.Hots.Count} looks '{w.Looks.Words}' fits {w.Looks.Fits(p)} cash {Wallet.Current?.Cash} health {N(p.Health?.Now ?? 0f)} cuffs {N(Handcuffs.Current?.Share ?? 0f)} blocks {RoadBlocks.Current?.Built} kept {Evidence.Kept.Count} music {Music.Current?.Now} siren {Sirens.Current?.Now:0.00} arms {p.Arms?.All.Count} flat {(p.Car?.Damage is { } dm ? Enumerable.Range(0, 4).Count(dm.Flat) : 0)}");
        Log.Info("[Test] cars " + string.Join("; ", d.Cars.Select(c => $"{c.Unit.Title} {c.Job}{(c.Shown ? "" : " far")} {CarEyes.Flat(c.Position, p.Position):0}m v{(c.Shown ? c.Body.Velocity.Length() : 0f):0} crew {c.Aboard}/{c.Crew.Count}{(c.Eyes.Sees ? " SEES" : c.Eyes.Views ? " views" : "")}")) + (PoliceHelicopter.Current is { Here: true } h ? $"; helicopter {CarEyes.Flat(h.Position, p.Position):0}m{(h.Eyes.Sees ? " SEES" : "")}" : ""));
        Log.Info("[Test] officers " + string.Join("; ", TownPeople.Current!.All.Where(c => c.Officer != null && c.Body != null).Select(c => $"{c.Officer!.Unit.Title} {c.Doing} {CarEyes.Flat(c.Position, p.Position):0}m{(c.Officer.Eyes.Sees ? " SEES" : c.Officer.Eyes.Views ? " views" : "")}{(c.Officer.Returns ? " returns" : "")}")) + $" | diary {string.Join(" / ", Crimes.Diary.TakeLast(6))} | callers {TownPeople.Current.All.Count(c => c.Doing == Doing.Call)}");
    }
}
