using System;
using System.Runtime.InteropServices;
using Funke.Interop;

namespace Funke;

/// <summary>
/// Triangles built from code for a <see cref="MeshRenderer2D"/>: positions in the entity's frame, per-vertex colors and UVs.
/// Every renderer that references the mesh shares its geometry. It lives until <see cref="Destroy"/> or the end of Play mode,
/// and it is never saved with a scene.
/// </summary>
/// <example><code>var mesh = Mesh2D.Create();
/// mesh.SetData(new[] { new Vector2(0, 0), new Vector2(1, 0), new Vector2(0, 1) }, new[] { 0, 1, 2 });
/// Entity.AddComponent&lt;MeshRenderer2D&gt;().Mesh = mesh;</code></example>
public sealed class Mesh2D : IEquatable<Mesh2D>
{
    /// <summary>The engine id; what <see cref="Native.NativeMeshRenderer2D.Mesh"/> stores.</summary>
    public ulong ID { get; }

    private Mesh2D(ulong id)
    {
        ID = id;
    }

    /// <summary>Wraps an id read from a <see cref="Native.NativeMeshRenderer2D"/>; null for 0.</summary>
    public static Mesh2D? FromID(ulong id) => id == 0 ? null : new Mesh2D(id);

    /// <summary>Creates an empty mesh. Fill it with <see cref="SetData"/> whenever the geometry changes (every frame is fine).</summary>
    public static Mesh2D Create() => new(InternalCalls.Mesh2D_Create());

    /// <summary>Creates a mesh holding a copy of <paramref name="source"/>'s geometry.</summary>
    /// <exception cref="ArgumentException">The source was destroyed.</exception>
    public static Mesh2D CreateCopy(Mesh2D source)
    {
        ArgumentNullException.ThrowIfNull(source);
        ulong id = InternalCalls.Mesh2D_CreateCopy(source.ID);
        if (id == 0) throw new ArgumentException($"Mesh2D {source.ID} was destroyed.", nameof(source));
        return new Mesh2D(id);
    }

    /// <summary>
    /// Replaces the geometry. <paramref name="indices"/> is a triangle list (three per triangle, either winding).
    /// Empty <paramref name="colors"/> are white and empty <paramref name="uvs"/> are zero; UV (0,0) is the texture's top-left.
    /// </summary>
    /// <exception cref="ArgumentException">Colors or UVs don't match the vertex count, or an index is out of range.</exception>
    /// <exception cref="InvalidOperationException">The mesh was destroyed.</exception>
    public void SetData(ReadOnlySpan<Vector2> positions, ReadOnlySpan<int> indices,
        ReadOnlySpan<Color> colors = default, ReadOnlySpan<Vector2> uvs = default)
    {
        if (!colors.IsEmpty && colors.Length != positions.Length)
            throw new ArgumentException($"Expected {positions.Length} colors, got {colors.Length}.", nameof(colors));
        if (!uvs.IsEmpty && uvs.Length != positions.Length)
            throw new ArgumentException($"Expected {positions.Length} UVs, got {uvs.Length}.", nameof(uvs));
        if (indices.Length % 3 != 0)
            throw new ArgumentException("The index count must be a multiple of 3 (triangle list).", nameof(indices));

        bool ok = InternalCalls.Mesh2D_SetData(ID,
            MemoryMarshal.Cast<Vector2, float>(positions),
            MemoryMarshal.Cast<Vector2, float>(uvs),
            MemoryMarshal.Cast<Color, float>(colors),
            positions.Length,
            MemoryMarshal.Cast<int, uint>(indices));
        if (ok) return;
        if (!IsValid)
            throw new InvalidOperationException($"Mesh2D {ID} was destroyed.");
        throw new ArgumentException($"An index is outside the {positions.Length} vertices.", nameof(indices));
    }

