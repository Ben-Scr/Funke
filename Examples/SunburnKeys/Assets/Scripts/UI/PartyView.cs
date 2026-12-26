using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>The rooms that are open, and who is in the own one.</summary>
public sealed class PartyView : ScreenView
{
    private const float k_Wide = 640f, k_In = 28f, k_Row = 48f;
    private readonly Action m_Play; private int m_Drawn; private float m_Asked = -9f; private bool m_Title;
    /// <summary>play: leaves the first screen for the game.</summary>
    public PartyView(UiArt art, Action play) : base(art, 9) { m_Play = play; }
    /// <summary>title: it was opened from the first screen.</summary>
    public PartyView From(bool title) { m_Title = title; return this; }
    public override bool Stops => false;
    public override void Show(bool on) { base.Show(on); if (on) { m_Asked = -9f; Focus("back"); } }
    public override void Tick() { if (Shown) { int now = State(); if (now != m_Drawn) { m_Drawn = now; Redraw(); } } base.Tick(); }
    private bool Waits => !Party.On && Time.RealtimeSinceStartup - m_Asked < 8f;
    private int State() { HashCode h = new(); h.Add(PartyLink.Code); h.Add(PartyLink.Problem); h.Add(Waits); h.Add(Party.Name); foreach (PartyLink.OpenRoom r in PartyLink.Rooms) h.Add(r); foreach (Friend f in Party.Friends) { h.Add(f.Name); h.Add(f.Drives); } return h.ToHashCode(); }
    private void Ask(string code, string name) { m_Asked = Time.RealtimeSinceStartup; PartyLink.Join(code, name); Redraw(); }

    protected override void Layout()
    {
        Cover(); ulong p = Plate(Root, "party", new At(0f, 0f, k_Wide, 560f, 0.5f, 0.5f)); float y = 110f, w = k_Wide - k_In * 2f - 4f; string problem = PartyLink.Problem;
        Text(p, "party/title", "PLAY TOGETHER", 32f, Look.Paper, new At(k_In, 24f, w, 32f)); Text(p, "party/line", problem != "" ? "" : Party.On ? "EVERYBODY HERE IS IN YOUR TOWN." : Waits ? "ONE MOMENT..." : "OPEN A ROOM, OR JOIN ONE.", 16f, Look.Soft, new At(k_In, 68f, w, 16f)); Tile(p, "party/rule", new At(k_In, 94f, w, 2f), Look.Line);
        if (problem != "") Text(p, "party/problem", problem, 16f, Look.Orange, new At(k_In, y, w, 120f), wrap: true); else if (Party.On) Inside(p, ref y, w); else Outside(p, ref y, w);
        if (Party.On && m_Title) { Button(p, "back", "PLAY", new At(k_In, -26f, w * 0.5f - 4f, 44f, 0f, 1f), m_Play, Look.Orange); Button(p, "leave", "LEAVE THE ROOM", new At(-k_In, -26f, w * 0.5f - 4f, 44f, 1f, 1f), Party.Leave); }
        else if (Party.On) { Button(p, "back", "BACK", new At(k_In, -26f, w * 0.5f - 4f, 44f, 0f, 1f), Leave, Look.Orange); Button(p, "leave", "LEAVE THE ROOM", new At(-k_In, -26f, w * 0.5f - 4f, 44f, 1f, 1f), Party.Leave); }
        else Button(p, "back", "BACK", new At(k_In, -26f, w, 44f, 0f, 1f), Leave);
    }
    private void Outside(ulong p, ref float y, float w)
    {
        Text(p, "me", "YOU ARE", 16f, Look.Soft, new At(k_In, y + 12f, 130f, 16f)); Text(p, "me/name", Party.Name, 16f, Look.Paper, new At(k_In + 126f, y + 12f, 290f, 16f)); Button(p, "me/other", "OTHER", new At(-k_In, y, 128f, 40f, 1f), () => { Party.Rename(); Redraw(); }); y += 54f;
        if (!Waits) Button(p, "open", "OPEN A ROOM", new At(k_In, y, w, 48f), () => Ask("", Party.Name), Look.Orange); y += 66f;
        if (PartyLink.Rooms.Count == 0) { Text(p, "none", "NO ROOM IS OPEN RIGHT NOW.", 16f, Look.Soft, new At(k_In, y + 8f, w, 16f)); return; }
        for (int i = 0; i < Math.Min(PartyLink.Rooms.Count, 5); i++) { PartyLink.OpenRoom r = PartyLink.Rooms[i]; bool room = r.People < 8 && !Waits; Row(p, "room" + i, r.Name, r.People >= 8 ? "FULL" : r.People == 1 ? "1 PLAYER" : r.People + " PLAYERS", new At(k_In, y, w, k_Row - 6f), () => { if (room) Ask(r.Code, r.Name); }, room); y += k_Row; }
    }
    private void Inside(ulong p, ref float y, float w)
    {
        Text(p, "self", Party.Name, 16f, Look.Paper, new At(k_In + 28f, y + 12f, 380f, 16f)); Tile(p, "self/dot", new At(k_In, y + 12f, 14f, 14f), Look.Paper); Text(p, "self/you", "YOU", 16f, Look.Soft, new At(-k_In, y + 12f, 120f, 16f, 1f), TextAlign.Right); y += k_Row;
        for (int i = 0; i < Party.Friends.Count; i++)
        {
            Friend f = Party.Friends[i]; Tile(p, "dot" + i, new At(k_In, y + 12f, 14f, 14f), f.Color); Text(p, "name" + i, f.Name, 16f, Look.Paper, new At(k_In + 28f, y + 12f, 330f, 16f));
            if (!m_Title) Button(p, "go" + i, "GO THERE", new At(-k_In, y, 160f, 40f, 1f), () => { if (Party.Visit(f)) Screens.Current?.CloseAll(); }); y += k_Row;
        }
        if (Party.Friends.Count == 0) Text(p, "alone", "NOBODY ELSE YET. THE ROOM IS IN THE LIST FOR ALL WHO HAVE THIS PAGE OPEN.", 16f, Look.Soft, new At(k_In, y + 8f, w, 60f), wrap: true);
    }
}

