using System.Collections.Generic;
using Funke;

/// <summary>Owns the interface: what is on the picture while playing (Hud), and which whole screen is in front of it.</summary>
public class Screens : EntityScript
{
    public Player? Player;
    public UiArt? Art;
    [ToolTip("What Nell says when she is called.")] public TalkData? Hints;
    [ToolTip("Tests go straight into the game; this shows them the first screen too.")] public bool AlwaysTitle;
    public static Screens? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    private Hud? m_Hud;
    private CurtainView? m_Curtain;
    private PauseView? m_Pause; private ModView? m_Mods; private ShopView? m_Shop; private WardrobeView? m_Wardrobe; private SprayView? m_Spray; private MapView? m_Map; private PhoneView? m_Phone; private TitleView? m_Title; private PartyView? m_Party;
    private readonly List<ScreenView> m_Open = new();
    private bool m_Began, m_Photo, m_Load; private float m_PhotoFrom;

    /// <summary>Nothing is in front of the town, and nobody takes a photo.</summary>
    public bool Plain => m_Open.Count == 0 && !m_Photo;
    /// <summary>The thumbs have the town to themselves: no phone and no menu.</summary>
    public bool Playing => Plain && m_Phone is not { Shown: true } && m_Curtain is { Closed: false };
    /// <summary>The first screen is behind the player.</summary>
    public bool Began { get; private set; }
    /// <summary>Nothing can be opened: it is dark, or the player lies on the ground.</summary>
    private bool Busy => m_Curtain is { Closed: true } || PlayerFate.Current is { Out: true } || Rest.Current is { Dark: > 0f };

    public override void OnStart()
    {
        Window.Title = "Sunburn Keys"; if (Art == null || Player == null) return; Current = this;
        m_Curtain = new CurtainView(Art); m_Curtain.Show(true); m_Hud = new Hud(Art, Player); m_Pause = new PauseView(Art, Quit); m_Mods = new ModView(Art); m_Shop = new ShopView(Art, Player); m_Wardrobe = new WardrobeView(Art, Player); m_Spray = new SprayView(Art); m_Map = new MapView(Art); m_Phone = new PhoneView(Art, this); m_Title = new TitleView(Art, Play); m_Party = new PartyView(Art, () => Play(SaveGame.Current?.Read() != null));
    }
    public override void OnDestroy() { if (Current == this) Current = null; m_Hud?.Dispose(); m_Map?.Release(); foreach (PixelView? v in new PixelView?[] { m_Curtain, m_Pause, m_Mods, m_Shop, m_Wardrobe, m_Spray, m_Map, m_Phone, m_Title, m_Party }) v?.Dispose(); }

    // ---- whole screens
    /// <summary>Puts a screen in front of the one that is there.</summary>
    public void Open(ScreenView v) { if (Player == null || Busy || m_Open.Contains(v)) return; m_Phone?.Show(false); if (m_Open.Count > 0) m_Open[^1].Show(false); m_Open.Add(v); GameTime.Pause(m_Open.Exists(o => o.Stops) && !m_Open.Contains(m_Title!)); Player.HasControl = false; v.Show(true); }
    /// <summary>Back to the screen below, or to the game.</summary>
    public void Close()
    {
        if (m_Open.Count == 0) return; m_Open[^1].Show(false); m_Open.RemoveAt(m_Open.Count - 1); if (m_Open.Count > 0) { m_Open[^1].Show(true); return; }
        GameTime.Pause(false); if (Player != null) Player.HasControl = true;
    }
    public void CloseAll() { while (m_Open.Count > 0) Close(); }
    public void Pause(bool on) { if (m_Pause == null) return; if (on) Open(m_Pause.At(false)); else CloseAll(); }
    public void ShowOptions() { if (m_Pause != null) Open(m_Pause.At(true)); }
    public void ShowMap(bool taxi) { if (m_Map == null) return; if (taxi && (Player is not { OnFoot: true } || Room.Current != null)) { Say(Room.Current != null ? "TAXIS WAIT OUTSIDE" : "YOU HAVE A CAR ALREADY"); return; } Open(m_Map.For(taxi)); }
    public void ShowPhone(bool on) { if (m_Open.Count == 0 && !Busy) m_Phone?.Show(on); }
    public void ShowMods(bool on, int page = -1) { if (m_Mods == null || m_Curtain is { Closed: true }) return; if (page >= 0) m_Mods.Page(page); if (m_Mods.Shown != on) { Sfx.Play("UiMove"); m_Mods.Show(on); } }
    /// <summary>The mod menu for fingers takes the place of the sticks.</summary>
    public bool ModsCover => m_Mods?.Covers == true;
    public void ShowTitle() { if (m_Title != null) Open(m_Title); }
    public void ShowParty() { if (m_Party != null) Open(m_Party.From(m_Title != null && m_Open.Contains(m_Title))); }
    public void Photo(bool on) { m_Photo = on; m_PhotoFrom = Time.RealtimeSinceStartup + 0.6f; if (on) Say("ANY KEY ENDS THE PHOTO", 1.4f); }
    public void Say(string line, float seconds = 3f) => m_Hud?.Say(line, seconds);
    /// <summary>The screen of a counter or of the spray booth.</summary>
    public void Enter(Usable spot)
    {
        if (spot is SprayBooth booth && Player?.Car is { } car && m_Spray != null) { m_Spray.Enter(booth, car); Open(m_Spray); }
        if (spot is not Counter { Shop: { } shop }) return; Sfx.Play("Bell", 0.6f);
        if (shop.Kind == ShopKind.Clothes) { m_Wardrobe?.Enter(shop); if (m_Wardrobe != null) Open(m_Wardrobe); } else { m_Shop?.Enter(shop); if (m_Shop != null) Open(m_Shop); }
    }
    /// <summary>The mouse is over a menu, so a click is not for the game.</summary>
    public bool Holds(Vector2 mouse) => m_Mods?.Holds(mouse) == true || m_Phone?.Holds(mouse) == true;

