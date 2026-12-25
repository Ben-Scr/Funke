using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>The stars at the upper edge, and below them what the police look for once they have lost the player. The last star runs empty while nobody sees them.</summary>
public sealed class WantedView : PixelView
{
    private const string k_Edge = "......###......|......###......|.....#####.....|.....#####.....|###############|###############|.#############.|..###########..|...#########...|...#########...|..###########..|..###########..|.######.######.|.####.....####.|.###.......###.",
        k_Fill = "...............|.......#.......|.......#.......|......###......|......###......|.#############.|..###########..|...#########...|....#######....|....#######....|....#######....|...####.####...|...##.....##...|..##.......##..|...............",
        k_Shine = "...............|.......#.......|.......#.......|......##.......|......##.......|.######........|...............|...............|...............|...............|...............|...............|...............|...............|...............";
    private const uint k_Gold = 0xf6c445ff, k_Light = 0xfff0b0ff, k_Dim = 0x4a4378ff;
    private (int Stars, bool Lost, bool On, int Left, string Line, bool Hot) m_Drawn;
    private float m_Pop, m_Hot;
    private int m_Was;
    public WantedView(UiArt art) : base(art, 1) { }

    public override void Tick()
    {
        Wanted? w = Wanted.Current; if (w == null || Screens.Current is { Plain: false }) { Show(false); return; }
        bool lost = w.State == Alert.Lost, hot = w.Stars == 0 && w.Hots.Count > 0 && Player.Current is { } p && w.IsHot(p.Position); m_Hot = Mathf.MoveTowards(m_Hot, hot ? 1f : 0f, Time.UnscaledDeltaTime * 3f); Show(w.Stars > 0 || m_Hot > 0f); if (!Shown) { m_Was = 0; return; }
        if (w.Stars > m_Was) m_Pop = 1f; m_Was = w.Stars; m_Pop = MathF.Max(0f, m_Pop - Time.UnscaledDeltaTime * 3.2f);
        var now = (w.Stars, lost, !lost || Time.RealtimeSinceStartup % 0.7f < 0.42f, lost ? (int)MathF.Ceiling((1f - w.Faded) * 15f) : 15, w.Stars == 0 ? "THIS PLACE IS STILL HOT" : lost ? (Player.Current is { } q && !w.Looks.Fits(q) ? "THEY STILL LOOK FOR: " : "THEY LOOK FOR: ") + w.Looks.Words : "", hot);
        if (now != m_Drawn) { m_Drawn = now; Redraw(); } base.Tick(); if (m_Was > 0) Pose("star" + (m_Was - 1), 0f, MathF.Round(-6f * m_Pop) * Px, 1f);
    }
    protected override void Layout()
    {
        (int stars, bool lost, bool on, int left, string line, _) = m_Drawn; float wide = 6 * 36f - 6f; ulong row = Area(Root, "stars", new At(0f, 16f, wide, 30f, 0.5f));
        for (int i = 0; i < 6 && stars > 0; i++)
        {
            string n = "star" + i; ulong s = Area(row, n, new At(i * 36f, 0f, 30f, 30f)); Picture(s, n + "/edge", new At(0f, 0f, 30f, 30f), MapArt.Glyph(k_Edge, Look.Ink), 0xffffffff); bool has = i < stars, last = i == stars - 1;
            Picture(s, n + "/dim", new At(0f, 0f, 30f, 30f), MapArt.Glyph(k_Fill, k_Dim), has ? 0xffffffff : 0xffffff90); if (!has || !on) continue;
            string fill = k_Fill; if (last && lost && left < 15) { string[] rows = k_Fill.Split('|'); for (int y = 0; y < 15 - left; y++) rows[y] = "..............."; fill = string.Join('|', rows); }
            Picture(s, n + "/gold", new At(0f, 0f, 30f, 30f), MapArt.Glyph(fill, k_Gold), 0xffffffff); if (!last || !lost || left > 13) Picture(s, n + "/shine", new At(0f, 0f, 30f, 30f), MapArt.Glyph(k_Shine, k_Light), 0xffffffff);
        }
        if (line != "") Text(Root, "stars/line", line, 16f, stars == 0 ? Look.Orange : Look.Paper, new At(0f, stars == 0 ? 20f : 54f, 900f, 16f, 0.5f), TextAlign.Center, edge: true);
    }
}

