using System.Runtime.InteropServices;
using Funke.Components;

namespace Funke.Native;

/// <summary>
/// Direct view of a Mesh Renderer 2D for Scene.QueryRef, IJobQuery jobs and command buffers. Field names and order are
/// part of the native layout contract checked at startup. Changes take effect at the next render.
/// </summary>
[StructLayout(LayoutKind.Sequential)]
public struct NativeMeshRenderer2D : IComponent
{
    public NativeMeshRenderer2D() { }

    /// <summary><see cref="Mesh2D.ID"/> of the drawn mesh; 0 draws nothing.</summary>
    public ulong Mesh;
    /// <summary>Texture asset GUID sampled with the vertex UVs; 0 = white.</summary>
    public ulong Texture;
    /// <summary>Multiplies the vertex colors.</summary>
    public Color Color = new(1f, 1f, 1f, 1f);
    public short SortingOrder;
    public byte SortingLayer;

    internal const string NativeName = "Mesh Renderer 2D";
}
