using System;
using Funke;

/// <summary>Flat marks on the ground that stay for a while: blood or soot, depending on the material. The oldest ones are used again.</summary>
public class Stains : EntityScript
{
    [ToolTip("Metres above the ground, so two kinds do not flicker in each other.")] public float Height = 0.035f;
    private const int k_Most = 160;
    private readonly Vector3[] m_Points = new Vector3[k_Most * 4], m_Normals = new Vector3[k_Most * 4];
    private readonly Vector2[] m_Uvs = new Vector2[k_Most * 4];
    private readonly int[] m_Indices = new int[k_Most * 6];
    private Mesh? m_Mesh;
    private int m_Next;

    public override void OnAwake()
    {
        m_Mesh = Mesh.Create(); Array.Fill(m_Normals, Vector3.Up);
        for (int i = 0; i < k_Most; i++) { int v = i * 4, t = i * 6; m_Indices[t] = v; m_Indices[t + 1] = v + 2; m_Indices[t + 2] = v + 1; m_Indices[t + 3] = v + 1; m_Indices[t + 4] = v + 2; m_Indices[t + 5] = v + 3; }
        m_Points[0] = new Vector3(-300f, 0f, -220f); m_Points[4] = new Vector3(300f, 0.5f, 220f); m_Mesh.SetData(m_Points, m_Indices, m_Normals, m_Uvs); if (GetComponent<MeshRenderer>() is { } r) r.CustomMesh = m_Mesh;
    }
    public override void OnDestroy() => m_Mesh?.Destroy();
    public void Put(Vector3 at, float size)
    {
        int v = m_Next * 4, n = m_Next + 1; float y = MathF.Max(at.Y > 1f ? 0f : at.Y, 0f) + Height; size *= 0.8f + 0.4f * Dice.Roll(); m_Next = (m_Next + 1) % k_Most;
        // The whole number of the texture coordinate makes every blot another one, see Stain.wgsl.
        for (int i = 0; i < 4; i++) { float x = i % 2, z = i / 2; m_Points[v + i] = new Vector3(at.X + (x * 2f - 1f) * size, y, at.Z + (z * 2f - 1f) * size); m_Uvs[v + i] = new Vector2(n * 2f + x, z); }
        m_Mesh?.SetData(m_Points, m_Indices, m_Normals, m_Uvs);
    }
    public void Wipe() { Array.Clear(m_Points); m_Mesh?.SetData(m_Points, m_Indices, m_Normals, m_Uvs); }
}
