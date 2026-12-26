using System;
using System.Collections.Generic;
using Funke;

/// <summary>The dialogue box: who talks, how they look, and what they say, letter by letter. The town stays visible around it.</summary>
public sealed class TalkView : PixelView
{
    private const float Wide = 760f, High = 132f, Top = 24f;
    private const int PerLine = 37;
    private const uint Edge = 0x231f3aff, Cream = 0xfbf3dcff, Shade = 0xe6d8b4ff, Pink = 0xe8628eff;
    private readonly List<string> m_Lines = new();
    private TalkLine? m_Line; private int m_Letters = -1; private bool m_Bob, m_Up;
    public TalkView(UiArt art) : base(art, 3) { }
    /// <summary>Room that the box takes at the lower edge.</summary>
    public float Room => Shown && !Pad.On ? High + Top + 28f : 0f;

    public override void Tick()
    {
        Talks? t = Talks.Current; TalkLine? line = t is { Folded: false } ? t.Line : null;
        if (line == null) { m_Line = null; Show(false); base.Tick(); return; }
        if (line != m_Line) { m_Line = line; m_Letters = -1; Split(line.Said); }
        bool bob = Time.ElapsedTime % 0.8f < 0.4f, up = t!.Letters >= line.Said.Length && line.Wait == TalkWait.Nothing;
        if (t.Letters != m_Letters || bob != m_Bob || up != m_Up) { m_Letters = t.Letters; m_Bob = bob; m_Up = up; Show(true); Redraw(); }
        base.Tick();
    }
    /// <summary>Lines are made before the letters appear, so no word jumps.</summary>
    private void Split(string text)
    {
        m_Lines.Clear(); string line = "";
        foreach (string word in text.Split(' ')) { if (line.Length + word.Length + 1 > PerLine) { m_Lines.Add(line); line = ""; } line += line == "" ? word : " " + word; }
        m_Lines.Add(line);
    }

    protected override void Layout()
    {
        if (m_Line == null || Talks.Current?.Now?.Speaker is not { } who) return;
        // A widget cuts off what sticks out of it: the frame around the box has room for the tab, the portrait and the shadow.
        ulong all = Area(Root, "talk/all", Pad.On ? new At(0f, 84f, Wide + 8f, High + Top + 8f, 0.5f) : new At(0f, -20f, Wide + 8f, High + Top + 8f, 0.5f, 1f)), box = Plate(all, "talk", new At(4f, Top, Wide, High), Cream, Edge); Tile(box, "talk/shade", new At(2f, High - 12f, Wide - 8f, 6f), Shade);
        // The portrait stands a little out of the box.
        ulong face = Tile(all, "talk/frame", new At(16f, Top - 14f, 132f, 132f), Edge); Tile(face, "talk/inner", new At(4f, 4f, 124f, 124f), Cream); Picture(face, "talk/face", new At(10f, 10f, 112f, 112f), who.Face(m_Line.Mood));
        // The name on its tab, with a striped edge.
        float w = who.Name.Length * 16f + 28f; ulong tab = Tile(all, "talk/tab", new At(160f, 0f, w + 40f, 32f), Edge); Tile(tab, "talk/tabin", new At(4f, 4f, w - 4f, 26f), Cream); Text(tab, "talk/name", who.Name, 16f, Edge, new At(14f, 9f, w, 16f));
        for (int i = 0; i < 4; i++) Tile(tab, "talk/stripe" + i, new At(w + 4f + i * 8f, 4f, 4f, 24f), i % 2 == 0 ? Pink : Look.Orange);
        int left = m_Letters; float y = 26f;
        for (int i = 0; i < m_Lines.Count && left > 0; i++) { string s = m_Lines[i]; Text(box, "talk/line" + i, left < s.Length ? s[..left] : s, 16f, Edge, new At(160f, y, PerLine * 16f, 16f)); left -= s.Length + 1; y += 28f; }
        if (m_Up) Picture(box, "talk/next", new At(Wide - 36f, High - 34f + (m_Bob ? 2f : 0f), 18f, 14f), Art.Next);
    }
}

/// <summary>A pink arrow above the place to go to; at the edge of the picture when it is further away.</summary>
public sealed class GoalView : PixelView
{
    private Vector2 m_At; private int m_Way = -1;
    public GoalView(UiArt art) : base(art, 1) { }
    public override void Tick()
    {
        if (Waypoint.At is not { } goal || PixelCamera.Current is not { } view || Player.Current is not { HasControl: true } p) { m_Way = -1; Show(false); base.Tick(); return; }
        float w = Application.ScreenWidth / (float)view.PixelSize, h = Application.ScreenHeight / (float)view.PixelSize; Vector2 at = view.ToScreen(goal), me = view.ToScreen(p.Position), d = at - me; int way = 6;
        if (at.X < 24f || at.Y < 40f || at.X > w - 24f || at.Y > h - 24f)
        {
            float share = 1f; if (d.X != 0f) share = MathF.Min(share, d.X > 0f ? (w - 24f - me.X) / d.X : (24f - me.X) / d.X); if (d.Y != 0f) share = MathF.Min(share, d.Y > 0f ? (h - 100f - me.Y) / d.Y : (24f - me.Y) / d.Y);
            at = me + d * Mathf.Clamp01(share); way = ((int)MathF.Round(MathF.Atan2(-d.Y, d.X) / (MathF.PI / 4f)) + 8) % 8;
        }
        else at.Y -= 26f + (Time.ElapsedTime % 0.9f < 0.45f ? 3f : 0f);
        at = new Vector2(MathF.Round(at.X), MathF.Round(at.Y)); if (at != m_At || way != m_Way) { m_At = at; m_Way = way; Show(true); Redraw(); }
        base.Tick();
    }
    protected override void Layout() { if (m_Way >= 0 && m_Way < Art.Arrows.Count) Picture(Root, "goal", new At((m_At.X - 11f) * Px, (m_At.Y - 11f) * Px, 46f, 46f), Art.Arrows[m_Way]); }
}
