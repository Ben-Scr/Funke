using System;
using Funke;

/// <summary>The short bright line of a bullet, one texel thick. All of them are one mesh.</summary>
public class Tracers : EntityScript
{
    [ToolTip("Metres per second at which the line runs, and its length.")] public float Speed = 190f, Length = 4.5f;
    private const int k_Most = 48;
    private readonly (Vector3 From, Vector3 Way, float Far, float At)[] m_Lines = new (Vector3, Vector3, float, float)[k_Most];
    private readonly Vector3[] m_Points = new Vector3[k_Most * 4], m_Normals = new Vector3[k_Most * 4];
    private readonly Vector2[] m_Uvs = new Vector2[k_Most * 4];
    private readonly int[] m_Indices = new int[k_Most * 6];
    private Mesh? m_Mesh;
    private int m_Next;
    private bool m_Drawn;
    public static Tracers? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;

    public override void OnAwake()
    {
        Current = this; m_Mesh = Mesh.Create(); Array.Fill(m_Normals, Vector3.Up);
        for (int i = 0; i < k_Most; i++) { int v = i * 4, t = i * 6; m_Indices[t] = v; m_Indices[t + 1] = v + 1; m_Indices[t + 2] = v + 3; m_Indices[t + 3] = v; m_Indices[t + 4] = v + 3; m_Indices[t + 5] = v + 2; }
        // The bounds of the first version have to hold the whole town, or the lines are culled.
        m_Points[0] = new Vector3(-300f, -1f, -220f); m_Points[4] = new Vector3(300f, 12f, 220f); m_Mesh.SetData(m_Points, m_Indices, m_Normals, m_Uvs); if (GetComponent<MeshRenderer>() is { } r) r.CustomMesh = m_Mesh; m_Drawn = true;
    }
    public override void OnDestroy() { m_Mesh?.Destroy(); if (Current == this) Current = null; }
    public void Draw(Vector3 from, Vector3 to) { float far = Vector3.Distance(from, to); m_Lines[m_Next] = (from, (to - from) / MathF.Max(far, 0.01f), far, 0.01f); m_Next = (m_Next + 1) % k_Most; }

    public override void OnUpdate()
    {
        bool any = false; float a = 0.785398f; Vector3 toward = new(MathF.Sin(a) * 0.745f, 0.667f, MathF.Cos(a) * 0.745f);
        for (int i = 0; i < k_Most; i++)
        {
            var (from, way, far, at) = m_Lines[i]; int v = i * 4; if (at <= 0f) { m_Points[v] = m_Points[v + 1] = m_Points[v + 2] = m_Points[v + 3] = Vector3.Zero; continue; }
            any = true; Vector3 side = Vector3.Cross(way, toward).Normalized() * 0.045f, p = from + way * MathF.Max(0f, at - Length), q = from + way * MathF.Min(far, at);
            m_Points[v] = p - side; m_Points[v + 1] = p + side; m_Points[v + 2] = q - side; m_Points[v + 3] = q + side; at += Speed * Time.DeltaTime; m_Lines[i].At = at - Length > far ? 0f : at;
        }
        if (any || m_Drawn) m_Mesh?.SetData(m_Points, m_Indices, m_Normals, m_Uvs); m_Drawn = any;
    }
}