    // ---- the beginning and the end
    private void Play(bool saved)
    {
        CloseAll(); if (Player == null) return; Began = true; if (!saved) { SaveGame.Current?.Delete(); Talks.Current?.Entity.GetComponent<FirstSteps>()?.Again(); return; }
        Player.HasControl = false; m_Curtain?.Close(); m_Load = true;
    }
    private void Quit() { SaveGame.Current?.Save(); Application.Quit(); }
    private void Begin()
    {
        if (m_Load) { m_Load = false; SaveGame.Current?.Load(); return; }         // and wait for the ground there
        m_Curtain!.Open(); if (Traffic.Current is { } traffic) traffic.Began = true; if (Player != null) Player.HasControl = true;
        if (m_Began) return; m_Began = true; if (AlwaysTitle || !Application.IsAutomatedRun) { m_Open.Clear(); ShowTitle(); } else Began = true;
    }

    private static bool Pressed(KeyCode key, GamepadButton button) => Input.GetKeyDown(key) || Input.GetGamepadButtonDown(button);
    private void Keys()
    {
        if (m_Photo) { if (Time.RealtimeSinceStartup > m_PhotoFrom && (Input.GetAnyKey() || Input.GetMouseButtonDown(MouseButton.Left))) Photo(false); return; }
        if (Pad.Pressed(PadKey.Pause)) { Pause(true); return; } if (Pad.Pressed(PadKey.Phone)) { ShowPhone(true); return; } if (Pad.Pressed(PadKey.Mods)) { ShowMods(true); return; } if (Pad.Pressed(PadKey.Map)) { ShowMap(false); return; }
        if (Pressed(KeyCode.Escape, GamepadButton.Start)) { if (m_Open.Count > 0) { if (!m_Open[^1].Back()) Close(); } else if (m_Phone is { Shown: true }) m_Phone.Show(false); else Pause(true); return; }
        if (m_Open.Count > 0 && Input.GetGamepadButtonDown(GamepadButton.B)) { if (!m_Open[^1].Back()) Close(); return; }
        if (Input.GetKeyDown(KeyCode.M)) { if (m_Open.Count == 0) ShowMap(false); else if (m_Open[^1] == m_Map) Close(); }
        if (Pressed(KeyCode.P, GamepadButton.DPadUp) && m_Phone is { } phone && (!phone.Shown || Input.GetKeyDown(KeyCode.P))) ShowPhone(!phone.Shown);
        if (Pressed(KeyCode.F5, GamepadButton.Back)) ShowMods(m_Mods is { Shown: false });
    }
    public override void OnUpdate()
    {
        if (Player == null || m_Curtain == null || m_Hud == null) return; Party.Tick();
        if (m_Curtain.Closed) { if (TownLoader.Current is { Ready: true } && (TownPeople.Current?.Ready ?? true) && (Traffic.Current?.Ready ?? true) && (Dispatch.Current?.Ready ?? true)) Begin(); } else Keys();
        Waypoint.Tick(); m_Hud.Tick(Plain && !Mods.HudOff && !m_Curtain.Closed, m_Photo); foreach (PixelView? v in new PixelView?[] { m_Phone, m_Shop, m_Wardrobe, m_Spray, m_Map, m_Mods, m_Pause, m_Title, m_Party, m_Curtain }) v?.Tick();
    }
}
