using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>Health and the weapon in the hand, right on the picture. Both fade out when nothing about them changes.</summary>
public sealed class ArmsView : PixelView
{
    private const float k_Bar = 128f;
    private readonly Player m_Player;
    private (int Health, int Vest, WeaponData? Weapon, int Loaded, int Spare, bool Loads, bool Flash) m_Drawn;
    private float m_HealthLeft = 4f, m_WeaponLeft, m_Flash, m_Hurt, m_HealthFade = 1f, m_WeaponFade;
    private float m_Was = -1f;
    public ArmsView(UiArt art, Player player) : base(art, 1) { m_Player = player; if (player.Health is { } h) h.Hit += Hurt; if (player.Arms is { } a) a.Changed += Wake; }
    public void Release() { if (m_Player.Health is { } h) h.Hit -= Hurt; if (m_Player.Arms is { } a) a.Changed -= Wake; }
    private void Hurt(PersonHealth h, Hurt how) { m_Hurt = 0.35f; m_Flash = 0.5f; CameraFollow.Current?.Bump(0.5f); }
    private void Wake() => m_WeaponLeft = 4f;

    public override void Tick()
    {
        if (m_Player is not { Health: { } h, Arms: { } arms }) return; if (Screens.Current is { Plain: false }) { Show(false); return; }
        float dt = Time.UnscaledDeltaTime; if (h.Now + h.Vest != m_Was) { m_Was = h.Now + h.Vest; m_HealthLeft = 5f; } if (h.Share < 0.5f) m_HealthLeft = 1f; if (PlayerArms.Current is { Aims: true }) m_WeaponLeft = 2.5f;
        m_HealthLeft -= dt; m_WeaponLeft -= dt; m_Flash -= dt; m_Hurt -= dt; bool talks = m_Player.HasControl || h.Dead;
        m_HealthFade = Mathf.MoveTowards(m_HealthFade, talks && m_HealthLeft > 0f ? 1f : 0f, dt * 5f); m_WeaponFade = Mathf.MoveTowards(m_WeaponFade, talks && m_WeaponLeft > 0f ? 1f : 0f, dt * 5f);
        Show(m_HealthFade > 0f || m_WeaponFade > 0f || m_Hurt > -0.1f); if (!Shown) return;
        var now = ((int)(h.Share * (k_Bar / Px) + 0.999f), (int)(h.Vest / 100f * (k_Bar / Px) + 0.999f), arms.Now, arms.Held?.Loaded ?? 0, arms.Held?.Spare ?? 0, arms.Reloading > 0f, m_Flash > 0f && (int)(m_Flash * 12f) % 2 == 0); if (now != m_Drawn) { m_Drawn = now; Redraw(); }
        base.Tick(); Pose("health", 0f, 0f, m_HealthFade); Pose("weapon", 0f, 0f, m_WeaponFade); Pose("hurt", 0f, 0f, Mathf.Clamp01(m_Hurt / 0.35f));
    }

    protected override void Layout()
    {
        ulong hurt = Area(Root, "hurt", new At(0f, 0f, 0f, 0f)); const uint red = 0xe0504a90;
        Add(Make(hurt, "hurt/top", Kind.Stack, new At(0f, 0f, 0f, 10f)) with { Background = red }); Add(Make(hurt, "hurt/bottom", Kind.Stack, new At(0f, 0f, 0f, 10f, 0f, 1f)) with { Background = red }); Add(Make(hurt, "hurt/left", Kind.Stack, new At(0f, 0f, 10f, 0f)) with { Background = red }); Add(Make(hurt, "hurt/right", Kind.Stack, new At(0f, 0f, 10f, 0f, 1f)) with { Background = red });
        ulong p = Area(Root, "health", new At(20f, 18f, 200f, 28f)); Picture(p, "health/heart", new At(0f, 0f, 26f, 24f), Art.Heart, m_Drawn.Flash ? Look.Paper : 0xffffffff);
        Tile(p, "health/edge", new At(30f, 4f, k_Bar + 8f, 16f), Look.Ink); Tile(p, "health/empty", new At(32f, 6f, k_Bar + 4f, 12f), 0x5b2c46ff);
        if (m_Drawn.Health > 0) { Tile(p, "health/bar", new At(34f, 8f, m_Drawn.Health * Px, 8f), m_Drawn.Flash ? Look.Paper : Look.Red); Tile(p, "health/shine", new At(34f, 8f, m_Drawn.Health * Px, 2f), 0xffb3a6ff); }
        if (m_Drawn.Vest > 0) { Tile(p, "health/vestedge", new At(30f, 20f, k_Bar + 8f, 8f), Look.Ink); Tile(p, "health/vest", new At(34f, 22f, m_Drawn.Vest * Px, 4f), 0x8fb8e8ff); }
        ulong w = Area(Root, "weapon", new At(20f, 50f, 320f, 52f)); WeaponData? held = m_Drawn.Weapon ?? Armoury.Fists; if (held == null) return;
        Picture(w, "weapon/icon", new At(-2f, 0f, 92f, 48f), held.Icon); if (held.Kind != WeaponKind.Gun) return;
        string rounds = m_Drawn.Loads ? "..." : m_Drawn.Loaded.ToString(); Text(w, "weapon/loaded", rounds, 16f, m_Drawn.Loaded == 0 ? Look.Red : Look.Paper, new At(98f, 16f, 60f, 16f), edge: true);
        Text(w, "weapon/spare", m_Player.Arms!.Endless ? "/ALL" : "/" + m_Drawn.Spare, 16f, Look.Soft, new At(98f + rounds.Length * 16f, 16f, 100f, 16f), edge: true);
    }
}

