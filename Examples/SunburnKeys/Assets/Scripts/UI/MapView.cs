using System;
using System.Collections.Generic;
using Funke;
using Funke.UI.Widgets;

/// <summary>The whole town. A click sets the mark to drive to; in a taxi it is where one gets out.</summary>
public sealed class MapView : ScreenView
{
    private readonly record struct Place(string Name, Vector3 At, MapSignKind? Sign);
    private static readonly (MapSignKind Kind, string What)[] s_Legend = { (MapSignKind.Home, "SAFE HOUSE"), (MapSignKind.ForSale, "FOR SALE"), (MapSignKind.Food, "FOOD"), (MapSignKind.Weapons, "WEAPONS"), (MapSignKind.Clothes, "CLOTHES"), (MapSignKind.Doctor, "CLINIC"), (MapSignKind.Garage, "RESPRAY"), (MapSignKind.Police, "POLICE") };
    private readonly List<Place> m_Places = new();
    private bool m_Taxi; private int m_Over = -1; private Texture? m_Me; private float m_Turn = float.NaN;
    /// <summary>Dollars to get in, and for each metre.</summary>
    public const int Fare = 8; public const float PerMetre = 0.07f;
    public MapView(UiArt art) : base(art, 5) { }
    public void Release() { m_Me?.Dispose(); m_Me = null; }
    public MapView For(bool taxi) { m_Taxi = taxi; return this; }

    public override void Show(bool on)
    {
        if (on && TownLoader.Current?.Town is { } town)
        {
            m_Places.Clear(); m_Over = -1; m_Turn = float.NaN; if (m_Taxi) foreach (Landmark l in town.Landmarks) m_Places.Add(new Place(l.Name, new Vector3(l.X, 0f, l.Z), null)); else foreach (MapSign s in town.Signs) m_Places.Add(new Place(s.Name, new Vector3(s.X, 0f, s.Z), s.Kind));
            foreach (HomeRow h in town.Homes) if (!m_Taxi || Homes.Has(h)) m_Places.Add(new Place(h.Name, new Vector3(h.X, 0f, h.Z), Homes.Has(h) ? MapSignKind.Home : MapSignKind.ForSale));
        }
        base.Show(on); if (on) Focus("place0");
    }
    public static int Costs(Vector3 to) => Fare + (int)(CarEyes.Flat(Player.Current?.Position ?? to, to) * PerMetre);
    private string Line => m_Over >= 0 ? m_Taxi ? $"{m_Places[m_Over].Name}  {MoneyView.Of(Costs(m_Places[m_Over].At))}" : m_Places[m_Over].Name : m_Taxi ? "WHERE TO?" : Pad.Say("CLICK TO SET A MARK");

    public override void Tick()
    {
        if (Shown)
        {
            int over = -1; ulong hover = Canvas.Hovered != 0 ? Canvas.Hovered : Canvas.Focused; for (int i = 0; i < m_Places.Count && over < 0; i++) if (Id("place" + i) == hover) over = i; if (over != m_Over) { m_Over = over; Redraw(); }
            if (!m_Taxi && Canvas.Hovered == Id("board") && Input.GetMouseButtonDown(MouseButton.Left) && MouseOnMap() is { } at) Go(at);
            if (Party.On && (m_Again -= Time.UnscaledDeltaTime) <= 0f) { m_Again = 0.5f; Redraw(); }
            if (!m_Taxi && Input.GetMouseButtonDown(MouseButton.Right)) { Waypoint.Set(null); Redraw(); }
        }
        base.Tick();
    }
    private float m_Again;
    private static Vector3? MouseOnMap()
    {
        int size = PixelCamera.Current?.PixelSize ?? 2; Vector2 m = Input.MousePosition / size - new Vector2(Application.ScreenWidth, Application.ScreenHeight) / (2f * size) + new Vector2(MapArt.Width, MapArt.Height) * 0.5f;
        int x = (int)m.X, y = (int)m.Y; return x < 0 || y < 0 || x >= MapArt.Width || y >= MapArt.Height || MapArt.Pixels[y * MapArt.Width + x] == 0u ? null : MapArt.ToWorld(m);
    }
    private void Go(Vector3 at)
    {
        if (!m_Taxi) { Waypoint.Set(Waypoint.Mark is { } old && CarEyes.Flat(old, at) < 10f ? null : at); Waypoint.Tick(); Sfx.Play("UiOk", 0.6f); Redraw(); return; }
        if (Wallet.Current?.Pay(Costs(at)) != true) return; Screens.Current?.CloseAll(); Rest.Current?.Ride(at);
    }

