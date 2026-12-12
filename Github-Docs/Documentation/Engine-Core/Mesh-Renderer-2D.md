# Mesh Renderer 2D

**Mesh Renderer 2D** draws triangles a script builds: any outline, a ribbon that follows a path, a soft-body blob, a destructible shape, a gradient background. It is the 2D counterpart of a Mesh Renderer with a runtime `Mesh`. Each vertex has a position, a color and a texture coordinate. The mesh sorts with sprites by **Sorting Layer** and **Sorting Order**, so it can sit between two sprites.

The mesh is runtime data: build it in C# with `Mesh2D`. Scenes save the renderer's texture, color and sorting, never the mesh. Meshes made during Play mode are freed when Play mode ends.

## Settings

| Setting | Meaning |
|---|---|
| **Vertices**, **Triangles** | Size of the assigned mesh (read-only). |
| **Texture** | Sampled with the vertex UVs; UV (0, 0) is the texture's top-left corner, (1, 1) its bottom-right. Leave it empty for plain vertex colors. For UVs outside 0..1 to tile, give the texture **Wrap Repeat** in its import settings. |
| **Color** | Multiplies every vertex color, like a Sprite Renderer's tint. |
| **Sorting Layer**, **Sorting Order** | Draw order against sprites, particles, terrain and other meshes. Equal values keep the entity order. |

Positions are in the entity's frame: the Transform 2D moves, rotates and scales the mesh. Both triangle windings are drawn. Meshes outside the camera view are skipped.

## C#

```csharp
using Funke;

public class Blob : EntityScript
{
    Mesh2D m_Mesh = null!;
    Vector2[] m_Points = new Vector2[33];
    Color[] m_Colors = new Color[33];
    int[] m_Indices = new int[32 * 3];

    public override void OnStart()
    {
        for (int i = 0; i < 32; i++)
        {
            m_Indices[i * 3] = 0;                     // fan around the center vertex
            m_Indices[i * 3 + 1] = i + 1;
            m_Indices[i * 3 + 2] = (i + 1) % 32 + 1;
        }
        m_Mesh = Mesh2D.Create();
        GetComponent<MeshRenderer2D>()!.Mesh = m_Mesh;
    }

    public override void OnUpdate()
    {
        m_Points[0] = Vector2.Zero;
        m_Colors[0] = new Color(1f, 1f, 1f, 1f);
        for (int i = 0; i < 32; i++)
        {
            float a = i * MathF.Tau / 32f;
            float r = 2f + 0.2f * MathF.Sin(a * 5f + Time.ElapsedTime * 3f);
            m_Points[i + 1] = new Vector2(MathF.Cos(a) * r, MathF.Sin(a) * r);
            m_Colors[i + 1] = new Color(0.2f, 0.8f, 0.4f, 1f);
        }
        m_Mesh.SetData(m_Points, m_Indices, m_Colors);   // every frame is fine
    }
}
```

| `Mesh2D` member | Meaning |
|---|---|
| `Mesh2D.Create()` | New empty mesh. |
| `Mesh2D.CreateCopy(source)` | New mesh with a copy of another one's geometry. |
| `SetData(positions, indices, colors = default, uvs = default)` | Replaces the geometry. `indices` is a triangle list. Empty colors are white, empty UVs are zero. Throws on mismatched lengths or an index past the vertices. |
| `GetData(positions, indices, colors, uvs)` | Copies the geometry into your buffers without allocating; pass empty spans to skip a stream. |
| `GetVertices()`, `GetIndices()`, `GetColors()`, `GetUVs()` | The same, as new arrays. |
| `VertexCount`, `TriangleCount`, `BoundsMin`, `BoundsMax` | Size and bounds in the entity's frame. |
| `Clear()`, `Destroy()`, `IsValid` | Empty it, free it, check it still exists. |
| `ID`, `Mesh2D.FromID(id)` | The engine id, as stored in `NativeMeshRenderer2D.Mesh`. |

`MeshRenderer2D` has `Mesh`, `Texture`, `Color`, `SortingOrder` and `SortingLayer`. Several renderers may share one mesh. For many renderers in a job, use the `Funke.Native.NativeMeshRenderer2D` struct with `Scene.QueryRef` or `IJobQuery` (see [native component structs](../Scripting/Scripting.md#native-component-structs)); it holds the same fields, with the mesh as `Mesh2D.ID` and the texture as its asset GUID.

Cost: every visible mesh's vertices are transformed and uploaded each frame, so a few hundred thousand vertices are fine, while static scenery made of many identical shapes is cheaper as sprites. Each mesh is one draw call.

Scene key `MeshRenderer2D`: `texture` (GUID string), `color` (`[r, g, b, a]`), `sortLayer`, `sortOrder`.
