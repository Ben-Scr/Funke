using System;
using Funke;

/// <summary>The phone in the corner, while the town goes on: map, taxi, the own car, Nell, photo and options.</summary>
public sealed class PhoneView : PixelView
{
    private const float k_W = 284f, k_H = 428f, k_Right = 28f, k_Bottom = 24f;
    private readonly (string Name, string Dots, uint Color, Action Go)[] m_Apps;
    private string m_Line = ""; private float m_LineLeft;
    public PhoneView(UiArt art, Screens screens) : base(art, 3)
    {
        m_Apps = new (string, string, uint, Action)[]
        {
            ("MAP", "##...##|####.##|#######|#######|#######|##.####|##...##", 0x4e9a52ff, () => screens.ShowMap(false)), ("TAXI", "..###..|.#...#.|#######|#######|#.###.#|#######|.#...#.", 0xd9a52fff, () => screens.ShowMap(true)),
            ("MY CAR", "###.###|#.#.#.#|#######|..###..|...#...|...##..|...##..", 0x3f8f86ff, () => Answer(CarService.Bring())), ("NELL", ".#####.|#######|#.#.#.#|#######|.#####.|.##....|.#.....", 0xc2578fff, () => { if (screens.Hints is { } h) { Show(false); Talks.Current?.Play(h); } }),
            ("PHOTO", ".###...|#######|##...##|#.###.#|#.###.#|##...##|#######", 0x3f63c2ff, () => { Show(false); screens.Photo(true); }), ("OPTIONS", ".#.#.#.|#######|.##.##.|##...##|.##.##.|#######|.#.#.#.", 0x5a5390ff, screens.ShowOptions),
        };
    }
    public override void Show(bool on) { if (on == Shown) return; base.Show(on); m_Line = ""; if (on) Focus("app0"); Sfx.Play("UiMove", 0.8f); }
    private void Answer(string line) { m_Line = line; m_LineLeft = 3f; Redraw(); }
    public override void Tick() { if (m_LineLeft > 0f && (m_LineLeft -= Time.UnscaledDeltaTime) <= 0f) { m_Line = ""; if (Shown) Redraw(); } base.Tick(); }
    /// <summary>Is the mouse over it? Then a click is not for the game.</summary>
    public bool Holds(Vector2 mouse) { if (!Shown) return false; float unit = (PixelCamera.Current?.PixelSize ?? 2) / Px, x = (Application.ScreenWidth - mouse.X) / unit, y = (Application.ScreenHeight - mouse.Y) / unit; return x > k_Right && x < k_Right + k_W && y > k_Bottom && y < k_Bottom + k_H; }

    protected override void Layout()
    {
        ulong c = Plate(Root, "phone", new At(-k_Right, -k_Bottom, k_W, k_H, 1f, 1f), 0x15122aff, Look.Line); ulong s = Tile(c, "phone/glass", new At(12f, 12f, k_W - 28f, k_H - 62f), Look.Panel | 0xff);
        Text(s, "phone/cash", MoneyView.Of(Wallet.Current?.Cash ?? 0), 16f, 0x7fd87aff, new At(12f, 12f, 200f, 16f)); for (int i = 0; i < 4; i++) Tile(s, "phone/bar" + i, new At(-12f - (3 - i) * 8f, 24f - i * 4f, 6f, 4f + i * 4f, 1f), Look.Soft);
        for (int i = 0; i < m_Apps.Length; i++)
        {
            (string name, string dots, uint color, Action go) = m_Apps[i]; float x = 12f + i % 2 * 118f, y = 42f + i / 2 * 96f; ulong b = Button(s, "app" + i, "", new At(x, y, 112f, 88f), go); ulong t = Tile(b, "app/tile" + i, new At(34f, 8f, 44f, 44f), color); Picture(t, "app/dots" + i, new At(8f, 8f, 28f, 28f), MapArt.Glyph(dots, Look.Paper), 0xffffffff);
            Text(b, "app/name" + i, name, 16f, Look.Paper, new At(0f, 62f, 112f, 16f), Funke.UI.Widgets.TextAlign.Center);
        }
        Text(s, "phone/line", m_Line, 16f, Look.Orange, new At(12f, -8f, 236f, 16f, 0f, 1f)); Button(c, "phone/off", "", new At(-2f, -12f, 56f, 26f, 0.5f, 1f), () => Show(false));
    }
}
