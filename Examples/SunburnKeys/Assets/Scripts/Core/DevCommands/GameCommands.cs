using System.Globalization;
using Funke;

/// <summary>Shortcuts for tests: funke console, --exec and input scripts.</summary>
public static class GameCommands
{
    private static float F(string s) => float.Parse(s, CultureInfo.InvariantCulture);
    private static T? Hand<T>() where T : EntityScript, new() => Player.Current?.Entity.GetComponent<T>();

    /// <summary>Puts the person somewhere on foot.</summary>
    [DevCommand("go")] public static void Go(string x, string z) { if (Player.Current is { Person: { } w, OnFoot: true } p) { w.Place(new Vector3(F(x), 0.05f, F(z)), w.Facing); p.View?.Follow(w.Entity, true); } }
    /// <summary>Walks towards a direction of the screen: right, up, running.</summary>
    [DevCommand("walk")] public static void Walk(string right, string up, string run) { if (Hand<PlayerOnFoot>() is { } f) f.Script = (F(right), F(up), run == "1"); }
    /// <summary>Gives walking and driving back to the keys.</summary>
    [DevCommand("keys")] public static void Own() { if (Hand<PlayerOnFoot>() is { } f) f.Script = null; if (Hand<PlayerDriver>() is { } d) d.Script = null; }
    /// <summary>Sits down in the nearest car, however far away it is, of this name or any.</summary>
    [DevCommand("take")] public static void Take(string kind)
    {
        if (Player.Current is not { } p) return;
        CarBody? best = null; foreach (CarBody c in CarBody.All) if (c.Entity.IsEnabled && (kind == "any" || c.Entity.Name.StartsWith(kind)) && (best == null || c.Distance(p.Position) < best.Distance(p.Position))) best = c;
        if (best == null) return;
        if (best.Distance(p.Position) < p.Reach) p.Entry?.Begin(best); else { if (Traffic.Current?.Of(best) is { } town) Traffic.Current.Leave(town); p.Sit(best); }
    }
    [DevCommand("leave")] public static void Leave() => Log.Info($"[Tell] got out: {Player.Current?.GetOut()}");
    /// <summary>Moves the car, and the camera with it. yaw: 0 north, 90 west, 180 south, -90 east.</summary>
    [DevCommand("car.at")] public static void CarAt(string x, string z, string yaw) { if (Player.Current is { Car: { } c } p) { c.Place(new Vector3(F(x), 0.1f, F(z)), F(yaw)); p.View?.Follow(c.Entity, true); } }
    /// <summary>Holds the pedals: throttle, steering, handbrake.</summary>
    [DevCommand("drive")] public static void Drive(string throttle, string steering, string hand) { if (Hand<PlayerDriver>() is { } d) d.Script = (F(throttle), F(steering), hand == "1"); }
    /// <summary>Follows the highway: speed in m/s, east or west.</summary>
    [DevCommand("highway")] public static void Highway(string speed, string way) { if (Player.Current?.Entity is { } e) { HighwayDriver? h = e.GetComponent<HighwayDriver>() ?? e.AddComponent<HighwayDriver>(); h!.Speed = F(speed); h.East = way == "east"; } }
    /// <summary>Flies the camera from west to east, in m/s.</summary>
    [DevCommand("fly")] public static void Fly(string speed) { if (Player.Current?.View is { } view) { Entity e = Entity.Create3D("Flight", new Vector3(-195f, 20f, 0f)); e.AddComponent<Flight>()!.Speed = F(speed); view.Follow(e, true); } }
    /// <summary>Loads the whole town and keeps it.</summary>
    [DevCommand("town.all")] public static void All(string on) { if (TownLoader.Current is { } t) t.KeepAll = on == "1"; }
    /// <summary>Lines up people with looks of one wardrobe, by its number in TownPeople.</summary>
    [DevCommand("crowd")] public static void Crowd(string wardrobe, string count, string x, string z)
    {
        if (TownPeople.Current is not { Person: { } source } town) return;
        int n = (int)F(count), row = (int)System.MathF.Ceiling(System.MathF.Sqrt(n));
        for (int i = 0; i < n; i++) Entity.Instantiate3D(source, new Vector3(F(x) + i % row * 1.7f, 0.05f, F(z) + i / row * 1.7f), new Vector3(0f, 225f + 30f * (i % 5 - 2), 0f)).GetComponent<Outfit>()?.Wear(town.Wardrobes[(int)F(wardrobe)].Pick((uint)i + 1u));
    }
    [DevCommand("probe.start")] public static void Start() { if (FrameProbe.Current is { } p) p.Restart(); else Entity.Create("Probe").AddComponent<FrameProbe>(); }
    [DevCommand("probe.tell")] public static void Tell(string name) => FrameProbe.Current?.Tell(name);
    [DevCommand("view")] public static void View(string lines) { if (PixelCamera.Current is { } c) c.Lines = (int)F(lines); }
    /// <summary>Opens the mod menu at a page, or closes it with -1.</summary>
    [DevCommand("mods")] public static void Menu(string page) => Screens.Current?.ShowMods((int)F(page) >= 0, (int)F(page));
    /// <summary>What the button CAR of the mod menu does.</summary>
    [DevCommand("weather")] public static void Air(string sky) => Weather.Hold(System.Enum.TryParse(sky, true, out Sky s) ? s : null);
    [DevCommand("veils")] public static void Behind() => Log.Info($"[Test] see-through {Veils.Now.Count} {Veils.Now.Most:0.00}, weather {Weather.Now}");
    [DevCommand("bring")] public static void Bring(string kind) => ModEvents.Bring(kind);
    [DevCommand("travel")] public static void Travel(string place) { if (TownLoader.Current?.Town?.Landmarks.Find(l => l.Name.StartsWith(place)) is { } l) ModEvents.Travel(l); }
    [DevCommand("pause")] public static void Pause(string on) => Screens.Current?.Pause(on == "1");
    [DevCommand("tell")] public static void Tell()
    {
        if (Player.Current is not { } p) return;
        Vector3 at = p.Position; Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Tell] t={Time.ElapsedTime:0.00} {(p.Car != null ? p.Car.Entity.Name : "foot")} pos=({at.X:0.0},{at.Y:0.00},{at.Z:0.0}) speed={p.Car?.ForwardSpeed ?? p.Person?.Speed ?? 0f:0.0} wheels={p.Car?.Grounded} near={p.Near?.Entity.Name} loaded={TownLoader.Current?.Loaded} control={p.HasControl}"));
    }
}