    /// <summary>
    /// Copies the geometry into caller-owned buffers without allocating. Each non-empty span must hold exactly
    /// <see cref="VertexCount"/> elements, and <paramref name="indices"/> exactly <c>TriangleCount * 3</c>; pass empty spans to skip a stream.
    /// </summary>
    /// <exception cref="ArgumentException">A span has the wrong length.</exception>
    /// <exception cref="InvalidOperationException">The mesh was destroyed.</exception>
    public void GetData(Span<Vector2> positions, Span<int> indices, Span<Color> colors = default, Span<Vector2> uvs = default)
    {
        Span<float> info = stackalloc float[InternalCalls.Mesh2DInfoValueCount];
        if (!InternalCalls.Mesh2D_GetInfo(ID, info))
            throw new InvalidOperationException($"Mesh2D {ID} was destroyed.");
        int vertexCount = (int)info[0];
        int indexCount = (int)info[1] * 3;
        RequireLength(positions.Length, vertexCount, nameof(positions));
        RequireLength(colors.Length, vertexCount, nameof(colors));
        RequireLength(uvs.Length, vertexCount, nameof(uvs));
        RequireLength(indices.Length, indexCount, nameof(indices));
        InternalCalls.Mesh2D_GetData(ID, MemoryMarshal.Cast<Vector2, float>(positions), MemoryMarshal.Cast<Vector2, float>(uvs),
            MemoryMarshal.Cast<Color, float>(colors), vertexCount, MemoryMarshal.Cast<int, uint>(indices));
    }

    /// <summary>Vertex positions in the entity's frame (a new array per call).</summary>
    public Vector2[] GetVertices() { var v = new Vector2[VertexCount]; GetData(v, Span<int>.Empty); return v; }
    public Color[] GetColors() { var c = new Color[VertexCount]; GetData(Span<Vector2>.Empty, Span<int>.Empty, c); return c; }
    public Vector2[] GetUVs() { var uv = new Vector2[VertexCount]; GetData(Span<Vector2>.Empty, Span<int>.Empty, default, uv); return uv; }
    /// <summary>Triangle list, three vertex indices per triangle.</summary>
    public int[] GetIndices() { var i = new int[TriangleCount * 3]; GetData(Span<Vector2>.Empty, i); return i; }

    private static void RequireLength(int length, int expected, string name)
    {
        if (length != 0 && length != expected)
            throw new ArgumentException($"Expected {expected} elements, got {length}.", name);
    }

    /// <summary>False once the mesh was destroyed (or Play mode ended).</summary>
    public bool IsValid => ID != 0 && InternalCalls.Mesh2D_GetInfo(ID, Span<float>.Empty);

    public int VertexCount => (int)Read()[0];
    public int TriangleCount => (int)Read()[1];
    /// <summary>Bounds of the positions in the entity's frame.</summary>
    public Vector2 BoundsMin { get { var v = Read(); return new Vector2(v[2], v[3]); } }
    public Vector2 BoundsMax { get { var v = Read(); return new Vector2(v[4], v[5]); } }

    /// <summary>Removes all geometry; renderers using the mesh draw nothing until the next <see cref="SetData"/>.</summary>
    public void Clear() => SetData(ReadOnlySpan<Vector2>.Empty, ReadOnlySpan<int>.Empty);

    /// <summary>Frees the mesh. Renderers still referencing it draw nothing.</summary>
    public void Destroy() => InternalCalls.Mesh2D_Destroy(ID);

    private float[] Read()
    {
        var values = new float[InternalCalls.Mesh2DInfoValueCount];
        InternalCalls.Mesh2D_GetInfo(ID, values);
        return values;
    }

    public bool Equals(Mesh2D? other) => other is not null && other.ID == ID;
    public override bool Equals(object? obj) => obj is Mesh2D other && Equals(other);
    public override int GetHashCode() => ID.GetHashCode();
    public static bool operator ==(Mesh2D? a, Mesh2D? b) => a is null ? b is null : a.Equals(b);
    public static bool operator !=(Mesh2D? a, Mesh2D? b) => !(a == b);
}
