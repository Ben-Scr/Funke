using System;
using System.Collections.Generic;
using Funke;

/// <summary>The town as one small picture, turned and squashed like the game itself, and the small signs on it. Drawn from TownData when it is first needed.</summary>
public static class MapArt
{
    /// <summary>Texels to a metre, and how much a street that comes towards the viewer is shortened.</summary>
    public const float Scale = 0.5f, Squash = 2f / 3f;
    private const float k_Turn = 0.70710678f;
    public const uint Nothing = 0x191633ff;
    private static Texture? s_Town;
    private static readonly Dictionary<(MapSignKind, bool), Texture> s_Signs = new();
    private static readonly Dictionary<string, Texture> s_Glyphs = new();
    private static float s_Left, s_Top;
    public static uint[] Pixels { get; private set; } = Array.Empty<uint>();
    public static int Width { get; private set; }
    public static int Height { get; private set; }
    [ResetOnPlay] private static void Forget() { s_Town?.Dispose(); s_Town = null; foreach (Texture t in s_Signs.Values) t.Dispose(); foreach (Texture t in s_Glyphs.Values) t.Dispose(); s_Signs.Clear(); s_Glyphs.Clear(); Width = Height = 0; }

    public static uint Of(Soil s) => s switch { Soil.Road => 0xd9d3ecff, Soil.Walk => 0x7d78a8ff, Soil.Lot => 0x6d6792ff, Soil.Sand => 0xd3bd86ff, Soil.Water => 0x2b3d78ff, Soil.Dirt => 0xa07f5cff, Soil.House => 0x34305eff, _ => 0x47785aff };

    public static bool Ready => Width > 0 || Draw();
    private static bool Draw()
    {
        if (TownLoader.Current?.Town is not { Ground.Count: > 0 } town) return false;
        float w = town.Columns * town.Size, h = town.Rows * town.Size; s_Left = (town.Corner.X - town.Corner.Y - h) * k_Turn; s_Top = (town.Corner.X + town.Corner.Y) * k_Turn;
        Width = (int)((w + h) * k_Turn * Scale); Height = (int)((w + h) * k_Turn * Scale * Squash); Pixels = new uint[Width * Height];
        for (int y = 0; y < Height; y++) for (int x = 0; x < Width; x++)
        {
            Vector3 p = ToWorld(new Vector2(x + 0.5f, y + 0.5f)); int gx = (int)MathF.Floor(p.X - town.Corner.X), gz = (int)MathF.Floor(p.Z - town.Corner.Y);
            Pixels[y * Width + x] = gx < 0 || gz < 0 || gx >= w || gz >= h ? 0u : Of(town.SoilAt(gx, gz));
        }
        // A light line where land meets water.
        uint sea = Of(Soil.Water); for (int y = 1; y < Height - 1; y++) for (int x = 1; x < Width - 1; x++) { int i = y * Width + x; if (Pixels[i] == sea && (Land(i - 1) || Land(i + 1) || Land(i - Width) || Land(i + Width))) Pixels[i] = 0x4a6fb0ff; }
        return true;
        bool Land(int i) => Pixels[i] != sea && Pixels[i] != 0u && Pixels[i] != 0x4a6fb0ff;
    }
    /// <summary>From the world to texels of the picture, and back to the ground.</summary>
    public static Vector2 ToMap(Vector3 p) => new(((p.X - p.Z) * k_Turn - s_Left) * Scale, ((p.X + p.Z) * k_Turn - s_Top) * Scale * Squash);
    public static Vector3 ToWorld(Vector2 m) { float u = m.X / Scale + s_Left, v = m.Y / (Scale * Squash) + s_Top; return new Vector3((u + v) * k_Turn, 0f, (v - u) * k_Turn); }
    /// <summary>The whole picture. The caller draws the way on its own copy.</summary>
    public static Texture? Town => s_Town ??= Ready ? Make(Width, Height, Pixels) : null;
    public static Texture? Make(int w, int h, uint[] pixels) { Texture? t = Texture.Create(w, h, TextureFilter.Point, RuntimeTextureLifetime.Manual); if (t != null) Fill(t, pixels); return t; }
    public static void Fill(Texture t, uint[] pixels)
    {
        Span<byte> to = t.GetPixelData(); for (int i = 0; i < pixels.Length; i++) { uint c = pixels[i]; to[i * 4] = (byte)(c >> 24); to[i * 4 + 1] = (byte)(c >> 16); to[i * 4 + 2] = (byte)(c >> 8); to[i * 4 + 3] = (byte)c; }
        t.Apply();
    }