    protected override void Layout()
    {
        if (!MapArt.Ready || Player.Current is not { } p) return; Cover(Look.Night); float w = MapArt.Width * Px, h = MapArt.Height * Px;
        ulong board = Add(Make(Root, "board", Kind.Stack, new At(0f, 0f, w, h, 0.5f, 0.5f)) with { Options = Options.BlockPointer | Options.PointerEvents }); Picture(board, "board/town", new At(0f, 0f, w, h), MapArt.Town, 0xffffffff);
        for (int i = 0; i < Waypoint.Way.Count && !m_Taxi; i += 2) { Vector2 d = Spot(Waypoint.Way[i]); Tile(board, "way" + i, new At(d.X - 2f, d.Y - 2f, 6f, 6f), Look.Orange); }
        if (Wanted.Current is { } wanted && !m_Taxi)
        {
            void Ring(string n, Vector3 at, float r, uint color) { int dots = (int)Mathf.Clamp(r * 0.9f, 16f, 90f); for (int i = 0; i < dots; i++) { float a = i * MathF.Tau / dots; Vector2 d = Spot(at + new Vector3(MathF.Cos(a), 0f, MathF.Sin(a)) * r); Tile(board, n + i, new At(d.X - 2f, d.Y - 2f, 4f, 4f), color); } }
            for (int i = 0; i < wanted.Hots.Count; i++) Ring($"hot{i}/", wanted.Hots[i].At, wanted.Hots[i].Radius, Look.Orange); if (wanted.State == Alert.Lost) Ring("search/", wanted.Last, wanted.Radius, Look.Red);
            for (int i = 0; i < PoliceMarks.All.Count; i++) { PoliceMarks.Mark m = PoliceMarks.All[i]; Vector2 d = Spot(m.At); float s = m.Foot ? 6f : 10f; Tile(board, "police" + i, new At(d.X - s * 0.5f - 2f, d.Y - s * 0.5f - 2f, s + 4f, s + 4f), Look.Ink); Tile(board, "police/in" + i, new At(d.X - s * 0.5f, d.Y - s * 0.5f, s, s), 0x5f8df5ff); }
        }
        foreach (District d in TownLoader.Current!.Town!.Districts) { float wide = d.Name.Length * 16f + 8f; Vector2 at = Free(Spot(new Vector3((d.West + d.East) * 0.5f, 0f, (d.North + d.South) * 0.5f)), wide); Text(board, "name" + d.Name, d.Name, 16f, 0xfbf3dcff, new At(Even(at.X - wide * 0.5f), Even(at.Y) - 8f, wide, 16f), TextAlign.Center, edge: true); }
        for (int i = 0; i < m_Places.Count; i++)
        {
            Place q = m_Places[i]; Vector2 at = Spot(q.At); bool over = i == m_Over; if (q.Sign is { } sign) { ulong b = Bare(board, "place" + i, new At(at.X - 14f, at.Y - 14f, 28f, 28f), () => Go(q.At)); Picture(b, "place" + i + "/sign", new At(1f, 1f, 26f, 26f), MapArt.Sign(sign, over), 0xffffffff); }
            else { ulong b = Bare(board, "place" + i, new At(at.X - 10f, at.Y - 10f, 20f, 20f), () => Go(q.At)); Tile(b, "place" + i + "/edge", new At(2f, 2f, 16f, 16f), Look.Ink); Tile(b, "place" + i + "/dot", new At(4f, 4f, 12f, 12f), over ? Look.Paper : 0xf4c93fff); }
        }
        if (p.Car == null && p.Last is { } car && car.Entity.IsEnabled && car.Damage is not { Wrecked: true }) { Vector2 c = Spot(car.Position); Tile(board, "car", new At(c.X - 6f, c.Y - 6f, 12f, 12f), Look.Ink); Tile(board, "car/in", new At(c.X - 4f, c.Y - 4f, 8f, 8f), Look.Teal); }
        if (Waypoint.At is { } goal) { Vector2 g = Spot(goal); Tile(board, "goal", new At(g.X - 8f, g.Y - 8f, 16f, 16f), Look.Ink); Tile(board, "goal/in", new At(g.X - 6f, g.Y - 6f, 12f, 12f), 0xf2669aff); }
        for (int i = 0; i < Party.Friends.Count; i++) if (Party.Friends[i] is { Now.Inside: false } f) { Vector2 at = Spot(f.Position); Tile(board, "friend" + i, new At(at.X - 8f, at.Y - 8f, 16f, 16f), Look.Ink); Tile(board, "friend/in" + i, new At(at.X - 6f, at.Y - 6f, 12f, 12f), f.Color); Text(board, "friend/name" + i, f.Name, 16f, f.Color, new At(Even(at.X - 160f), Even(at.Y) - 28f, 320f, 16f), TextAlign.Center, edge: true); }
        Vector2 me = Spot(p.Position); Picture(board, "me", new At(me.X - 18f, me.Y - 18f, 38f, 38f), Me(p), 0xffffffff);
        Text(Root, "map/title", m_Taxi ? "TAXI" : "MAP", 32f, Look.Paper, new At(40f, 36f, 300f, 32f), edge: true); Text(Root, "map/cash", MoneyView.Of(Wallet.Current?.Cash ?? 0), 16f, Green, new At(-40f, 44f, 240f, 16f, 1f), TextAlign.Right); Text(Root, "map/line", Line, 16f, m_Over >= 0 ? Look.Orange : Look.Soft, new At(40f, 80f, 560f, 16f), edge: true);
        for (int i = 0; i < s_Legend.Length && !m_Taxi; i++) { float y = -40f - (s_Legend.Length - 1 - i) * 32f; Picture(Root, "legend" + i, new At(40f, y, 26f, 26f, 0f, 1f), MapArt.Sign(s_Legend[i].Kind), 0xffffffff); Text(Root, "legend/text" + i, s_Legend[i].What, 16f, Look.Soft, new At(78f, y + 4f, 240f, 16f, 0f, 1f)); }
        Button(Root, "back", "BACK", new At(-40f, -40f, 180f, 40f, 1f, 1f), Leave, Look.Orange);
    }
    /// <summary>The spot for a name nearest to where it belongs that covers no sign.</summary>
    private Vector2 Free(Vector2 at, float wide)
    {
        Vector2 best = at; float least = float.MaxValue;
        for (int y = -120; y <= 120; y += 12) for (int x = -96; x <= 96; x += 24)
        {
            Vector2 c = at + new Vector2(x, y); float cost = MathF.Abs(x) * 0.4f + MathF.Abs(y); foreach (Place q in m_Places) { Vector2 s = Spot(q.At); if (MathF.Abs(s.X - c.X) < wide * 0.5f + 18f && MathF.Abs(s.Y - c.Y) < 26f) cost += 400f; }
            if (cost < least) { least = cost; best = c; }
        }
        return best;
    }
    private static Vector2 Spot(Vector3 p) { Vector2 m = MapArt.ToMap(p); return new Vector2(MathF.Round(m.X) * Px, MathF.Round(m.Y) * Px); }
    private ulong Bare(ulong parent, string name, At at, Action click) => Button(parent, name, "", at, click, 0x00000000u, 16f, bare: true);
    private Texture? Me(Player p)
    {
        float a = MapArt.Angle(p.Car?.Forward ?? p.Person?.Facing ?? new Vector3(0f, 0f, 1f)); if (m_Me != null && a == m_Turn) return m_Me; m_Turn = a; uint[] px = new uint[19 * 19];
        for (int y = 0; y < 19; y++) for (int x = 0; x < 19; x++) { int k = MapArt.Arrow(x - 9, y - 9, a, 6f); px[y * 19 + x] = k == 2 ? Look.Paper : k == 1 ? Look.Ink : 0u; }
        if (m_Me == null) m_Me = MapArt.Make(19, 19, px); else MapArt.Fill(m_Me, px); return m_Me;
    }
}
