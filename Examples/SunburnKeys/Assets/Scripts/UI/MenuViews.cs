using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>Stops the game. The controls have a page of their own.</summary>
public sealed class PauseView : ScreenView
{
    private static readonly (string Key, string What)[] s_OnFoot = { ("W A S D", "WALK"), ("SHIFT", "RUN"), ("E", "CAR, SHOP, BED") }, s_InCar = { ("W S", "GAS AND BRAKE"), ("A D", "STEER"), ("SPACE", "HANDBRAKE"), ("E", "GET OUT") }, s_InAir = { ("SPACE", "CLIMB"), ("CTRL", "SINK") },
        s_Armed = { ("MOUSE", "AIM"), ("LEFT", "HIT OR SHOOT"), ("RIGHT", "KEEP AIMING"), ("TAB", "ALL WEAPONS"), ("1 TO 8", "ONE OF THEM"), ("R", "RELOAD") }, s_Other = { ("M", "MAP"), ("P", "PHONE"), ("ENTER", "NEXT LINE"), ("F5", "MOD MENU") };
    private static readonly (string Key, string What)[] s_ThumbFoot = { ("LEFT", "WALK"), ("PUSH ALL", "RUN"), ("ORANGE", "CAR, SHOP, BED") }, s_ThumbCar = { ("LEFT", "STEER"), ("GAS", "DRIVE"), ("BRAKE", "STOP, BACK UP"), ("DRIFT", "HANDBRAKE"), ("UP DOWN", "IN THE AIR") },
        s_ThumbArms = { ("HOLD", "HIT OR SHOOT"), ("DRAG", "AIM"), ("TOP LEFT", "ALL WEAPONS") }, s_ThumbOther = { ("MAP", "LARGE MAP"), ("TALK", "NEXT LINE"), ("MODS", "MOD MENU") };
    private enum Page { Main, Controls, Options }
    private readonly Action m_Quit;
    private Page m_Page; private bool m_Only;
    public PauseView(UiArt art, Action quit) : base(art, 9) { m_Quit = quit; }
    /// <summary>only: just the options, for the phone and the first screen.</summary>
    public PauseView At(bool only) { m_Only = only; m_Page = only ? Page.Options : Page.Main; return this; }
    public override void Show(bool on) { base.Show(on); if (on) Focus(m_Only ? "back" : "resume"); }
    public override bool Back() { if (m_Only || m_Page == Page.Main) return false; Turn(Page.Main); return true; }
    private void Turn(Page to) { string from = m_Page == Page.Options ? "options" : "controls"; m_Page = to; Redraw(); Focus(to == Page.Main ? from : "back"); }

