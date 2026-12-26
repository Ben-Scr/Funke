using System;
using System.Collections.Generic;
using Funke;

/// <summary>Whatever stands between the camera and the player fades until one sees through it, the whole thing at once, and comes back when the player is out from behind it.
/// Finds out by looking from the player towards the camera through the triangles of buildings, trees and large cars. Swatch.wgsl and PixelLook.wgsl draw it.</summary>
public class Veils : EntityScript
{
    public PixelCamera? View;
    [ToolTip("The material of what can hide the player: buildings and trees.")] public Material? Solid;
    [ToolTip("How much of the background is seen through a thing that has faded.")] public float Clear = 0.72f;
    [ToolTip("Seconds that it takes to fade and to come back.")] public float Out = 0.28f, Back = 0.45f;

    private const int k_Most = 4;                                   // as many as veils in PixelLook.wgsl has parts
    private const float k_CarsWithin = 14f;
    /// <summary>The triangles of a model, in its own space.</summary>
    private sealed class Shape { public Vector3[] Points = Array.Empty<Vector3>(); public int[] Corners = Array.Empty<int>(); public Vector3 Middle; public float Radius; }
    private sealed class Thing { public MeshRenderer Look = null!; public Shape Shape = null!; public Vector3 At; public Quaternion Turn; public float Size = 1f, Hidden = -9f; public CarLook? Car; public int Place = -1; }
    private readonly Dictionary<ulong, Shape> m_Shapes = new();
    private readonly Dictionary<string, List<Thing>> m_Pieces = new();
    private readonly Dictionary<CarBody, Thing> m_Cars = new();
    private readonly List<Thing> m_Faded = new();
    private readonly float[] m_Shares = new float[k_Most];
    private readonly Vector3[] m_Eyes = new Vector3[5];
    private int m_Turn;
    private static Veils? s_Current;
    [ResetOnPlay] private static void Forget() => s_Current = null;
    /// <summary>How many things are see-through right now, and how far the clearest of them is.</summary>
    public static (int Count, float Most) Now => s_Current is { } me ? (me.m_Faded.Count, MathF.Max(MathF.Max(me.m_Shares[0], me.m_Shares[1]), MathF.Max(me.m_Shares[2], me.m_Shares[3]))) : default;

    public override void OnAwake() { s_Current = this; SceneManager.SceneLoaded += Meet; SceneManager.BeforeSceneUnloaded += Part; foreach (Scene s in SceneManager.GetLoadedScenes()) Meet(s); Tell(); }
    public override void OnDestroy() { SceneManager.SceneLoaded -= Meet; SceneManager.BeforeSceneUnloaded -= Part; if (s_Current == this) s_Current = null; }

    private void Meet(Scene piece)
    {
        if (Solid == null || m_Pieces.ContainsKey(piece.Name)) return; List<Thing> all = new();
        foreach ((Entity e, MeshRenderer look) in piece.Query<MeshRenderer>().IncludeDisabled().WithEntity())
        {
            if (look.Material is not { } m || m.UUID != Solid.UUID || look.CustomMesh is not { } mesh || e.Transform3D is not { } t) continue;
            float size = 1f; for (Entity? up = e; up != null; up = up.Parent) size *= up.Transform3D?.Scale.X ?? 1f;
            all.Add(new Thing { Look = look, Shape = Of(mesh), At = t.WorldPosition, Turn = t.WorldRotation, Size = size });
        }
        m_Pieces[piece.Name] = all;
    }
    private void Part(Scene piece) { if (m_Pieces.Remove(piece.Name, out List<Thing>? all)) m_Faded.RemoveAll(all.Contains); }
    /// <summary>The triangles are only fetched once somebody is near.</summary>
    private Shape Of(Mesh mesh)
    {
        if (m_Shapes.TryGetValue(mesh.UUID, out Shape? s)) return s; Vector3 min = mesh.BoundsMin, max = mesh.BoundsMax;
        return m_Shapes[mesh.UUID] = new Shape { Middle = (min + max) * 0.5f, Radius = (max - min).Length() * 0.5f };
    }

