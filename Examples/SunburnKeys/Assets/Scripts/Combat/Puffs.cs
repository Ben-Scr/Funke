using System;
using Funke;

/// <summary>Moves and draws everything small that flies: smoke, dust, sparks, flames. All of them are one mesh of squares that lie exactly on the texels of the picture.
/// They hide what is behind them instead of shining through: the engine draws the pieces of the town after the see-through things of this scene, so those would be painted over.</summary>
public class Puffs : EntityScript
{
    [ToolTip("Metres from the middle of the picture in which something is thrown.")] public float Seen = 58f;
    private const int k_Most = 1100;
    private struct One { public Vector3 At, Way; public float Age, Life, Size; public byte Kind; public EffectData Data; }
    private readonly One[] m_All = new One[k_Most];
    private readonly Vector3[] m_Points = new Vector3[k_Most * 4], m_Normals = new Vector3[k_Most * 4];
    private readonly Vector2[] m_Uvs = new Vector2[k_Most * 4];
    private readonly int[] m_Indices = new int[k_Most * 6];
    private Mesh? m_Mesh;
    private MeshRenderer? m_Renderer;
    private int m_Count, m_Drawn;
    private static Puffs? s_Current;
    public static int Count => s_Current?.m_Count ?? 0;
    [ResetOnPlay] private static void Forget() => s_Current = null;

    public override void OnAwake()
    {
        s_Current = this; m_Mesh = Mesh.Create(); Array.Fill(m_Normals, Vector3.Up);
        for (int i = 0; i < k_Most; i++) { int v = i * 4, t = i * 6; m_Indices[t] = v; m_Indices[t + 1] = v + 1; m_Indices[t + 2] = v + 3; m_Indices[t + 3] = v; m_Indices[t + 4] = v + 3; m_Indices[t + 5] = v + 2; }
        // The bounds of the first version have to hold the whole town, or it is culled.
        m_Points[0] = new Vector3(-300f, -1f, -220f); m_Points[4] = new Vector3(300f, 30f, 220f); m_Mesh.SetData(m_Points, m_Indices, m_Normals, m_Uvs);
        m_Renderer = GetComponent<MeshRenderer>(); if (m_Renderer != null) m_Renderer.CustomMesh = m_Mesh; m_Drawn = 2;
    }
    public override void OnDestroy() { m_Mesh?.Destroy(); if (s_Current == this) s_Current = null; }
    public static bool Near(Vector3 at) => s_Current is { } me && CameraFollow.Current is { } view && CarEyes.Flat(at, view.At) < me.Seen;

    /// <summary>Throws some of them. The drift is the speed of whatever they come from.</summary>
    public static void Throw(EffectData? d, Vector3 at, Vector3 way, int count, Vector3 drift = default)
    {
        if (s_Current is not { } me || d == null || count <= 0 || !Near(at)) return;
        way = way.LengthSquared() > 0.0001f ? way.Normalized() : Vector3.Up; Vector3 side = Vector3.Cross(way, MathF.Abs(way.Y) < 0.9f ? Vector3.Up : new Vector3(1f, 0f, 0f)).Normalized(), other = Vector3.Cross(way, side);
        for (; count > 0 && me.m_Count < k_Most; count--)
        {
            float Vary() => 1f + (Dice.Roll() * 2f - 1f) * d.Varies;
            float turn = Dice.Roll() * 6.2832f, open = MathF.Sqrt(Dice.Roll()) * d.Cone * Mathf.Deg2Rad; Vector3 to = way * MathF.Cos(open) + (side * MathF.Cos(turn) + other * MathF.Sin(turn)) * MathF.Sin(open);
            float round = Dice.Roll() * 6.2832f, far = MathF.Sqrt(Dice.Roll()) * d.Radius;
            me.m_All[me.m_Count++] = new One { At = at + new Vector3(MathF.Cos(round) * far, 0f, MathF.Sin(round) * far), Way = to * (d.Speed * Vary()) + drift, Life = MathF.Max(0.03f, d.Life * Vary()), Size = d.Size * Vary(), Kind = (byte)(Dice.Roll() * 3.99f), Data = d };
        }
    }
    /// <summary>A steady stream. The caller keeps the part of a puff that is still owed.</summary>
    public static void Flow(EffectData? d, ref float owed, float perSecond, Vector3 at, Vector3 way, Vector3 drift = default)
    {
        if (perSecond <= 0f) { owed = 0f; return; }
        owed += perSecond * Time.DeltaTime; int n = (int)owed; if (n <= 0) return; owed -= n; Throw(d, at, way, Math.Min(n, 6), drift);
    }

