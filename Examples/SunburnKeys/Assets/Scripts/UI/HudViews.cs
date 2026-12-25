using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>What a key does here, above the thing it does it to. Only there while it is true.</summary>
public sealed class PromptView : PixelView
{
    private string m_Key = "", m_Label = "";
    private Vector2 m_At;
    private int m_Bar;
    public PromptView(UiArt art) : base(art, 1) { }
    /// <summary>share: how much of it is done, 0 to 1.</summary>
    public void Offer(string key, string label, Vector3 above, float share = 0f)
    {
        if (PixelCamera.Current is not { } view) return;
        Vector2 at = view.ToScreen(above); at = new Vector2(MathF.Round(at.X), MathF.Round(at.Y));
        int bar = (int)(share * (label.Length * 8f + 14f)) * 2; if (m_Key == key && m_Label == label && at == m_At && bar == m_Bar && Shown) return;
        (m_Key, m_Label, m_At, m_Bar) = (key, label, at, bar); Show(true); Redraw();
    }
    public void Hide() => Show(false);

    protected override void Layout()
    {
        float text = m_Label.Length * 16f, w = text + 48f, x = m_At.X * Px - w * 0.5f, y = m_At.Y * Px - 32f;
        ulong p = Plate(Root, "prompt", new At(MathF.Round(x / Px) * Px, y, w, 32f), Look.Panel, Look.Ink);
        if (m_Bar > 0) Tile(p, "prompt/bar", new At(32f, 2f, m_Bar, 24f), Look.Orange);
        Tile(p, "prompt/key", new At(4f, 4f, 22f, 20f), Look.Paper); Tile(p, "prompt/foot", new At(4f, 22f, 22f, 2f), Look.Soft);
        Text(p, "prompt/letter", m_Key, 16f, Look.Ink, new At(8f, 6f, 16f, 16f)); Text(p, "prompt/text", m_Label, 16f, Look.Paper, new At(34f, 7f, text + 8f, 16f));
    }
}

/// <summary>One line at the lower edge that goes away by itself.</summary>
public sealed class NoticeView : PixelView
{
    private string m_Line = "";
    private float m_Left;
    /// <summary>Units that something else takes at the lower edge.</summary>
    public float Lift { get => m_Lift; set { if (value == m_Lift) return; m_Lift = value; if (Shown) Redraw(); } }
    private float m_Lift;
    public NoticeView(UiArt art) : base(art, 2) { }
    public void Say(string line, float seconds = 4f) { m_Line = Pad.Say(line); m_Left = seconds; Show(true); Redraw(); }
    public override void Tick() { if (Shown && (m_Left -= Time.DeltaTime) <= 0f) Show(false); base.Tick(); }
    protected override void Layout() => Text(Root, "notice", m_Line, 16f, Look.Paper, new At(0f, -56f - m_Lift, m_Line.Length * 16f + 8f, 16f, 0.5f, 1f), TextAlign.Center, edge: true);
}