    public override void OnUpdate()
    {
        if (View == null || Player.Current is not { } player || Time.DeltaTime <= 0f) return;
        float now = Time.ElapsedTime, dt = Time.DeltaTime; int eyes = Look(player); m_Turn++; Vector3 toward = View.Facing * new Vector3(0f, 0f, 1f), at = m_Eyes[0];
        foreach (List<Thing> piece in m_Pieces.Values) foreach (Thing t in piece) Test(t, at, toward, eyes, now);
        foreach (CarBody c in CarBody.All)
        {
            Vector3 d = c.Position - at; if (c == player.Car || MathF.Abs(d.X) + MathF.Abs(d.Z) > k_CarsWithin || !c.Entity.IsEnabled) continue;
            if (!m_Cars.TryGetValue(c, out Thing? t)) { if (c.Entity.GetComponent<CarLook>() is not { Body: { CustomMesh: { } mesh } body } look) continue; m_Cars[c] = t = new Thing { Look = body, Shape = Of(mesh), Car = look }; }
            if (t.Look.Entity.Transform3D is { } place) { t.At = place.WorldPosition; t.Turn = place.WorldRotation; Test(t, at, toward, eyes, now); }
        }
        Fade(now, dt);
    }
    /// <summary>The places on the player that should be seen, the middle first.</summary>
    private int Look(Player player)
    {
        Vector3 at = View!.Subject, right = View.Facing * new Vector3(1f, 0f, 0f);
        if (player.Car is { } car) { Vector3 f = car.Forward, up = new(0f, 0.9f, 0f), side = new(-f.Z, 0f, f.X); m_Eyes[0] = at + up; m_Eyes[1] = at + up + f * 1.7f; m_Eyes[2] = at + up - f * 1.7f; m_Eyes[3] = at + up + side * 0.7f; m_Eyes[4] = at + up - side * 0.7f; return 5; }
        m_Eyes[0] = at + new Vector3(0f, 1f, 0f); m_Eyes[1] = at + new Vector3(0f, 1.65f, 0f); m_Eyes[2] = at + new Vector3(0f, 0.35f, 0f); m_Eyes[3] = at + new Vector3(0f, 1f, 0f) + right * 0.3f; m_Eyes[4] = at + new Vector3(0f, 1f, 0f) - right * 0.3f; return 5;
    }
    /// <summary>Two of the places in each frame are enough: a thing stays faded for a while after it was last in the way.</summary>
    private void Test(Thing t, Vector3 at, Vector3 toward, int eyes, float now)
    {
        Vector3 middle = t.At + t.Turn * (t.Shape.Middle * t.Size), way = middle - at; float along = Vector3.Dot(way, toward), radius = t.Shape.Radius * t.Size + 2f;
        if (along < -radius || (way - toward * along).LengthSquared() > radius * radius || !t.Look.Entity.IsEnabledInHierarchy) return;
        if (t.Shape.Points.Length == 0) { if (t.Look.CustomMesh is not { IsValid: true } mesh) return; t.Shape.Corners = mesh.GetIndices(); t.Shape.Points = mesh.GetVertices(); }
        Quaternion back = new(-t.Turn.X, -t.Turn.Y, -t.Turn.Z, t.Turn.W); Vector3 to = back * toward;
        for (int i = 0; i < 2; i++) if (Hits(t.Shape, back * (m_Eyes[(m_Turn * 2 + i) % eyes] - t.At) / t.Size, to, 0.25f / t.Size)) { t.Hidden = now; if (t.Place < 0) Take(t); return; }
    }
    private static bool Hits(Shape s, Vector3 from, Vector3 way, float least)
    {
        Vector3 m = s.Middle - from; float along = Vector3.Dot(m, way); if (along < -s.Radius || (m - way * along).LengthSquared() > s.Radius * s.Radius) return false;
        Vector3[] p = s.Points; int[] c = s.Corners;
        for (int i = 0; i + 2 < c.Length; i += 3)
        {
            Vector3 a = p[c[i]], u = p[c[i + 1]] - a, v = p[c[i + 2]] - a, h = Vector3.Cross(way, v); float det = Vector3.Dot(u, h); if (MathF.Abs(det) < 1e-7f) continue;
            Vector3 o = from - a; float inv = 1f / det, x = Vector3.Dot(o, h) * inv; if (x < 0f || x > 1f) continue; Vector3 q = Vector3.Cross(o, u); float y = Vector3.Dot(way, q) * inv;
            if (y >= 0f && x + y <= 1f && Vector3.Dot(v, q) * inv > least) return true;
        }
        return false;
    }

    /// <summary>Everything that fades has one of four places. When all are taken it joins the one that has faded least.</summary>
    private void Take(Thing t)
    {
        int place = 0; for (int i = 0; i < k_Most; i++) if (!m_Faded.Exists(f => f.Place == i)) { place = i; m_Shares[i] = 0f; break; } else if (m_Shares[i] < m_Shares[place]) place = i;
        t.Place = place; m_Faded.Add(t); Mark(t);
    }
    private static void Mark(Thing t) { if (t.Car != null) t.Car.Veil = t.Place + 1; else t.Look.InstanceValues.SetVector("own", new Vector4((t.Place + 1) * 256f, 0f, 0f, 0f)); }
    private void Fade(float now, float dt)
    {
        if (m_Faded.Count == 0) return; float stays = MathF.Max(0.25f, dt * 4f);
        for (int i = 0; i < k_Most; i++)
        {
            bool used = false, hides = false; foreach (Thing t in m_Faded) if (t.Place == i) { used = true; hides |= now - t.Hidden < stays; } if (!used) continue;
            m_Shares[i] = Mathf.MoveTowards(m_Shares[i], hides ? 1f : 0f, dt / (hides ? Out : Back)); if (hides || m_Shares[i] > 0f) continue;
            for (int k = m_Faded.Count - 1; k >= 0; k--) if (m_Faded[k] is var t && t.Place == i) { t.Place = -1; Mark(t); m_Faded.RemoveAt(k); }
        }
        Tell();
    }
    private void Tell() { float Of(int i) { float s = m_Shares[i]; return s * s * (3f - 2f * s) * Clear; } View?.Look?.SetVector("veils", new Vector4(Of(0), Of(1), Of(2), Of(3))); }
}
