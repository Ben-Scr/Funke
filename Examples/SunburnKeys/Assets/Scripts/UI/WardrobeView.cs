using System;
using System.Collections.Generic;
using System.Linq;
using Funke;

/// <summary>Trying on clothes: part by part, each in any colour, on a figure that turns. One pays for what is different at the end.</summary>
public sealed class WardrobeView : ScreenView
{
    private const float k_Wide = 900f, k_Tall = 560f, k_X = 296f;
    private static readonly string[] s_Parts = { "HEAD", "TOP", "LEGS", "FEET" };
    private readonly Player m_Player;
    private readonly List<Mesh>[] m_Models = { new(), new(), new(), new() };
    private readonly List<Color>[] m_Colors = { new(), new(), new(), new() };
    private readonly List<Color> m_Hats = new(), m_Second = new();
    private readonly HashSet<Mesh> m_Hat = new();
    private ShopData? m_Shop; private Clothes m_Now, m_Was; private int m_Part = 1; private string m_Line = "";
    public WardrobeView(UiArt art, Player player) : base(art, 5) { m_Player = player; }

    public void Enter(ShopData shop)
    {
        m_Shop = shop; m_Line = shop.Hello; if (m_Player.Person?.Entity.GetComponent<Outfit>() is not { } o) return; m_Was = m_Now = o.Now;
        foreach (List<Mesh> l in m_Models) l.Clear(); foreach (List<Color> l in m_Colors) l.Clear(); m_Hats.Clear(); m_Second.Clear(); m_Hat.Clear();
        foreach (WardrobeData w in shop.Wardrobes)
        {
            Join(m_Models[0], w.Heads); Join(m_Models[0], w.Hats); m_Hat.UnionWith(w.Hats); Join(m_Models[1], w.Tops); Join(m_Models[2], w.Legs); Join(m_Models[3], w.Feet);
            Join(m_Colors[0], w.Hairs); Join(m_Hats, w.HatColors); Join(m_Colors[1], w.TopColors); Join(m_Colors[2], w.LegsColors); Join(m_Colors[3], w.FeetColors); Join(m_Second, w.Seconds);
        }
    }
    private static void Join<T>(List<T> to, List<T> more) { foreach (T t in more) if (!to.Contains(t)) to.Add(t); }
    public override void Show(bool on) { if (on) ChangingRoom.Current?.Open(m_Now); else ChangingRoom.Current?.Close(); base.Show(on); if (on) Focus("part1"); }

    private (Mesh? Model, Color Color) Part(in Clothes c, int i) => i switch { 0 => (c.Head, c.HeadColor), 1 => (c.Top, c.TopColor), 2 => (c.Legs, c.LegsColor), _ => (c.Feet, c.FeetColor) };
    private void Put(Mesh? m, Color k) { switch (m_Part) { case 0: m_Now.Head = m; m_Now.HeadColor = k; break; case 1: m_Now.Top = m; m_Now.TopColor = k; break; case 2: m_Now.Legs = m; m_Now.LegsColor = k; break; default: m_Now.Feet = m; m_Now.FeetColor = k; break; } Try(); }
    private void Try() { ChangingRoom.Current?.Open(m_Now); Redraw(); }
    private int Price(int i) { var (m, k) = Part(m_Now, i); var (n, l) = Part(m_Was, i); bool second = i == 1 && m_Now.TopSecond != m_Was.TopSecond; return m_Shop == null || m == n && k == l && !second ? 0 : m == n ? m_Shop.ColorPrice : i switch { 0 => m_Shop.HeadPrice, 1 => m_Shop.TopPrice, 2 => m_Shop.LegsPrice, _ => m_Shop.FeetPrice }; }
    private void Step(int by)
    {
        List<Mesh> all = m_Models[m_Part]; if (all.Count == 0) return; var (m, k) = Part(m_Now, m_Part); int i = m == null ? 0 : all.IndexOf(m); i = (Math.Max(i, 0) + by + all.Count) % all.Count; Mesh to = all[i];
        // Hair and hats have colours of their own.
        if (m_Part == 0 && m_Hat.Contains(to) != (m != null && m_Hat.Contains(m))) { if (m_Hat.Contains(to)) { m_Now.Second = k; k = m_Hats.Count > 0 ? m_Hats[0] : k; } else k = m_Now.Second; } Put(to, k);
    }
    private void Buy(int price)
    {
        if (price == 0) return; if (Wallet.Current?.Pay(price) != true) { m_Line = "NICE, BUT NOT FOR FREE."; Redraw(); return; }
        m_Player.Person?.Entity.GetComponent<Outfit>()?.Wear(m_Now); m_Was = m_Now; m_Line = "THAT'S YOU! REALLY."; Redraw();
    }