/// <summary>All weapons in a ring while the key is held. The mouse or the stick points at one.</summary>
public sealed class WheelView : PixelView
{
    private const float k_W = 124f, k_H = 72f;
    private readonly Player m_Player;
    private int m_Choice = -1;
    public WheelView(UiArt art, Player player) : base(art, 4) { m_Player = player; }
    public override void Tick() { bool on = PlayerArms.Current is { WheelOpen: true }; if (on != Shown) { m_Choice = -1; Show(on); } if (on && PlayerArms.Current!.Choice != m_Choice) { m_Choice = PlayerArms.Current.Choice; Redraw(); } base.Tick(); }
    protected override void Layout()
    {
        if (Armoury.Current is not { } all || m_Player.Arms is not { } arms) return;
        Add(Make(Root, "wheel/cover", Kind.Stack, new At(0f, 0f, 0f, 0f)) with { Background = 0x100e2098 }); int n = all.Weapons.Count;
        for (int i = 0; i < n; i++)
        {
            WeaponData w = all.Weapons[i]; float a = i * MathF.Tau / n; bool has = i == 0 || arms.All.Exists(o => o.Data == w), chosen = i == m_Choice; string k = "wheel/" + i;
            ulong card = Plate(Root, k, new At(Even(MathF.Sin(a) * 270f), Even(MathF.Cos(a) * -190f), k_W, k_H, 0.5f, 0.5f), chosen && has ? Look.Orange : has ? Look.Panel : 0x1b1833b0, chosen ? Look.Paper : has ? Look.Line : 0x37316bff);
            Picture(card, k + "/icon", new At(14f, 6f, 92f, 48f), w.Icon, has ? 0xffffffff : 0x0d0b1aff); Text(card, k + "/key", (i + 1).ToString(), 16f, chosen && has ? Look.Ink : Look.Soft, new At(6f, 48f, 16f, 16f));
        }
        if (m_Choice < 0 || m_Choice >= n) return;
        WeaponData c = all.Weapons[m_Choice]; bool own = m_Choice == 0 || arms.All.Exists(o => o.Data == c); Text(Root, "wheel/name", c.Title.ToUpperInvariant(), 32f, own ? Look.Paper : Look.Soft, new At(0f, -14f, 420f, 32f, 0.5f, 0.5f), TextAlign.Center, edge: true);
        string more = !own ? "NOT FOUND YET" : arms.All.Find(o => o.Data == c) is { Data.Kind: WeaponKind.Gun } g ? $"{g.Loaded}/{g.Spare}" : ""; if (more != "") Text(Root, "wheel/more", more, 16f, Look.Orange, new At(0f, 22f, 320f, 16f, 0.5f, 0.5f), TextAlign.Center, edge: true);
    }
    private static float Even(float v) => MathF.Round(v / Px) * Px;
}

/// <summary>The crosshair for the stick. With the mouse the cursor itself is one.</summary>
public sealed class AimView : PixelView
{
    private Vector2 m_At;
    public AimView(UiArt art) : base(art, 1) { }
    public override void Tick()
    {
        bool on = PlayerArms.Current is { Aims: true, ByStick: true, WheelOpen: false }; Show(on); if (!on || PixelCamera.Current is not { } view) return;
        Vector2 at = view.ToScreen(PlayerArms.Current!.Target); at = new Vector2(MathF.Round(at.X), MathF.Round(at.Y)); if (at != m_At) { m_At = at; Redraw(); } base.Tick();
    }
    protected override void Layout() => Picture(Root, "aim", new At(m_At.X * Px - 14f, m_At.Y * Px - 14f, 30f, 30f), Art.Aim, 0xffffffff);
}

/// <summary>Two or three big words for a big moment, and the dark in between.</summary>
public sealed class FateView : PixelView
{
    private float m_Dark = -1f;
    private bool m_Word;
    public FateView(UiArt art) : base(art, 7) { }
    public override void Tick()
    {
        float dark = MathF.Max(PlayerFate.Current?.Dark ?? 0f, Rest.Current?.Dark ?? 0f); bool word = PlayerFate.Current is { Out: true }; Show(word || dark > 0f); if (!Shown) return;
        if (dark != m_Dark || word != m_Word) { m_Dark = dark; m_Word = word; Redraw(); } base.Tick();
    }
    protected override void Layout()
    {
        Add(Make(Root, "fate/cover", Kind.Stack, new At(0f, 0f, 0f, 0f)) with { Background = 0x1b183300 | (uint)(Mathf.Clamp01(0.35f * (m_Word ? 1f : 0f) + m_Dark) * 255f) });
        if (!m_Word) return; Text(Root, "fate/word", PlayerFate.Current is { Arrested: true } ? "LOCKED UP" : "KNOCKED OUT", 64f, PlayerFate.Current is { Arrested: true } ? 0x7fa6f0ff : Look.Orange, new At(0f, -30f, 760f, 64f, 0.5f, 0.5f), TextAlign.Center, edge: true);
        if (m_Dark < 1f || PlayerFate.Current is not { } f) return; string line = f.Arrested ? (f.Bill > 0 ? $"THEY KEPT {MoneyView.Of(f.Bill)}" : "THEY LET YOU GO") + (Evidence.Kept.Count > 0 ? " AND YOUR WEAPONS." : ".") : f.Bill > 0 ? $"YOU WAKE UP AT THE CLINIC. IT TOOK {MoneyView.Of(f.Bill)}." : "YOU WAKE UP AT THE CLINIC.";
        Text(Root, "fate/more", line, 16f, Look.Paper, new At(0f, 34f, 700f, 16f, 0.5f, 0.5f), TextAlign.Center);
    }
}