    protected override void Layout()
    {
        Add(Make(Root, "cover", Kind.Stack, new At(0f, 0f, 0f, 0f)) with { Background = 0x100e2090, Options = Options.BlockPointer });
        if (m_Page == Page.Controls) { Controls(); return; }
        if (m_Page == Page.Options) { Settings(); return; }
        ulong p = Plate(Root, "pause", new At(0f, 0f, 320f, 426f, 0.5f, 0.5f)); Text(p, "pause/title", Party.On ? "MENU" : "PAUSED", 32f, Look.Paper, new At(0f, 28f, 316f, 32f), TextAlign.Center); float y = 88f;
        void Way(string name, string label, Action go, uint color = Look.Button) { Button(p, name, label, new At(28f, y, 260f, 40f), go, color); y += 54f; }
        Way("resume", "CONTINUE", Leave, Look.Orange); Way("party", "PLAY TOGETHER", () => Screens.Current?.ShowParty()); Way("mods", "MOD MENU", () => { Screens.Current?.CloseAll(); Screens.Current?.ShowMods(true); }); Way("controls", "CONTROLS", () => Turn(Page.Controls)); Way("options", "OPTIONS", () => Turn(Page.Options)); Way("quit", "QUIT", m_Quit);
    }
    private void Controls()
    {
        ulong p = Plate(Root, "keys", new At(0f, 0f, 880f, 468f, 0.5f, 0.5f)); float y = 24f, x = 32f;
        void Group(string title, (string Key, string What)[] rows)
        {
            Text(p, title, title, 16f, Look.Orange, new At(x, y, 380f, 16f)); y += 30f;
            foreach ((string key, string what) in rows) { Text(p, title + key, key, 16f, Look.Paper, new At(x, y, 140f, 16f)); Text(p, title + what, what, 16f, Look.Soft, new At(x + 140f, y, 270f, 16f)); y += 26f; }
            y += 12f;
        }
        if (Pad.On) { Group("ON FOOT", s_ThumbFoot); Group("IN A CAR OR BOAT", s_ThumbCar); y = 24f; x = 452f; Group("WEAPONS", s_ThumbArms); Group("ANY TIME", s_ThumbOther); }
        else { Group("ON FOOT", s_OnFoot); Group("IN A CAR OR BOAT", s_InCar); Group("IN THE AIR", s_InAir); y = 24f; x = 452f; Group("WEAPONS", s_Armed); Group("ANY TIME", s_Other); } Button(p, "back", "BACK", new At(32f, -28f, 812f, 40f, 0f, 1f), () => Turn(Page.Main), Look.Orange);
    }
    private void Settings()
    {
        ulong p = Plate(Root, "set", new At(0f, 0f, 520f, 358f, 0.5f, 0.5f)); Text(p, "set/title", "OPTIONS", 32f, Look.Paper, new At(0f, 28f, 516f, 32f), TextAlign.Center); float y = 88f;
        void Amount(string name, string label, Func<float> get, Action<float> set)
        {
            Text(p, name, label, 16f, Look.Soft, new At(32f, y + 10f, 200f, 16f)); int now = (int)MathF.Round(get() * 5f);
            Button(p, name + "/less", "-", new At(216f, y, 40f, 34f), () => { set(MathF.Max(0f, now - 1) / 5f); Redraw(); }); for (int i = 0; i < 5; i++) Tile(p, name + i, new At(268f + i * 32f, y + 8f, 26f, 18f), i < now ? Look.Teal : 0x15122aff); Button(p, name + "/more", "+", new At(440f, y, 40f, 34f), () => { set(MathF.Min(5f, now + 1) / 5f); Redraw(); }); y += 46f;
        }
        Amount("sound", "SOUND", () => GameSettings.Sound, v => GameSettings.Sound = v); Amount("music", "MUSIC", () => GameSettings.Music, v => GameSettings.Music = v); Amount("shake", "SHAKE", () => GameSettings.Shake, v => GameSettings.Shake = v);
        Text(p, "blood", "BLOOD", 16f, Look.Soft, new At(32f, y + 10f, 200f, 16f)); bool on = GameSettings.Blood; Button(p, "blood/off", "OFF", new At(216f, y, 128f, 34f), () => { GameSettings.Blood = false; Redraw(); }, on ? Look.Button : Look.Teal); Button(p, "blood/on", "ON", new At(352f, y, 128f, 34f), () => { GameSettings.Blood = true; Redraw(); }, on ? Look.Teal : Look.Button);
        Button(p, "back", "BACK", new At(32f, -26f, 452f, 40f, 0f, 1f), () => { if (m_Only) Leave(); else Turn(Page.Main); }, Look.Orange);
    }
}

/// <summary>Covers the town until the ground at the start is there.</summary>
public sealed class CurtainView : PixelView
{
    private float m_Open;
    public CurtainView(UiArt art) : base(art, 9) { }
    public bool Closed => Shown && m_Open <= 0f;
    public void Open() { if (m_Open <= 0f) m_Open = 0.01f; }
    public void Close() { m_Open = 0f; Show(true); Redraw(); }
    public override void Tick()
    {
        if (m_Open > 0f && Shown) { m_Open += Time.UnscaledDeltaTime * 2.4f; Redraw(); if (m_Open >= 1f) Show(false); }
        base.Tick();
    }
    protected override void Layout()
    {
        float gone = Mathf.Clamp01(m_Open), h = 1100f; gone = gone * gone * (3f - 2f * gone);
        ulong up = Add(Make(Root, "up", Kind.Stack, new At(0f, MathF.Floor(-h * gone / Px) * Px, 0f, h)) with { Background = Look.Ink });
        if (m_Open <= 0f) { Text(up, "name", "SUNBURN KEYS", 32f, Look.Paper, new At(0f, -24f, 400f, 32f, 0.5f, 0.5f), TextAlign.Center); Tile(up, "sun", new At(0f, 18f, 384f, 4f, 0.5f, 0.5f), Look.Orange); }
    }
}
