using System;
using System.Collections.Generic;
using Funke;
using Funke.UI.Widgets;

/// <summary>The mod menu at the right side, while the game goes on. F5 opens and closes it, on a touchscreen MODS and CLOSE; there it is larger, with the pages at the left. Every button is one line in a page below; what it does is in ModEvents.</summary>
public sealed class ModView : PixelView
{
    private const float k_Wide = 560f, k_In = 20f, k_Tall = 642f, k_Right = 20f, k_Top = 90f;
    private static readonly string[] s_Pages = { "PEOPLE", "WEAPONS", "VEHICLES", "CAR", "POLICE", "PLACES", "WEATHER", "GAME" };
    private int m_Page;
    private float m_Y;
    private ulong m_Panel;
    private bool m_Thumbs;                                          // laid out for fingers
    private float m_Wide = k_Wide, m_In = k_In;                     // how wide the panel is, and where its buttons begin
    /// <summary>The buttons at the edge give way to it.</summary>
    public bool Covers => Shown && m_Thumbs;
    public ModView(UiArt art) : base(art, 6) { }
    public void Page(int page) { m_Page = page; Redraw(); }
    /// <summary>Is the mouse over it? Then a click belongs to the menu and not to the game.</summary>
    public bool Holds(Vector2 mouse)
    {
        if (!Shown) return false; if (m_Thumbs) return true; float unit = (PixelCamera.Current?.PixelSize ?? 2) / Px, x = Application.ScreenWidth / unit - mouse.X / unit, y = mouse.Y / unit;
        return x > k_Right - 6f && x < k_Right + k_Wide + 6f && y > k_Top - 6f && y < k_Top + k_Tall + 6f;
    }

    public override void Tick() { if (Shown && Pad.On != m_Thumbs) Redraw(); base.Tick(); }

    protected override void Layout()
    {
        m_Thumbs = Pad.On; if (m_Thumbs) { Thumbs(); return; } m_Wide = k_Wide; m_In = k_In;
        m_Panel = Plate(Root, "mods", new At(-k_Right, k_Top, k_Wide, k_Tall, 1f)); m_Y = 18f;
        Text(m_Panel, "mods/title", "MOD MENU", 16f, Look.Orange, new At(k_In, m_Y, 220f, 16f)); Text(m_Panel, "mods/key", "F5 CLOSES", 16f, Look.Soft, new At(-k_In, m_Y, 160f, 16f, 1f), TextAlign.Right); m_Y += 32f;
        float w = MathF.Floor((k_Wide - 2f * k_In - 12f) / 4f / Px) * Px; for (int i = 0; i < s_Pages.Length; i++) { int k = i; Button(m_Panel, "mods/page" + i, s_Pages[i], new At(k_In + i % 4 * (w + 4f), m_Y + i / 4 * 38f, w, 34f), () => Page(k), i == m_Page ? Look.Orange : Look.Button); }
        m_Y += 94f; Content();
    }
    private void Content() { switch (m_Page) { case 0: People(); break; case 1: Weapons(); break; case 2: Vehicles(); break; case 3: Cars(); break; case 4: Police(); break; case 5: Places(); break; case 6: Skies(); break; default: Game(); break; } }
    /// <summary>For fingers: as much of the picture as there is, the pages at the left, large buttons at the right.</summary>
    private void Thumbs()
    {
        float unit = (PixelCamera.Current?.PixelSize ?? 2) / Px, w = MathF.Min(1160f, MathF.Floor(Application.ScreenWidth / unit / Px) * Px - 40f), h = MathF.Min(580f, MathF.Floor(Application.ScreenHeight / unit / Px) * Px - 24f), tab = MathF.Floor((h - 92f) / s_Pages.Length / Px) * Px;
        m_Panel = Plate(Root, "mods", new At(0f, 0f, w, h, 0.5f, 0.5f)); Text(m_Panel, "mods/title", "MOD MENU", 32f, Look.Orange, new At(k_In, 24f, 400f, 32f)); Button(m_Panel, "mods/close", "CLOSE", new At(-k_In, 12f, 190f, 54f, 1f), () => Screens.Current?.ShowMods(false), Look.Orange);
        for (int i = 0; i < s_Pages.Length; i++) { int k = i; Button(m_Panel, "mods/page" + i, s_Pages[i], new At(k_In, 80f + i * tab, 176f, tab - 8f), () => Page(k), i == m_Page ? Look.Orange : Look.Button); }
        m_Wide = w; m_In = k_In + 196f; m_Y = 80f; Content();
    }