/// <summary>A telephone above everybody who is calling the police, and how far the call is. When it is full, the police know.</summary>
public sealed class WitnessView : PixelView
{
    private const string k_Phone = "##.....|###....|###....|.##....|.###...|..###..|...####|....###|.....#.|.......";
    private readonly System.Collections.Generic.List<(Vector2 At, int Share)> m_Now = new(), m_Drawn = new();
    public WitnessView(UiArt art) : base(art, 0) { }
    public override void Tick()
    {
        m_Now.Clear(); float all = Wanted.Current?.Rules?.CallSeconds ?? 4f;
        if (PixelCamera.Current is { } view) foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c is { Doing: Doing.Call, Saw.Known: false, Body: not null }) { Vector2 at = view.ToScreen(c.Position + new Vector3(0f, 2.5f, 0f)); m_Now.Add((new Vector2(MathF.Round(at.X), MathF.Round(at.Y)), (int)(Mathf.Clamp01(1f - c.Left / all) * 14f))); }
        bool same = m_Now.Count == m_Drawn.Count; for (int i = 0; same && i < m_Now.Count; i++) same = m_Now[i] == m_Drawn[i]; if (!same) { m_Drawn.Clear(); m_Drawn.AddRange(m_Now); Show(m_Drawn.Count > 0); Redraw(); }
        base.Tick();
    }
    protected override void Layout()
    {
        for (int i = 0; i < m_Drawn.Count; i++)
        {
            (Vector2 at, int share) = m_Drawn[i]; string n = "call" + i; float x = at.X * Px - 20f, y = at.Y * Px - 82f; bool soon = share > 9; ulong p = Plate(Root, n, new At(x, y, 40f, 44f), soon && (int)(Time.RealtimeSinceStartup * 8f) % 2 == 0 ? Look.Paper : Look.Red, Look.Ink);
            Picture(p, n + "/phone", new At(13f, 6f, 14f, 20f), MapArt.Glyph(k_Phone, Look.Ink), 0xffffffff); Tile(p, n + "/empty", new At(6f, 30f, 28f, 8f), Look.Ink); if (share > 0) Tile(p, n + "/bar", new At(6f, 32f, share * Px, 4f), 0xf6c445ff);
        }
    }
}

/// <summary>For tests: above everybody of the police what they know and from where.</summary>
public sealed class KnownView : PixelView
{
    private readonly System.Collections.Generic.List<(string Text, Vector2 At, uint Color)> m_Now = new(), m_Drawn = new();
    public KnownView(UiArt art) : base(art, 0) { }
    public override void Tick()
    {
        m_Now.Clear(); if (Mods.ShowKnown && Wanted.Current is { } w && PixelCamera.Current is { } view)
        {
            void Put(Vector3 at, float high, Eyes e, string job) { Vector2 s = view.ToScreen(at + new Vector3(0f, high, 0f)); (string text, uint color) = e.Sees ? ("SEES YOU", Look.Red) : e.Views ? ($"NOTICES {(int)(e.Notice * 100f)}%", Look.Orange) : w.State == Alert.Seen ? ("KNOWS BY RADIO", 0x9fbcf5ffu) : w.Stars > 0 ? ("LOOKS FOR " + w.Looks.Words, Look.Soft) : (job, Look.Soft); m_Now.Add((text, new Vector2(MathF.Round(s.X), MathF.Round(s.Y)), color)); }
            foreach (PoliceCar c in Dispatch.Current?.Cars ?? new()) if (c.Shown && c.Aboard > 0) Put(c.Position, 2.6f, c.Eyes, c.Job.ToString().ToUpperInvariant());
            foreach (Citizen c in TownPeople.Current?.All ?? new()) if (c is { Officer: { } o, Body: not null } && c.Doing != Doing.Dead) Put(c.Position, 2.2f, o.Eyes, "ON DUTY"); if (PoliceHelicopter.Current is { Here: true } h) Put(h.Position, 19f, h.Eyes, "");
        }
        bool same = m_Now.Count == m_Drawn.Count; for (int i = 0; same && i < m_Now.Count; i++) same = m_Now[i] == m_Drawn[i]; if (!same) { m_Drawn.Clear(); m_Drawn.AddRange(m_Now); Show(m_Drawn.Count > 0); Redraw(); }
        base.Tick();
    }
    protected override void Layout() { for (int i = 0; i < m_Drawn.Count; i++) { (string t, Vector2 at, uint c) = m_Drawn[i]; Text(Root, "known" + i, t, 16f, c, new At(at.X * Px - 240f, at.Y * Px - 16f, 480f, 16f), TextAlign.Center, edge: true); } }
}