    protected override void Layout()
    {
        if (m_Shop is not { } shop) return; Cover(); ulong p = Plate(Root, "shop", new At(0f, 0f, k_Wide, k_Tall, 0.5f, 0.5f)); Head(p, shop.Title, m_Line, k_Wide);
        ulong glass = Tile(p, "glass", new At(28f, 112f, 244f, 384f), Look.Line); Picture(glass, "glass/doll", new At(2f, 2f, 240f, 380f), ChangingRoom.Current?.Picture, 0xffffffff);
        float w = Even((k_Wide - k_X - 32f - 24f) / 4f); for (int i = 0; i < 4; i++) { int k = i; Button(p, "part" + i, s_Parts[i], new At(k_X + i * (w + 8f), 112f, w, 40f), () => { m_Part = k; Redraw(); }, i == m_Part ? Look.Teal : Look.Button); }
        var (model, color) = Part(m_Now, m_Part); List<Mesh> all = m_Models[m_Part]; int now = model == null ? -1 : all.IndexOf(model); float y = 174f;
        Text(p, "style", "STYLE", 16f, Look.Soft, new At(k_X, y + 10f, 100f, 16f)); Button(p, "less", "<", new At(k_X + 120f, y, 48f, 36f), () => Step(-1)); Text(p, "which", $"{now + 1} OF {all.Count}", 16f, Look.Paper, new At(k_X + 176f, y + 10f, 160f, 16f), Funke.UI.Widgets.TextAlign.Center); Button(p, "more", ">", new At(k_X + 344f, y, 48f, 36f), () => Step(1)); y += 54f;
        bool hat = m_Part == 0 && model != null && m_Hat.Contains(model); y = Swatches(p, "color", "COLOR", hat ? m_Hats : m_Colors[m_Part], color, c => Put(model, c), y);
        if (m_Part == 1) Swatches(p, "second", "PRINT", m_Second, m_Now.TopSecond, c => { m_Now.TopSecond = c; Try(); }, y); else if (hat) Swatches(p, "second", "HAIR", m_Colors[0], m_Now.Second, c => { m_Now.Second = c; Try(); }, y);
        int price = Enumerable.Range(0, 4).Sum(Price); bool able = price > 0 && Wallet.Current?.Cash >= price;
        Button(p, "buy", price == 0 ? "NOTHING NEW" : $"BUY FOR {MoneyView.Of(price)}", new At(k_X, -26f, 380f, 40f, 0f, 1f), () => Buy(price), able ? Look.Orange : Look.Button); Button(p, "back", "LEAVE", new At(k_X + 388f, -26f, k_Wide - k_X - 388f - 32f, 40f, 0f, 1f), Leave);
    }
    private float Swatches(ulong p, string name, string label, List<Color> of, Color now, Action<Color> go, float y)
    {
        const int across = 9; Text(p, name, label, 16f, Look.Soft, new At(k_X, y + 10f, 100f, 16f));
        for (int i = 0; i < of.Count; i++) { Color c = of[i]; bool on = Tint.Pack(c) == Tint.Pack(now); float x = k_X + 120f + i % across * 48f, at = y + i / across * 46f; Tile(p, name + "/edge" + i, new At(x, at, 40f, 38f), on ? Look.Paper : Look.Ink); Button(p, name + i, "", new At(x + 4f, at + 4f, 32f, 30f), () => go(c), (uint)Tint.Pack(c) << 8 | 255u); }
        return y + ((of.Count + across - 1) / across) * 46f + 14f;
    }
}