    private void People()
    {
        Tiles("TEMPERS", 3, ("MIXED", Mods.Mood == TownMood.Mixed, () => Mods.SetMood(TownMood.Mixed)), ("TIMID", Mods.Mood == TownMood.Timid, () => Mods.SetMood(TownMood.Timid)), ("WILD", Mods.Mood == TownMood.Wild, () => Mods.SetMood(TownMood.Wild)));
        Tiles("EVENTS", 2, ("ANGRY MOB", null, ModEvents.Mob), ("ARMED MOB", null, ModEvents.ArmedMob), ("ANGRY DRIVER", null, ModEvents.Hunt), ("PANIC", null, ModEvents.Panic), ("SHOTS NEAR BY", null, ModEvents.Shots), ("CAR THEFT", null, ModEvents.Theft), ("FIRE NEAR BY", null, () => ModEvents.Nearest()?.Damage?.Ignite()), ("CALM DOWN ALL", null, ModEvents.Calm));
        Tiles("PLAYER", 2, ("NEVER HURT", Mods.Safe, () => Mods.SetSafe(!Mods.Safe)), ("HEAL", null, () => Player.Current?.Health?.Fill()), ("KNOCKED OUT", null, ModEvents.KnockOut));
        Tiles("NELL", 2, ("WELCOME", null, () => Say(f => f.Welcome)), ("THEFT CALL", null, () => Say(f => f.Theft)));
    }
    private void Weapons()
    {
        Arms? arms = Player.Current?.Arms; List<(string, bool?, Action)> all = new(); if (Armoury.Current is { } a) for (int i = 0; i < a.Weapons.Count; i++) { int k = i; all.Add((a.Weapons[i].Title.ToUpperInvariant(), i == 0 ? arms?.Now == null : arms?.Now == a.Weapons[i], () => ModEvents.Arm(k))); }
        Tiles("TAKE", 2, all.ToArray()); Tiles("AMMUNITION", 2, ("FULL", null, ModEvents.Refill), ("ENDLESS", Mods.Endless, () => Mods.SetEndless(!Mods.Endless)));
        Tiles("BLOOD", 2, ("OFF", !GameSettings.Blood, () => GameSettings.Blood = false), ("ON", GameSettings.Blood, () => GameSettings.Blood = true));
    }
    private static void Say(Func<FirstSteps, TalkData?> which) { if (Talks.Current is { } t && t.Entity.GetComponent<FirstSteps>() is { } f && which(f) is { } talk) t.Play(talk); }
    private void Vehicles()
    {
        (string, bool?, Action) One(string label, string prefab) => (label, null, () => ModEvents.Bring(prefab));
        Tiles("ON WHEELS", 3, One("COUPE", "Coupe"), One("SEDAN", "Sedan"), One("PICKUP", "Pickup"), One("TAXI", "Taxi"), One("BUGGY", "Buggy"), One("AMBULANCE", "Ambulance"), One("BUS", "Bus"), One("LORRY", "Lorry"), One("MOTORBIKE", "Motorbike"), One("SCOOTER", "Scooter"), One("PATROL", "Patrol"), One("SWAT VAN", "Swat"), One("ARMY TRUCK", "Army"), One("ARMOUR", "Armour"));
        Tiles("ON WATER", 3, One("SPEEDBOAT", "MotorBoat"), One("FISHING", "FishingBoat"), One("POLICE", "PoliceBoat"));
        Tiles("IN THE AIR", 3, One("HELICOPTER", "Helicopter"), One("ARMY HELI", "ArmyHelicopter"), One("SEAPLANE", "Seaplane"));
    }
    private void Cars()
    {
        Tiles("NEAREST CAR", 2, ("ALARM", null, ModEvents.Ring), ("FLAT TYRE", null, () => ModEvents.Nearest()?.Damage?.Burst(Dice.Chance(0.5f) ? 0 : 1)), ("SET ON FIRE", null, () => ModEvents.Nearest()?.Damage?.Ignite()), ("BLOW UP", null, () => ModEvents.Nearest()?.Damage?.Explode()));
        Tiles("MY CAR", 2, ("REPAIR", null, () => (Player.Current?.Car ?? Player.Current?.Last)?.Damage?.Repair()), ("SET ON FIRE", null, () => Player.Current?.Car?.Damage?.Ignite()));
    }
    private void Police()
    {
        int stars = Wanted.Current?.Stars ?? 0; List<(string, bool?, Action)> all = new() { ("NONE", stars == 0, () => Wanted.Current?.Clear()) }; for (int i = 1; i < 7; i++) { int k = i; all.Add((i == 1 ? "1 STAR" : i + " STARS", stars == i, () => Wanted.Current?.Set(k))); } Tiles("WANTED", 3, all.ToArray());
        Tiles("EVENTS", 2, ("LOSE THEM", null, ModEvents.LoseThem), ("ROAD BLOCK", null, ModEvents.RoadBlock), ("SOMEBODY CALLS", null, ModEvents.Witness), ("ARREST ME", null, () => PlayerFate.Current?.Arrest(Wanted.Current?.Rules?.Fine ?? 0.1f)), ("HOT PLACE HERE", null, ModEvents.HotPlace), ("WEAPONS BACK", null, () => { if (Player.Current?.Arms is { } arms) Evidence.GiveBack(arms); }));
        Tiles("POLICE", 2, ("NO POLICE", Mods.NoPolice, () => Mods.SetNoPolice(!Mods.NoPolice)), ("WHAT THEY KNOW", Mods.ShowKnown, () => Mods.SetShowKnown(!Mods.ShowKnown)));
    }
    private void Places()
    {
        List<(string, bool?, Action)> all = new(); foreach (Landmark l in TownLoader.Current?.Town?.Landmarks ?? new()) all.Add((l.Name, null, () => ModEvents.Travel(l)));
        Tiles("GO TO", 3, all.ToArray());
    }
    private void Skies()
    {
        Tiles("WEATHER", 2, ("BY THE CLOCK", Weather.Held == null, () => Weather.Hold(null)), ("CLEAR", Weather.Held == Sky.Clear, () => Weather.Hold(Sky.Clear)), ("CLOUDY", Weather.Held == Sky.Cloudy, () => Weather.Hold(Sky.Cloudy)), ("RAIN", Weather.Held == Sky.Rain, () => Weather.Hold(Sky.Rain)), ("STORM", Weather.Held == Sky.Storm, () => Weather.Hold(Sky.Storm)), ("FOG", Weather.Held == Sky.Fog, () => Weather.Hold(Sky.Fog)));
    }
    private void Game()
    {
        Tiles("SPEED", 3, ("X0.3", Mods.Pace == 0.3f, () => Mods.SetPace(0.3f)), ("X1", Mods.Pace == 1f, () => Mods.SetPace(1f)), ("X2", Mods.Pace == 2f, () => Mods.SetPace(2f)));
        Tiles("DISPLAYS", 2, ("SHOWN", !Mods.HudOff, () => Mods.SetHudOff(false)), ("HIDDEN", Mods.HudOff, () => Mods.SetHudOff(true)));
        Tiles("MONEY", 3, ("+$100", null, () => Wallet.Current?.Earn(100)), ("+$5,000", null, () => Wallet.Current?.Earn(5000)), ("NONE", null, () => Wallet.Current?.Set(0)));
        Tiles("GAME", 2, ("SAVE NOW", null, () => SaveGame.Current?.Save()), ("ALL HOMES", null, () => { foreach (HomeRow h in Homes.All) Homes.Take(h.Id); }), ("ARMOUR VEST", null, () => { if (Player.Current?.Health is { } h) h.Vest = 100f; }), ("TITLE SCREEN", null, () => Screens.Current?.ShowTitle()));
        Tiles("", 1, ("RESET ALL MODS", null, Mods.Reset));
    }