/// <summary>The names above the others, or at the edge of the picture where they are.</summary>
public sealed class NamesView : PixelView
{
    private readonly System.Collections.Generic.List<(string Name, Vector2 At, uint Color, int Bar)> m_Now = new(), m_Drawn = new();
    public NamesView(UiArt art) : base(art, 1) { }
    public override void Tick()
    {
        m_Now.Clear(); if (Party.On && PixelCamera.Current is { } view && Player.Current is { HasControl: true })
        {
            float w = Application.ScreenWidth / (float)view.PixelSize, h = Application.ScreenHeight / (float)view.PixelSize;
            foreach (Friend f in Party.Friends)
            {
                if (f.Now.Inside) continue; Vector2 at = view.ToScreen(f.Position + new Vector3(0f, f.Drives ? 2.9f : 2.3f, 0f)); float half = f.Name.Length * 4f + 6f; bool here = at.X > 0f && at.Y > 0f && at.X < w && at.Y < h;
                m_Now.Add((f.Name, new Vector2(MathF.Round(Mathf.Clamp(at.X, half, w - half)), MathF.Round(Mathf.Clamp(at.Y, 24f, h - 16f))), here ? f.Color : Look.Fade(f.Color, 0.65f), here && f.Now.Health < 0.995f ? (int)(f.Now.Health * 24f) : -1));
            }
        }
        Show(m_Now.Count > 0); if (Shown && !System.Linq.Enumerable.SequenceEqual(m_Now, m_Drawn)) { m_Drawn.Clear(); m_Drawn.AddRange(m_Now); Redraw(); } base.Tick();
    }
    protected override void Layout()
    {
        for (int i = 0; i < m_Drawn.Count; i++)
        {
            (string name, Vector2 at, uint color, int bar) = m_Drawn[i]; float w = name.Length * 16f + 8f; Text(Root, "friend" + i, name, 16f, color, new At(at.X * Px - Mathf.Floor(w / 4f) * Px, at.Y * Px - 24f, w, 16f), TextAlign.Center, edge: true);
            if (bar >= 0) { Tile(Root, "friend/edge" + i, new At(at.X * Px - 26f, at.Y * Px - 4f, 52f, 8f), Look.Ink); if (bar > 0) Tile(Root, "friend/bar" + i, new At(at.X * Px - 24f, at.Y * Px - 2f, bar * Px, 4f), Look.Red); }
        }
    }
}
