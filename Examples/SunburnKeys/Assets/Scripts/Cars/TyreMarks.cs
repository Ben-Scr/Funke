using System;
using System.Collections.Generic;
using Funke;

/// <summary>All tyre marks of the town in one mesh. The oldest pieces are used again.</summary>
public class TyreMarks : EntityScript
{
    public float Width = 0.11f, Step = 0.55f;
    private const int k_Pieces = 3000;
    private readonly Vector3[] m_Points = new Vector3[k_Pieces * 4], m_Normals = new Vector3[k_Pieces * 4];
    private readonly Vector2[] m_Uvs = new Vector2[k_Pieces * 4];
    private readonly int[] m_Indices = new int[k_Pieces * 6];
    private readonly Dictionary<(CarLook, int), (Vector3 At, Vector3 Side)> m_Pens = new();
    private Mesh? m_Mesh;
    private int m_Next;
    private bool m_Changed;
    public static TyreMarks? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;

    public override void OnAwake()
    {
        Current = this; m_Mesh = Mesh.Create(); Array.Fill(m_Normals, Vector3.Up);
        for (int i = 0; i < k_Pieces; i++) { int v = i * 4, t = i * 6; m_Indices[t] = v; m_Indices[t + 1] = v + 1; m_Indices[t + 2] = v + 3; m_Indices[t + 3] = v; m_Indices[t + 4] = v + 3; m_Indices[t + 5] = v + 2; }
        // The bounds of the first version have to hold the whole town, or the marks are culled.
        m_Points[0] = new Vector3(-300f, 0f, -200f); m_Points[4] = new Vector3(300f, 0.5f, 200f);
        m_Mesh.SetData(m_Points, m_Indices, m_Normals, m_Uvs); if (GetComponent<MeshRenderer>() is { } r) r.CustomMesh = m_Mesh;
    }
    public override void OnDestroy() { m_Mesh?.Destroy(); if (Current == this) Current = null; }
    public override void OnUpdate() { if (!m_Changed) return; m_Changed = false; m_Mesh!.SetData(m_Points, m_Indices, m_Normals, m_Uvs); }

    public void Lift(CarLook car, int wheel) => m_Pens.Remove((car, wheel));
    public void Draw(CarLook car, int wheel, Vector3 at)
    {
        if (!m_Pens.TryGetValue((car, wheel), out var pen)) { m_Pens[(car, wheel)] = (at, Vector3.Zero); return; }
        Vector3 d = at - pen.At; float far = d.Length(); if (far < Step) return;
        if (far > 4f) { m_Pens[(car, wheel)] = (at, Vector3.Zero); return; }
        Vector3 side = new Vector3(-d.Z, 0f, d.X) * (Width / far), first = pen.Side.LengthSquared() > 0f ? pen.Side : side; int v = m_Next * 4;
        m_Points[v] = pen.At - first; m_Points[v + 1] = pen.At + first; m_Points[v + 2] = at - side; m_Points[v + 3] = at + side;
        Vector2 soil = new((float)(int)(TownLoader.Current?.Town?.SoilAt(at) ?? Soil.Road), 0f); m_Uvs[v] = m_Uvs[v + 1] = m_Uvs[v + 2] = m_Uvs[v + 3] = soil; m_Next = (m_Next + 1) % k_Pieces; m_Changed = true; m_Pens[(car, wheel)] = (at, side);
    }
}
