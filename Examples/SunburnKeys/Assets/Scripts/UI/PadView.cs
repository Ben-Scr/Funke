using Funke;
using Funke.UI.Widgets;

/// <summary>Draws the sticks and buttons of Pad. They let the town shine through, and what is held lights up.</summary>
public sealed class PadView : PixelView
{
    private int m_Drawn;
    public PadView(UiArt art) : base(art, 2) { }
    public override void Tick()
    {
        bool on = Pad.On && Pad.Keys.Count > 0 && !Pad.Wheel; Show(on); if (!on) { base.Tick(); return; }
        System.HashCode h = new(); foreach (Pad.Key k in Pad.Keys) { h.Add(k); h.Add(Pad.Held(k.Which)); } if (Pad.Origin is { } o) { h.Add((int)(o.X / Px)); h.Add((int)(o.Y / Px)); h.Add((int)(Pad.Stick.X * 20f)); h.Add((int)(Pad.Stick.Y * 20f)); }
        int now = h.ToHashCode(); if (now != m_Drawn) { m_Drawn = now; Redraw(); } base.Tick();
    }
    private static float Even(float v) => System.MathF.Round(v / Px) * Px;

    protected override void Layout()
    {
        // The stick: where the thumb is, or a hint of where it goes.
        const float ring = 168f, knob = 76f; Vector2 mid = Pad.Origin ?? new Vector2(0f, 0f), push = Pad.Stick * Pad.Travel; bool there = Pad.Origin != null;
        At Around(float size, float x, float y) => there ? new At(Even(mid.X + x - size * 0.5f), Even(mid.Y + y - size * 0.5f), size, size) : new At(Even(140f - size * 0.5f), Even(-140f + size * 0.5f), size, size, 0f, 1f);
        Add(Make(Root, "pad/ring", Kind.Stack, Around(ring, 0f, 0f)) with { Background = there ? 0x1b183370u : 0x1b183338u, BorderWidth = Px, BorderColor = there && Pad.Runs ? Look.Orange : 0xfbf3dc60 });
        Add(Make(Root, "pad/knob", Kind.Stack, Around(knob, push.X, -push.Y)) with { Background = there ? 0xfbf3dcb0u : 0xfbf3dc40u, BorderWidth = Px, BorderColor = Look.Ink });
        foreach (Pad.Key k in Pad.Keys)
        {
            if (k.Bare) continue; bool held = Pad.Held(k.Which); string n = "pad/" + k.Which; At a = k.Place;
            ulong b = Add(Make(Root, n, Kind.Stack, a) with { Background = held ? Look.Orange : k.Main ? 0xf59a3ad0 : 0x1b1833a8, BorderWidth = Px, BorderColor = held ? Look.Paper : k.Main ? Look.Paper : 0xfbf3dc80, ShadowColor = 0x0d0b1a70, ShadowY = Px * 2f });
            Text(b, n + "/label", k.Label, 16f, held || k.Main ? Look.Ink : Look.Paper, new At(0f, Even((a.H - 20f) * 0.5f), a.W - Px * 2f, 16f), TextAlign.Center);
        }
    }
}