    // ---- signs: seven by seven dots on a small coloured plate
    private static readonly string[] s_Dots =
    {
        ".#####.|#######|.......|#######|.......|#######|.#####.", ".......|#######|#######|..##.#.|.##....|.##....|.......", "##.#.##|#######|#######|.#####.|.#####.|.#####.|.......", "..###..|..###..|#######|#######|#######|..###..|..###..",
        "##...##|##...##|.#####.|..###..|..###..|..###..|..###..", "...#...|..###..|#######|.#####.|.#####.|##...##|.......", "...#...|..###..|.#####.|#######|.##.##.|.##.##.|.......", "..####.|.#.#...|.#.#...|..###..|...#.#.|...#.#.|.####..",
    };
    private static readonly uint[] s_Plates = { 0xd9822bff, 0x8f3f4cff, 0xc2578fff, 0xd8dbe8ff, 0x3f8f86ff, 0x3f63c2ff, 0x4e9a52ff, 0x5a5390ff };
    public const int SignSize = 13;
    public static uint Plate(MapSignKind k) => s_Plates[(int)k];
    /// <summary>One dot of a sign, 0 where nothing is. x and y from 0 to 12.</summary>
    public static uint Dot(MapSignKind k, int x, int y)
    {
        bool corner = (x is 0 or 12) && (y is 0 or 12); if (corner) return 0u; if (x is 0 or 12 || y is 0 or 12) return Look.Ink;
        int gx = x - 3, gy = y - 3; bool on = gx is >= 0 and < 7 && gy is >= 0 and < 7 && s_Dots[(int)k][gy * 8 + gx] == '#'; return on ? k == MapSignKind.Doctor ? 0xd8434cffu : Look.Paper : s_Plates[(int)k];
    }
    public static Texture? Sign(MapSignKind k, bool chosen = false)
    {
        if (s_Signs.TryGetValue((k, chosen), out Texture? t)) return t; uint[] px = new uint[SignSize * SignSize];
        for (int y = 0; y < SignSize; y++) for (int x = 0; x < SignSize; x++) { uint c = Dot(k, x, y); px[y * SignSize + x] = chosen && c == Look.Ink ? Look.Paper : c; }
        if (Make(SignSize, SignSize, px) is { } made) s_Signs[(k, chosen)] = made; return s_Signs.GetValueOrDefault((k, chosen));
    }
    /// <summary>A picture out of rows of dots with | between them.</summary>
    public static Texture? Glyph(string dots, uint color)
    {
        string key = dots + color; if (s_Glyphs.TryGetValue(key, out Texture? t)) return t; string[] rows = dots.Split('|'); uint[] px = new uint[rows.Length * rows[0].Length];
        for (int y = 0; y < rows.Length; y++) for (int x = 0; x < rows[0].Length; x++) px[y * rows[0].Length + x] = rows[y][x] == '#' ? color : 0u;
        if (Make(rows[0].Length, rows.Length, px) is { } made) s_Glyphs[key] = made; return s_Glyphs.GetValueOrDefault(key);
    }
    /// <summary>Where a person or car looks, as an angle on the map: 0 is right, a quarter turn is down.</summary>
    public static float Angle(Vector3 way) => MathF.Atan2((way.X + way.Z) * Squash, way.X - way.Z);
    /// <summary>Is this dot part of an arrow that points along the angle? 0 no, 1 its edge, 2 inside.</summary>
    public static int Arrow(float x, float y, float angle, float size)
    {
        float c = MathF.Cos(angle), s = MathF.Sin(angle), u = x * c + y * s, v = MathF.Abs(-x * s + y * c); float In(float grow) => MathF.Min(size + grow - u, MathF.Min((size + grow - u) * 0.62f - v, u + size * 0.75f + grow - MathF.Max(0f, size * 0.5f - v) * 0.6f));
        return In(0f) >= 0f ? 2 : In(1.3f) >= 0f ? 1 : 0;
    }
}
