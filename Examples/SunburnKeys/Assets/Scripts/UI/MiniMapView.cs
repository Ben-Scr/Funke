using System;
using System.Collections.Generic;
using Funke;

/// <summary>The round map in the corner, and the name of the district when the player comes into another one.</summary>
public sealed class MiniMapView : PixelView
{
    private const int k_Size = 112, k_Round = 54;
    private readonly uint[] m_Pixels = new uint[k_Size * k_Size];
    private Texture? m_Picture;
    private (int X, int Y, int Turn, int Marks) m_Drawn = (-1, -1, -1, -1);
    private bool m_Touch; private string m_District = ""; private float m_NameLeft;
    public MiniMapView(UiArt art) : base(art, 0) { }
    public void Release() { m_Picture?.Dispose(); m_Picture = null; }

    public override void Tick()
    {
        if (Player.Current is not { } p || !MapArt.Ready) return;
        Vector2 at = MapArt.ToMap(p.Position); Vector3 way = p.Car?.Forward ?? p.Person?.Facing ?? new Vector3(0f, 0f, 1f); int turn = (int)MathF.Round(MapArt.Angle(way) / (MathF.PI / 8f)) & 15, marks = Marks(p);
        var now = ((int)at.X, (int)at.Y, turn, marks); if (now != m_Drawn) { m_Drawn = now; Draw(p, now.Item1, now.Item2, turn * MathF.PI / 8f); }
        string name = TownLoader.Current?.Town?.DistrictAt(p.Position) ?? ""; if (name != "" && name != m_District) { m_District = name; m_NameLeft = 4.5f; Redraw(); }
        if (m_Touch != Pad.On) { m_Touch = Pad.On; Redraw(); } m_NameLeft -= Time.UnscaledDeltaTime; base.Tick(); Pose("district", 0f, 0f, Mathf.Clamp01(m_NameLeft * 2f));
    }
    /// <summary>Changes when a mark somewhere has moved.</summary>
    private static int Marks(Player p) { HashCode h = new(); h.Add(Waypoint.At); h.Add(Waypoint.Way.Count); if (p.Car == null && p.Last is { } car && Kept(car)) { h.Add((int)car.Position.X); h.Add((int)car.Position.Z); } PoliceMarks.Hash(ref h); foreach (Friend f in Party.Friends) { h.Add((int)f.Position.X); h.Add((int)f.Position.Z); } return h.ToHashCode(); }
    private static bool Kept(CarBody car) => car.Entity.IsEnabled && car.Damage is not { Wrecked: true };

