using System;
using System.Collections.Generic;
using Funke;

/// <summary>Choosing a new colour in the spray booth. The car shows it at once; it only stays when it is paid for.</summary>
public sealed class SprayView : ScreenView
{
    private static readonly uint[] s_Paints = { 0xf3eee0, 0xb9b6c2, 0x6b6880, 0x2f2c48, 0xe8553f, 0xb23a48, 0x7c2d4f, 0xf08a3c, 0xedb53d, 0xf4e08a, 0x9ccf6a, 0x4e9a52, 0x2f6b57, 0x2f9c97, 0x7fd0d8, 0x5d9ae0, 0x3f74c4, 0x33418f, 0x7a5a8c, 0xc58ad8, 0xe58f9b, 0xf2b8b0, 0x8f5a3c, 0xc9a26b, 0xc96f25 };
    private SprayBooth? m_Booth; private CarBody? m_Car; private Color m_Was, m_Now; private bool m_Paid; private string m_Line = "";
    public SprayView(UiArt art) : base(art, 5) { }
    public void Enter(SprayBooth booth, CarBody car) { m_Booth = booth; m_Car = car; m_Was = m_Now = car.Entity.GetComponent<CarLook>()?.Body?.Color ?? Color.White; m_Paid = false; m_Line = "NEW COLOR, NEW CAR."; }
    public override void Show(bool on) { if (!on && Shown && !m_Paid) Paint(m_Was); base.Show(on); if (on) Focus("paint0"); }
    private void Paint(Color c) { if (m_Car?.Entity.GetComponent<CarLook>() is { Body: { } r }) r.Color = c; }
    private void Pay() { if (m_Booth == null || m_Car == null) return; if (!m_Booth.Spray(m_Car, m_Now)) { m_Line = "NO CASH, NO COLOR."; Redraw(); return; } m_Paid = true; Leave(); }

    protected override void Layout()
    {
        const float wide = 408f; int cash = Wallet.Current?.Cash ?? 0, price = m_Booth?.Price ?? 0; ulong p = Plate(Root, "spray", new At(-40f, 0f, wide, 560f, 1f, 0.5f));
        Text(p, "spray/title", "RESPRAY", 32f, Look.Paper, new At(28f, 24f, 240f, 32f)); Text(p, "spray/cash", MoneyView.Of(cash), 16f, Green, new At(-28f, 32f, 130f, 16f, 1f), Funke.UI.Widgets.TextAlign.Right); Text(p, "spray/line", m_Line, 16f, Look.Soft, new At(28f, 68f, 350f, 16f)); Tile(p, "spray/rule", new At(28f, 94f, wide - 60f, 2f), Look.Line);
        for (int i = 0; i < s_Paints.Length; i++) { Color c = SaveGame.Colour((int)s_Paints[i]); float x = 28f + i % 5 * 70f, y = 112f + i / 5 * 58f; Tile(p, "edge" + i, new At(x, y, 62f, 50f), Tint.Pack(c) == Tint.Pack(m_Now) ? Look.Paper : Look.Ink); Button(p, "paint" + i, "", new At(x + 4f, y + 4f, 54f, 42f), () => { m_Now = c; Paint(c); Redraw(); }, s_Paints[i] << 8 | 255u); }
        Text(p, "spray/more", "ALL DENTS REPAIRED", 16f, Look.Soft, new At(28f, 412f, 350f, 16f)); Button(p, "pay", $"SPRAY FOR {MoneyView.Of(price)}", new At(28f, 440f, wide - 60f, 40f), Pay, cash >= price ? Look.Orange : Look.Button); Button(p, "back", "LEAVE", new At(28f, 492f, wide - 60f, 40f), Leave);
    }
}
