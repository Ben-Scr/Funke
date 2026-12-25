using System;
using System.Collections.Generic;
using Funke;

/// <summary>What people call out, in small bubbles above them.</summary>
public sealed class ShoutView : PixelView
{
    private readonly List<(string Text, Vector2 At)> m_Now = new(), m_Drawn = new();
    public ShoutView(UiArt art) : base(art, 0) { }
    public override void Tick()
    {
        m_Now.Clear(); float dt = Time.DeltaTime;
        for (int i = Speech.All.Count - 1; i >= 0; i--)
        {
            Speech.Line l = Speech.All[i]; if ((l.Left -= dt) <= 0f || !l.Who.IsEnabled || l.Who.Transform3D is not { } t || PixelCamera.Current is not { } view) { Speech.All.RemoveAt(i); continue; }
            Vector2 at = view.ToScreen(t.Position + new Vector3(0f, 2.5f, 0f)); m_Now.Add((l.Text, new Vector2(MathF.Round(at.X), MathF.Round(at.Y))));
        }
        bool same = m_Now.Count == m_Drawn.Count; for (int i = 0; same && i < m_Now.Count; i++) same = m_Now[i] == m_Drawn[i];
        if (!same) { m_Drawn.Clear(); m_Drawn.AddRange(m_Now); Show(m_Drawn.Count > 0); Redraw(); }
        base.Tick();
    }
    protected override void Layout()
    {
        for (int i = 0; i < m_Drawn.Count; i++)
        {
            (string text, Vector2 at) = m_Drawn[i]; float w = text.Length * 16f + 14f, x = MathF.Round(at.X - w * 0.25f) * Px, y = at.Y * Px - 34f; string n = "shout" + i;
            ulong p = Plate(Root, n, new At(x, y, w, 28f), Look.Paper, Look.Ink); Text(p, n + "/text", text, 16f, Look.Ink, new At(6f, 6f, w, 16f));
            Tile(Root, n + "/tail", new At(at.X * Px - 4f, y + 26f, 8f, 4f), Look.Ink); Tile(Root, n + "/tip", new At(at.X * Px - 2f, y + 24f, 4f, 4f), Look.Paper); Tile(Root, n + "/end", new At(at.X * Px - 2f, y + 30f, 4f, 4f), Look.Ink);
        }
    }
}