    private void Draw(Player p, int cx, int cy, float turn)
    {
        const int half = k_Size / 2;
        for (int y = 0; y < k_Size; y++) for (int x = 0; x < k_Size; x++)
        {
            float d = MathF.Sqrt((x - half + 0.5f) * (x - half + 0.5f) + (y - half + 0.5f) * (y - half + 0.5f)); uint c = 0u;
            if (d < k_Round - 3f) { int mx = cx + x - half, my = cy + y - half; c = mx >= 0 && my >= 0 && mx < MapArt.Width && my < MapArt.Height ? MapArt.Pixels[my * MapArt.Width + mx] : 0u; if (c == 0u) c = MapArt.Nothing; }
            else if (d < k_Round - 1f) c = d < k_Round - 2f ? Look.Ink : Look.Line; else if (d < k_Round) c = Look.Ink;
            m_Pixels[y * k_Size + x] = c;
        }
        Police(cx, cy);
        foreach (Vector3 w in Waypoint.Way) { Vector2 m = MapArt.ToMap(w); int x = (int)m.X - cx + half, y = (int)m.Y - cy + half; for (int k = 0; k < 4; k++) Dot(x + k % 2, y + k / 2, 0xf59a3aff, k_Round - 4f); }
        if (TownLoader.Current?.Town is { } town)
        {
            foreach (MapSign s in town.Signs) Sign(s.Kind, new Vector3(s.X, 0f, s.Z), cx, cy, false);
            foreach (HomeRow h in town.Homes) Sign(Homes.Has(h) ? MapSignKind.Home : MapSignKind.ForSale, new Vector3(h.X, 0f, h.Z), cx, cy, false);
        }
        if (p.Car == null && p.Last is { } car && Kept(car)) Blob(car.Position, cx, cy, Look.Teal, 2.6f, false); if (Waypoint.At is { } goal) Blob(goal, cx, cy, 0xf2669aff, 3.6f, true);
        foreach (PoliceMarks.Mark m in PoliceMarks.All) Blob(m.At, cx, cy, PoliceMarks.Color(m), m.Foot ? 1.3f : m.Air ? 3.2f : 2.4f, false);
        foreach (Friend f in Party.Friends) if (!f.Now.Inside) Blob(f.Position, cx, cy, f.Color, 3f, true);
        for (int y = -8; y <= 8; y++) for (int x = -8; x <= 8; x++) { int a = MapArt.Arrow(x, y, turn, 5f); if (a > 0) Dot(half + x, half + y, a == 2 ? Look.Paper : Look.Ink, k_Round); }
        if (m_Picture == null) { m_Picture = MapArt.Make(k_Size, k_Size, m_Pixels); Redraw(); } else MapArt.Fill(m_Picture, m_Pixels);
    }
    /// <summary>The search area, places that are still hot, and what each of them can see from where they are.</summary>
    private void Police(int cx, int cy)
    {
        if (Wanted.Current is not { Rules: { } rules } w) return; foreach (Wanted.Hot h in w.Hots) Zone(h.At, h.Radius, cx, cy, 0xf59a3aff, 0.3f); if (w.State == Alert.Lost) Zone(w.Last, w.Radius, cx, cy, Look.Red, 0.42f);
        foreach (PoliceMarks.Mark m in PoliceMarks.All)
        {
            if (m.Range <= 0f) continue; Vector2 at = MapArt.ToMap(m.At) - new Vector2(cx - k_Size / 2, cy - k_Size / 2); float wide = MathF.Cos((m.Air ? 180f : rules.Angle * 0.62f) * Mathf.Deg2Rad), far = m.Range * MapArt.Scale * 0.8f; int r = (int)far + 1;
            for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) { Vector3 to = new((x + y / MapArt.Squash) * 0.70710678f, 0f, (y / MapArt.Squash - x) * 0.70710678f); float d = to.Length(); if (d < far && d > 1f && Vector3.Dot(to / d, m.Way) > wide) Mix((int)at.X + x, (int)at.Y + y, 0x9fbcf5ff, 0.4f); }
        }
    }
    private void Zone(Vector3 at, float radius, int cx, int cy, uint color, float share)
    {
        Vector2 m = MapArt.ToMap(at) - new Vector2(cx - k_Size / 2, cy - k_Size / 2); float r = radius * MapArt.Scale;
        for (int y = 0; y < k_Size; y++) for (int x = 0; x < k_Size; x++) { float dx = x - m.X, dy = (y - m.Y) / MapArt.Squash, d = MathF.Sqrt(dx * dx + dy * dy); if (d < r) Mix(x, y, color, d > r - 1.6f ? 0.95f : share); }
    }
    private void Mix(int x, int y, uint c, float share)
    {
        const int half = k_Size / 2; if (x < 0 || y < 0 || x >= k_Size || y >= k_Size || (x - half) * (x - half) + (y - half) * (y - half) > (k_Round - 4) * (k_Round - 4)) return; uint o = m_Pixels[y * k_Size + x], to = 0xffu;
        for (int s = 8; s < 32; s += 8) to |= (uint)((o >> s & 255u) * (1f - share) + (c >> s & 255u) * share) << s; m_Pixels[y * k_Size + x] = to;
    }
    private void Dot(int x, int y, uint c, float within) { const int half = k_Size / 2; if (x < 0 || y < 0 || x >= k_Size || y >= k_Size || (x - half) * (x - half) + (y - half) * (y - half) > within * within) return; m_Pixels[y * k_Size + x] = c; }
    private void Sign(MapSignKind k, Vector3 at, int cx, int cy, bool edge)
    {
        Vector2 m = MapArt.ToMap(at); int x0 = (int)m.X - cx + k_Size / 2 - 6, y0 = (int)m.Y - cy + k_Size / 2 - 6; if (x0 < -12 || y0 < -12 || x0 > k_Size || y0 > k_Size) return;
        for (int y = 0; y < MapArt.SignSize; y++) for (int x = 0; x < MapArt.SignSize; x++) if (MapArt.Dot(k, x, y) is var c && c != 0u) Dot(x0 + x, y0 + y, c, k_Round - 3f);
    }
    /// <summary>A round mark. edge: it waits at the rim when it is further away.</summary>
    private void Blob(Vector3 at, int cx, int cy, uint color, float r, bool edge)
    {
        Vector2 m = MapArt.ToMap(at) - new Vector2(cx, cy); if (edge && m.Length() > k_Round - 6f) m = m.Normalized() * (k_Round - 6f);
        for (int y = -5; y <= 5; y++) for (int x = -5; x <= 5; x++) { float d = MathF.Sqrt(x * x + y * y); if (d < r + 1.2f) Dot(k_Size / 2 + (int)MathF.Round(m.X) + x, k_Size / 2 + (int)MathF.Round(m.Y) + y, d < r ? color : Look.Ink, k_Round); }
    }

    protected override void Layout()
    {
        Picture(Root, "map", Pad.On ? new At(18f, 112f, k_Size * Px, k_Size * Px) : new At(18f, -18f, k_Size * Px, k_Size * Px, 0f, 1f), m_Picture, 0xffffffff);
        ulong n = Area(Root, "district", Pad.On ? new At(254f, 116f, 460f, 32f) : new At(26f, -k_Size * Px - 26f, 460f, 32f, 0f, 1f)); Text(n, "district/name", m_District, 32f, Look.Paper, new At(0f, 0f, 460f, 32f), edge: true);
    }
}
