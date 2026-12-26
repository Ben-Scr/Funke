using System;
using System.Collections.Generic;
using Funke;

public enum PadKey { None, Fire, Use, Reload, Weapon, Gas, Brake, Drift, Up, Down, Phone, Pause, Map, Talk, Mods }

/// <summary>Sticks and buttons on a touchscreen. The left thumb walks or steers from wherever it lands, the right one has the buttons; the attack button aims while it is dragged.
/// Everything that reads keys asks here as well. PadView draws it.</summary>
public static class Pad
{
    public readonly record struct Key(PadKey Which, At Place, string Label, bool Bare = false, bool Main = false);
    /// <summary>Units that the thumb moves for a full push, and the share of it from which the player runs.</summary>
    public const float Travel = 84f, RunFrom = 0.86f;
    private const float k_Aims = 22f, k_Around = 10f;

    /// <summary>Fingers are used and not a mouse, keys or a gamepad.</summary>
    public static bool On { get; private set; }
    /// <summary>A phone or tablet from the start: a smaller town crowd, so it runs well.</summary>
    public static bool Phone => s_Phone ??= WebPage.Touch || Application.Platform is Platform.Android or Platform.iOS;
    private static bool? s_Phone;
    /// <summary>X to the right and Y up, up to length 1.</summary>
    public static Vector2 Stick { get { Read(); return s_Stick; } }
    public static bool Runs => Stick.Length() > RunFrom;
    /// <summary>Where the attack button is dragged to, X right and Y down. Zero while it is only held.</summary>
    public static Vector2 Aim { get { Read(); return s_Aim; } }
    /// <summary>Where the thumb came down, in units. Nothing while it is away.</summary>
    public static Vector2? Origin { get { Read(); return s_Move != 0 ? s_Origin : null; } }
    /// <summary>The weapon wheel is open, and the point that a finger chose with, in pixels.</summary>
    public static bool Wheel { get { Read(); return s_Wheel; } }
    public static Vector2? WheelAt { get; private set; }
    public static IReadOnlyList<Key> Keys { get { Read(); return s_Keys; } }
    public static bool Held(PadKey k) { Read(); return s_Held.ContainsKey(k); }
    public static bool Pressed(PadKey k) { Read(); return s_Pressed.Contains(k); }

    private static readonly List<Key> s_Keys = new();
    private static readonly Dictionary<PadKey, long> s_Held = new();
    private static readonly HashSet<PadKey> s_Pressed = new();
    private static Vector2 s_Stick, s_Aim, s_Origin;
    private static long s_Move, s_Choice;                            // finger + 1, 0 is none
    private static bool s_Wheel;
    private static int s_Frame = -1;
    private static float s_Last = -9f;
    [ResetOnPlay] private static void Forget() { s_Frame = -1; s_Last = -9f; s_Phone = null; On = Phone; Release(); }
    private static void Release() { s_Keys.Clear(); s_Held.Clear(); s_Pressed.Clear(); s_Stick = s_Aim = Vector2.Zero; s_Move = s_Choice = 0; s_Wheel = false; WheelAt = null; }

    /// <summary>Pixels to a unit of the interface.</summary>
    private static float Unit => (PixelCamera.Current?.PixelSize ?? 2) / PixelView.Px;

    /// <summary>Once a frame, for whoever asks first.</summary>
    private static void Read()
    {
        if (s_Frame == Time.FrameCount) return; s_Frame = Time.FrameCount; s_Pressed.Clear(); int n = Input.TouchCount; float now = Time.RealtimeSinceStartup;
        if (n > 0) { On = true; s_Last = now; }
        // The first finger also moves the mouse, so a click only counts as one when no finger was there.
        else if (now - s_Last > 0.6f && (Input.GetAnyKey() || Input.GetMouseButtonDown(MouseButton.Left) || Input.GetGamepadButtonDown(GamepadButton.A) || Input.GetGamepadButtonDown(GamepadButton.Start))) On = false;
        if (!On || Player.Current is not { HasControl: true } p || Screens.Current is not { Playing: true, ModsCover: false }) { Release(); return; }
        Lay(p); foreach (PadKey k in new List<PadKey>(s_Held.Keys)) if (!s_Keys.Exists(b => b.Which == k)) s_Held.Remove(k);
        bool move = false, choice = false; float unit = Unit; Vector2 screen = new Vector2(Application.ScreenWidth, Application.ScreenHeight) / unit;
        for (int i = 0; i < n; i++)
        {
            Touch t = Input.GetTouch(i); long id = t.Id + 1; Vector2 at = t.Position / unit; bool gone = t.Phase == TouchPhase.Ended;
            if (t.Phase == TouchPhase.Began)
            {
                if (s_Wheel) { s_Choice = id; WheelAt = t.Position; choice = true; continue; }
                PadKey hit = At(at, screen); if (hit == PadKey.Weapon) { s_Wheel = true; s_Choice = 0; WheelAt = null; continue; }
                if (hit != PadKey.None) { s_Held[hit] = id; s_Pressed.Add(hit); }
                else if (at.X < screen.X * 0.46f && s_Move == 0) { s_Move = id; s_Origin = at; }
            }
            if (id == s_Choice) { WheelAt = t.Position; choice = !gone; }
            if (id == s_Move && !gone) { move = true; Vector2 d = (at - s_Origin) / Travel; if (d.Length() > 1f) { s_Origin = at - d.Normalized() * Travel; d = d.Normalized(); } s_Stick = d.Length() < 0.14f ? Vector2.Zero : new Vector2(d.X, -d.Y); }
        }
        if (!move) { s_Move = 0; s_Stick = Vector2.Zero; } if (s_Choice != 0 && !choice) { s_Choice = 0; s_Wheel = false; }
        // A button stays down as long as its finger is there, wherever that goes.
        s_Aim = Vector2.Zero; foreach (PadKey k in new List<PadKey>(s_Held.Keys))
        {
            bool there = false; for (int i = 0; i < n; i++) if (Input.GetTouch(i) is var t && t.Id + 1 == s_Held[k] && t.Phase != TouchPhase.Ended) { there = true; if (k == PadKey.Fire && (t.Position - t.StartPosition) / unit is var d && d.Length() > k_Aims) s_Aim = d.Normalized(); }
            if (!there && !s_Pressed.Contains(k)) s_Held.Remove(k);
        }
    }
    private static PadKey At(Vector2 p, Vector2 screen)
    {
        PadKey best = PadKey.None; float near = k_Around;
        foreach (Key k in s_Keys) { At a = k.Place; float x = a.AX * (screen.X - a.W) + a.X, y = a.AY * (screen.Y - a.H) + a.Y, d = new Vector2(MathF.Max(MathF.Max(x - p.X, p.X - x - a.W), 0f), MathF.Max(MathF.Max(y - p.Y, p.Y - y - a.H), 0f)).Length(); if (d < near) { near = d; best = k.Which; } }
        return best;
    }