    /// <summary>A line of text and buttons below it. on: null for something that happens once, otherwise whether this is what is chosen now.</summary>
    private void Tiles(string label, int columns, params (string Label, bool? On, Action Go)[] tiles)
    {
        if (label != "") { Text(m_Panel, "mods/l" + label, label, 16f, Look.Soft, new At(m_In, m_Y, 400f, 16f)); m_Y += m_Thumbs ? 20f : 24f; }
        // Fingers need high buttons, so as many of them stand in a row there as the longest text (16 a letter) allows.
        if (m_Thumbs) { int longest = 6; foreach (var t in tiles) longest = Math.Max(longest, t.Label.Length); columns = Math.Clamp((int)((m_Wide - m_In - k_In + 8f) / (longest * 16f + 20f)), 1, 5); } float high = m_Thumbs ? 48f : 34f, row = high + 8f, w = MathF.Floor((m_Wide - m_In - k_In - 8f * (columns - 1)) / columns / Px) * Px;
        for (int i = 0; i < tiles.Length; i++) { (string text, bool? on, Action go) = tiles[i]; Button(m_Panel, $"mods/{m_Page}{label}{i}", text, new At(m_In + i % columns * (w + 8f), m_Y + i / columns * row, w, high), () => { go(); Redraw(); }, on == true ? Look.Teal : Look.Button); }
        m_Y += (tiles.Length + columns - 1) / columns * row + (m_Thumbs ? 8f : 14f);
    }
}