    public override void OnUpdate()
    {
        if (PixelCamera.Current is not { } picture) return;
        Vector3 right = picture.Facing * new Vector3(1f, 0f, 0f), up = picture.Facing * new Vector3(0f, 1f, 0f), near = picture.Facing * new Vector3(0f, 0f, 1f); float texel = picture.Texel, dt = Time.DeltaTime;
        for (int i = 0; i < m_Count; i++) { if (Move(ref m_All[i], dt)) Draw(i, m_All[i], right, up, near, texel); else m_All[i--] = m_All[--m_Count]; }
        if (m_Count == 0 && m_Drawn == 0) return;
        for (int v = m_Count * 4; v < m_Drawn * 4; v++) m_Points[v] = Vector3.Zero;
        m_Drawn = m_Count; m_Mesh?.SetData(m_Points, m_Indices, m_Normals, m_Uvs);
    }

    private static bool Move(ref One p, float dt)
    {
        if ((p.Age += dt) >= p.Life) return false;
        EffectData d = p.Data; p.Way.Y += d.Lift * dt; p.Way *= MathF.Exp(-d.Drag * dt); p.At += p.Way * dt;
        if (p.At.Y < 0.04f && p.Way.Y < 0f) { p.At.Y = 0.04f; p.Way = d.Bounces && p.Way.Y < -0.6f ? new Vector3(p.Way.X * 0.6f, p.Way.Y * -0.38f, p.Way.Z * 0.6f) : d.Bounces ? Vector3.Zero : new Vector3(p.Way.X, 0f, p.Way.Z); }
        return true;
    }

    private void Draw(int i, in One p, Vector3 right, Vector3 up, Vector3 near, float texel)
    {
        EffectData d = p.Data; float t = p.Age / p.Life, grown = t < 0.35f ? Mathf.Lerp(d.SizeAtStart, d.SizeAtMiddle, t / 0.35f) : Mathf.Lerp(d.SizeAtMiddle, d.SizeAtEnd, (t - 0.35f) / 0.65f);
        // Whole texels, and the corner on one: its shape stays the same while it flies.
        float wide = MathF.Max(1f, MathF.Round(p.Size * grown / texel)) * texel, high = d.Shape == PuffShape.Flame ? MathF.Max(texel, MathF.Round(wide * 1.4f / texel) * texel) : wide, x = Vector3.Dot(p.At, right), y = Vector3.Dot(p.At, up);
        float x0 = MathF.Round((x - wide * 0.5f) / texel) * texel - x, y0 = MathF.Round((y - high * 0.5f) / texel) * texel - y; int v = i * 4;
        // A little towards the camera, or the ground would cut off the lower half.
        Vector3 c = p.At + near * (high * 0.6f + 0.1f); m_Points[v] = c + right * x0 + up * y0; m_Points[v + 1] = m_Points[v] + right * wide; m_Points[v + 2] = m_Points[v] + up * high; m_Points[v + 3] = m_Points[v + 1] + up * high;
        int n = d.Colors.Count; Color tint = n == 0 ? Color.White : d.Colors[Math.Min(n - 1, (int)(t * n))]; float gone = t <= d.FadesFrom ? 0f : (t - d.FadesFrom) / MathF.Max(0.01f, 1f - d.FadesFrom);
        Vector2 code = Pack(tint, d.Shape, p.Kind, gone); m_Uvs[v] = code; m_Uvs[v + 1] = code + new Vector2(1f, 0f); m_Uvs[v + 2] = code + new Vector2(0f, 1f); m_Uvs[v + 3] = code + new Vector2(1f, 1f);
    }
    /// <summary>Colour, shape and how much is gone travel in the whole numbers of the texture coordinates, see Puff.wgsl. The square itself takes 0.5 to 1.5.</summary>
    public static Vector2 Pack(Color c, PuffShape shape, int kind, float gone)
    {
        static int Of(float v, int most) => (int)MathF.Round(Mathf.Clamp01(v) * most);
        return new Vector2((Of(c.R, 31) * 64 + Of(c.G, 63)) * 2 + 0.5f, (Of(c.B, 31) * 256 + Of(gone, 15) * 16 + (int)shape * 4 + kind) * 2 + 0.5f);
    }
}
