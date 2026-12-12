using System.Runtime.InteropServices;
using Funke.Components;

namespace Funke.Native;

/// <summary>
/// Direct view of an entity's Transform 3D storage for <c>Scene.QueryRef</c>, jobs and command buffers.
/// <see cref="Position"/>, <see cref="Rotation"/> (Euler degrees) and <see cref="Scale"/> are local to the parent.
/// The world values come from the last transform update: local writes show up in them after the next one.
/// </summary>
/// <remarks>The native field contract is checked at startup. Writes need no dirty flag: the hierarchy pass compares the fields.</remarks>
[StructLayout(LayoutKind.Sequential)]
public struct NativeTransform3D : IComponent
{
    // WARNING: `default(NativeTransform3D)` bypasses this constructor: Scale = (0,0,0) and a zero world matrix.
    public NativeTransform3D() { }

    public Vector3 Position;
    /// <summary>Local rotation as Euler degrees (pitch, yaw, roll), as shown in the Inspector.</summary>
    public Vector3 Rotation;
    public Vector3 Scale = new(1f, 1f, 1f);

    // Written by the transform hierarchy pass; a script write would be overwritten there.
    private Matrix4Columns m_WorldMatrix = Matrix4Columns.Identity;

    internal const string NativeName = "Transform 3D";

    /// <summary>Local rotation as a quaternion; converted to and from <see cref="Rotation"/>.</summary>
    public Quaternion LocalRotation
    {
        readonly get => Quaternion.Euler(Rotation);
        set => Rotation = value.EulerAngles;
    }

    public readonly Vector3 WorldPosition => new(m_WorldMatrix.C3.X, m_WorldMatrix.C3.Y, m_WorldMatrix.C3.Z);

    // Right-handed, -Z forward (same convention as Transform3D).
    public readonly Vector3 Right   => Normalized(m_WorldMatrix.C0);
    public readonly Vector3 Up      => Normalized(m_WorldMatrix.C1);
    public readonly Vector3 Forward => -Normalized(m_WorldMatrix.C2);

    /// <summary>World scale without shear: the lengths of the world matrix axes.</summary>
    public readonly Vector3 LossyScale => new(Length(m_WorldMatrix.C0), Length(m_WorldMatrix.C1), Length(m_WorldMatrix.C2));

    /// <summary>Maps a point from this entity's local space to world space.</summary>
    public readonly Vector3 TransformPoint(Vector3 p)
    {
        ref readonly Matrix4Columns m = ref m_WorldMatrix;
        return new Vector3(
            m.C0.X * p.X + m.C1.X * p.Y + m.C2.X * p.Z + m.C3.X,
            m.C0.Y * p.X + m.C1.Y * p.Y + m.C2.Y * p.Z + m.C3.Y,
            m.C0.Z * p.X + m.C1.Z * p.Y + m.C2.Z * p.Z + m.C3.Z);
    }

    /// <summary>Maps a direction from local to world space (rotation and scale, no translation).</summary>
    public readonly Vector3 TransformDirection(Vector3 d)
    {
        ref readonly Matrix4Columns m = ref m_WorldMatrix;
        return new Vector3(
            m.C0.X * d.X + m.C1.X * d.Y + m.C2.X * d.Z,
            m.C0.Y * d.X + m.C1.Y * d.Y + m.C2.Y * d.Z,
            m.C0.Z * d.X + m.C1.Z * d.Y + m.C2.Z * d.Z);
    }

    /// <summary>Copies the world matrix (column-major, as the engine stores it) into 16 floats.</summary>
    public readonly void GetWorldMatrix(System.Span<float> columnMajor16)
    {
        if (columnMajor16.Length < 16) throw new System.ArgumentException("Needs 16 floats.", nameof(columnMajor16));
        MemoryMarshal.Cast<Matrix4Columns, float>(new System.ReadOnlySpan<Matrix4Columns>(in m_WorldMatrix)).CopyTo(columnMajor16);
    }

    public static NativeTransform3D FromPosition(Vector3 position) => new() { Position = position };
    public static NativeTransform3D FromPositionRotationScale(Vector3 position, Vector3 rotationDegrees, Vector3 scale) => new() {
        Position = position,
        Rotation = rotationDegrees,
        Scale = scale,
    };

    private static float Length(in Vector4 v) => Mathf.Sqrt(v.X * v.X + v.Y * v.Y + v.Z * v.Z);
    private static Vector3 Normalized(in Vector4 v)
    {
        float length = Length(v);
        return length > 0f ? new Vector3(v.X / length, v.Y / length, v.Z / length) : Vector3.Zero;
    }
}

// Column-major 4x4 matching glm::mat4; field names are part of the native layout contract.
[StructLayout(LayoutKind.Sequential)]
internal struct Matrix4Columns
{
    public Vector4 C0, C1, C2, C3;

    internal static Matrix4Columns Identity => new() {
        C0 = new Vector4(1f, 0f, 0f, 0f),
        C1 = new Vector4(0f, 1f, 0f, 0f),
        C2 = new Vector4(0f, 0f, 1f, 0f),
        C3 = new Vector4(0f, 0f, 0f, 1f),
    };
}
