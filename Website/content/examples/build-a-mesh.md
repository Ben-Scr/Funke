---
title: Build a wave mesh
group: Made in code
order: 140
summary: A 3D grid generated from code and animated as moving waves.
---
The script creates the vertices and triangles of a plane and moves them every frame. The same code is a starting point for terrain, water and other shapes that no model file can give you.

## Set it up

1. Create an Empty 3D entity and add a Mesh Renderer to it.
2. Add the script below.
3. The scene needs a Camera 3D above and behind the grid, and a Directional Light.

```csharp WaveMesh.cs
using Funke;

public class WaveMesh : EntityScript
{
    public int Resolution = 64;                 // cells per side
    public float Size = 20f;
    public float Height = 0.6f;
    public float Wavelength = 5f;
    public float Speed = 1.5f;
    public Color Tint = new Color(0.15f, 0.45f, 0.75f);

    private Mesh? m_Mesh;
    private Vector3[] m_Vertices = System.Array.Empty<Vector3>();
    private int[] m_Indices = System.Array.Empty<int>();
    private int m_Cells;
    private float m_Time;

    public override void OnStart()
    {
        MeshRenderer? renderer = GetComponent<MeshRenderer>();
        if (renderer == null)
        {
            Log.Warn("WaveMesh needs a Mesh Renderer.");
            return;
        }

        m_Cells = Mathf.Clamp(Resolution, 1, 512);
        int side = m_Cells + 1;
        m_Vertices = new Vector3[side * side];
        m_Indices = new int[m_Cells * m_Cells * 6];

        int i = 0;
        for (int z = 0; z < m_Cells; z++)
        {
            for (int x = 0; x < m_Cells; x++)
            {
                int corner = z * side + x;
                // Counter-clockwise seen from above, so the top is the front face.
                m_Indices[i++] = corner;
                m_Indices[i++] = corner + side;
                m_Indices[i++] = corner + 1;
                m_Indices[i++] = corner + 1;
                m_Indices[i++] = corner + side;
                m_Indices[i++] = corner + side + 1;
            }
        }

        m_Mesh = Mesh.Create();
        Rebuild();
        renderer.CustomMesh = m_Mesh;
        renderer.Color = Tint;
    }

    public override void OnUpdate()
    {
        if (m_Mesh == null) return;
        m_Time += Time.DeltaTime;
        Rebuild();
    }

    public override void OnDestroy() => m_Mesh?.Destroy();

    private void Rebuild()
    {
        if (m_Mesh == null) return;

        int side = m_Cells + 1;
        float step = Size / m_Cells;
        float frequency = Mathf.TwoPI / Mathf.Max(Wavelength, 0.1f);
        float phase = m_Time * Speed * frequency;

        for (int z = 0; z < side; z++)
        {
            float pz = z * step - Size * 0.5f;
            for (int x = 0; x < side; x++)
            {
                float px = x * step - Size * 0.5f;
                float wave = Mathf.Sin(px * frequency + phase)
                           + Mathf.Sin((px + pz) * frequency * 0.7f + phase * 1.3f);
                m_Vertices[z * side + x] = new Vector3(px, wave * 0.5f * Height, pz);
            }
        }
        // Leaving out normals lets the engine compute smooth ones for the new shape.
        m_Mesh.SetData(m_Vertices, m_Indices);
    }
}
```

## How it works

- A grid of `n` cells has `n + 1` vertices per side, and each cell is two triangles.
- The arrays are created once. Each frame only the vertex values change, so the script allocates nothing while running.
- `Speed` is how fast the first wave travels, in world units per second.
- A runtime mesh is not part of the scene file. `OnDestroy` frees it.

## Make it yours

- For still terrain, replace the two sine waves with noise and call `Rebuild` only once.
- Assign the same mesh to a `MeshCollider3D` through its `CustomMesh` to walk on it.
