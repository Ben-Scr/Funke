using System;
using Funke;
using Funke.UI.Widgets;

/// <summary>The first screen, in front of the town.</summary>
public sealed class TitleView : ScreenView
{
    private readonly Action<bool> m_Play; private bool m_Sure; private SaveFile? m_Saved;
    /// <summary>play: true goes on with the saved game, false begins a new one.</summary>
    public TitleView(UiArt art, Action<bool> play) : base(art, 8) { m_Play = play; }
    public override bool Stops => false;
    public override bool Back() { if (m_Sure) { m_Sure = false; Redraw(); Focus("new"); } return true; }
    public override void Show(bool on) { if (on) { m_Saved = SaveGame.Current?.Read(); m_Sure = false; } base.Show(on); if (on) Focus(m_Saved != null ? "go" : "new"); }

    protected override void Layout()
    {
        ulong band = Add(Make(Root, "title/band", Kind.Stack, new At(0f, 0f, 560f, 0f)) with { Background = 0x1b1833ee, Options = Options.BlockPointer }); Tile(band, "title/edge", new At(0f, 0f, 4f, 0f, 1f), Look.Orange); Picture(band, "title/sun", new At(56f, 96f, 448f, 96f), Sun(), 0xffffffff);
        Text(band, "title/one", "SUNBURN", 64f, Look.Paper, new At(56f, 206f, 460f, 64f)); Text(band, "title/two", "KEYS", 64f, Look.Orange, new At(56f, 282f, 460f, 64f)); float y = 400f;
        void Way(string name, string label, Action go, uint color = Look.Button) { Button(band, name, label, new At(56f, y, 440f, 44f), go, color); y += 58f; }
        if (m_Sure) { Text(band, "title/sure", "THE SAVED GAME WILL BE GONE.", 16f, Look.Soft, new At(56f, y, 460f, 16f)); y += 34f; Way("yes", "START OVER", () => m_Play(false)); Way("no", "KEEP IT", () => Back(), Look.Orange); return; }
        if (m_Saved is { } f) { Way("go", "CONTINUE", () => m_Play(true), Look.Orange); Text(band, "title/save", $"{f.Place}, {MoneyView.Of(f.Cash)}, {Span(f.Played)}", 16f, Look.Soft, new At(56f, y - 2f, 460f, 16f)); y += 34f; }
        Way("new", "NEW GAME", () => { if (m_Saved == null) m_Play(false); else { m_Sure = true; Redraw(); Focus("no"); } }, m_Saved == null ? Look.Orange : Look.Button); Way("party", "PLAY TOGETHER", () => Screens.Current?.ShowParty()); Way("options", "OPTIONS", () => Screens.Current?.ShowOptions()); Way("quit", "QUIT", Application.Quit);
    }
    private static string Span(float s) => s < 3600f ? $"{(int)(s / 60f)} MIN" : $"{(int)(s / 3600f)} H {(int)(s / 60f) % 60} MIN";
    /// <summary>Half a sun that goes down behind stripes.</summary>
    private static Texture? Sun()
    {
        string dots = ""; for (int y = 0; y < 24; y++) { if (y > 0) dots += "|"; float half = MathF.Sqrt(MathF.Max(0f, 23.5f * 23.5f - (23.5f - y) * (23.5f - y))); bool gap = y is 10 or 14 or 17 or 18 or 21 or 22; for (int x = 0; x < 112; x++) dots += !gap && MathF.Abs(x - 23.5f) < half || y == 23 ? '#' : '.'; }
        return MapArt.Glyph(dots, Look.Orange);
    }
}
