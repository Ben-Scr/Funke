using System;
using System.Globalization;
using Funke;
using Funke.UI.Widgets;

/// <summary>The cash, in green at the top right. It comes when it changes or when there is something to pay for.</summary>
public sealed class MoneyView : PixelView
{
    private float m_Left, m_Fade; private int m_Shown = -1, m_Step; private float m_StepLeft;
    public MoneyView(UiArt art) : base(art, 2) { if (Wallet.Current is { } w) w.Changed += Changed; }
    public void Release() { if (Wallet.Current is { } w) w.Changed -= Changed; }
    public static string Of(int amount) => (amount < 0 ? "-$" : "$") + Math.Abs(amount).ToString("N0", CultureInfo.InvariantCulture);
    private void Changed(int by) { m_Left = 5f; if (by != 0) { m_Step = m_StepLeft > 0f ? m_Step + by : by; m_StepLeft = 2.4f; } }
    /// <summary>needed: something here costs money.</summary>
    public void Tick(bool needed, bool hidden)
    {
        if (Wallet.Current is not { } w) return; float dt = Time.UnscaledDeltaTime; if (needed) m_Left = 1.2f; m_Left -= dt; bool had = m_StepLeft > 0f; m_StepLeft -= dt;
        m_Fade = Mathf.MoveTowards(m_Fade, m_Left > 0f && !hidden ? 1f : 0f, dt * 5f); Show(m_Fade > 0f); if (!Shown) { base.Tick(); return; }
        // Counts up and down instead of jumping.
        int now = m_Shown < 0 ? w.Cash : m_Shown + Math.Clamp(w.Cash - m_Shown, -Math.Max(1, Math.Abs(w.Cash - m_Shown) / 6), Math.Max(1, Math.Abs(w.Cash - m_Shown) / 6)); if (now != m_Shown || had != m_StepLeft > 0f) { m_Shown = now; Redraw(); }
        base.Tick(); Pose("cash", 0f, 0f, m_Fade);
    }
    protected override void Layout()
    {
        ulong p = Area(Root, "cash", new At(Pad.On ? -214f : -20f, 16f, 420f, 64f, 1f)); Text(p, "cash/now", Of(Math.Max(0, m_Shown)), 32f, 0x7fd87aff, new At(0f, 0f, 420f, 32f), TextAlign.Right, edge: true);
        if (m_StepLeft > 0f) Text(p, "cash/step", (m_Step > 0 ? "+" : "") + Of(m_Step), 16f, m_Step > 0 ? 0xb8f0a8ff : Look.Red, new At(0f, 40f, 420f, 16f), TextAlign.Right, edge: true);
    }
}