    private static readonly string[] s_Entry = { "GET IN", "BREAK IN", "STEAL" };
    /// <summary>What there is to press right now, places like those of widgets.</summary>
    private static void Lay(Player p)
    {
        s_Keys.Clear(); void Put(PadKey k, float x, float y, float w, float h, string label, float ax = 1f, float ay = 1f, bool bare = false, bool main = false) => s_Keys.Add(new Key(k, new At(x, y, w, h, ax, ay), label, bare, main));
        Put(PadKey.Pause, -18f, 14f, 68f, 60f, "II", 1f, 0f); Put(PadKey.Phone, -98f, 14f, 100f, 60f, "PHONE", 1f, 0f); Put(PadKey.Mods, -210f, 14f, 88f, 60f, "MODS", 1f, 0f); Put(PadKey.Map, 18f, 112f, 224f, 224f, "", 0f, 0f, true); Put(PadKey.Weapon, 12f, 46f, 210f, 60f, "", 0f, 0f, true);
        if (Talks.Current is { Line: not null, Folded: false }) Put(PadKey.Talk, 0f, 84f, 760f, 150f, "", 0.5f, 0f, true);
        bool gun = p.Arms?.Now is { Kind: WeaponKind.Gun };
        if (p.Car is { } car)
        {
            bool flies = car.Kind is VehicleKind.Helicopter or VehicleKind.Plane, slow = MathF.Abs(car.ForwardSpeed) < p.LeaveSpeed && car.Ride is not { Rests: false };
            Put(PadKey.Gas, -28f, -28f, 124f, 164f, "GAS"); Put(PadKey.Brake, -166f, -28f, 124f, 116f, "BRAKE");
            if (flies) { Put(PadKey.Up, -28f, -206f, 124f, 84f, "UP"); Put(PadKey.Down, -166f, -158f, 124f, 84f, "DOWN"); } else Put(PadKey.Drift, -166f, -158f, 124f, 84f, "DRIFT");
            if (p.Arms?.Now is { FromCar: true }) Put(PadKey.Fire, -304f, -28f, 124f, 116f, "FIRE");
            if (p.Spot is { } booth) Put(PadKey.Use, -304f, -158f, Wide(booth.Label), 72f, booth.Label, main: true); else if (slow) Put(PadKey.Use, -28f, flies ? -304f : -206f, 124f, 72f, "GET OUT", main: true);
            return;
        }
        Put(PadKey.Fire, -28f, -28f, 150f, 150f, gun ? "FIRE" : "HIT"); if (gun) Put(PadKey.Reload, -28f, -192f, 150f, 72f, "RELOAD");
        string use = p.Spot?.Label ?? (p.OnFoot && p.Near is { } near ? s_Entry[(int)PlayerEntry.Of(near)] : ""); if (use != "") Put(PadKey.Use, -192f, -28f, Wide(use), 88f, use, main: true);
    }
    private static float Wide(string label) => MathF.Max(124f, label.Length * 16f + 28f);

    private static readonly (string Keys, string Fingers)[] s_Words =
    {
        ("Walk a bit with W A S D.", "Walk a bit: left thumb down, then push."), ("Hold SHIFT and run.", "Push all the way and run."), ("Go up to a door and press E.", "Go up to a door and tap GET IN."),
        ("W is gas, S is brake, A and D steer.", "GAS and BRAKE at the right, the left thumb steers."), ("SPACE pulls the handbrake.", "DRIFT pulls the handbrake."), ("M opens the map. Click on it", "Tap the round map. Tap a place on it"),
        ("HOLD W TO TAKE OFF.", "HOLD GAS TO TAKE OFF."), ("SPACE CLIMBS, CTRL SINKS", "UP CLIMBS, DOWN SINKS"), ("CLICK TO SET A MARK", "TAP TO SET A MARK"), ("ANY KEY ENDS THE PHOTO", "TAP TO END THE PHOTO"),
    };
    /// <summary>The same line for somebody who has no keys.</summary>
    public static string Say(string line) { if (On) foreach ((string keys, string fingers) in s_Words) line = line.Replace(keys, fingers); return line; }
}
