using System.Runtime.InteropServices;
using Funke.Components;

namespace Funke.Native;

/// <summary>
/// Direct view of an entity's Transform 2D storage for <c>Scene.QueryRef</c>, jobs and command buffers.
/// <see cref="Position"/>, <see cref="Rotation"/> and <see cref="Scale"/> are world values, the <c>Local*</c> properties
/// are relative to the parent; under a parent both behave like <c>Transform2D</c>.
/// </summary>
/// <remarks>
/// The view has no access to the parent. A write keeps the entity's relation to its parent as the current world and
/// local values describe it, which holds after a transform update and after writes through this view. A write right
/// after another API changed only the local values of this entity, or while the parent moved this frame, uses the
/// parent pose of the last update, like a world write through <c>Transform2D</c> does. When a local scale axis is 0
/// the parent's scale on that axis cannot be recovered and counts as 1.
/// The native field contract is checked at startup.
/// </remarks>
[StructLayout(LayoutKind.Sequential)]
public struct NativeTransform2D : IComponent
{
    // WARNING: `default(NativeTransform2D)` bypasses this constructor — Scale=(0,0). Use ecb.CreateEntityWith<> instead of ecb.AddComponent<>(e, default).
    public NativeTransform2D() { }

    private Vector2 m_Position;
    private Vector2 m_Scale = new(1f, 1f);
    private float  m_RotationRadians;

    private Vector2 m_LocalPosition;
    private Vector2 m_LocalScale = new(1f, 1f);
    private float  m_LocalRotationRadians;

    // m_Dirty defaults true to match C++ Transform2DComponent.hpp; m_OwnerScene/m_OwnerEntity exist only to keep managed layout byte-identical to C++.
    [MarshalAs(UnmanagedType.U1)]
    private bool m_Dirty = true;
    private nint m_OwnerScene;
    private uint m_OwnerEntity;

    private const float k_MinScale = 0.00001f;

    // The parent pose implied by world = parent * local, using the hierarchy pass's composition.
    private readonly struct ParentPose
    {
        public readonly Vector2 Position;
        public readonly Vector2 Scale;
        public readonly float Rotation;
        public readonly bool IsIdentity;

        public ParentPose(in NativeTransform2D t)
        {
            // Roots and identity parents: world equals local, so writes stay bit-identical to plain assignment.
            if (t.m_Position == t.m_LocalPosition && t.m_Scale == t.m_LocalScale && t.m_RotationRadians == t.m_LocalRotationRadians)
            {
                Position = Vector2.Zero;
                Scale = new Vector2(1f, 1f);
                Rotation = 0f;
                IsIdentity = true;
                return;
            }
            Rotation = t.m_RotationRadians - t.m_LocalRotationRadians;
            Scale = new Vector2(
                Mathf.Abs(t.m_LocalScale.X) > k_MinScale ? t.m_Scale.X / t.m_LocalScale.X : 1f,
                Mathf.Abs(t.m_LocalScale.Y) > k_MinScale ? t.m_Scale.Y / t.m_LocalScale.Y : 1f);
            Position = t.m_Position - Rotate(new Vector2(t.m_LocalPosition.X * Scale.X, t.m_LocalPosition.Y * Scale.Y), Rotation);
            IsIdentity = false;
        }

        public Vector2 PointToWorld(Vector2 local) =>
            IsIdentity ? local : Position + Rotate(new Vector2(local.X * Scale.X, local.Y * Scale.Y), Rotation);

        public Vector2 PointToLocal(Vector2 world)
        {
            if (IsIdentity) return world;
            Vector2 local = Rotate(world - Position, -Rotation);
            if (Mathf.Abs(Scale.X) > k_MinScale) local.X /= Scale.X;
            if (Mathf.Abs(Scale.Y) > k_MinScale) local.Y /= Scale.Y;
            return local;
        }

        private static Vector2 Rotate(Vector2 v, float radians)
        {
            if (radians == 0f) return v;
            float c = Mathf.Cos(radians), s = Mathf.Sin(radians);
            return new Vector2(c * v.X - s * v.Y, s * v.X + c * v.Y);
        }
    }

    /// <summary>World position. Under a parent the local position is updated to match.</summary>
    public Vector2 Position
    {
        readonly get => m_Position;
        set
        {
            var parent = new ParentPose(this);
            m_Position = value;
            m_LocalPosition = parent.PointToLocal(value);
            m_Dirty = true;
        }
    }

    /// <summary>World scale. Under a parent the local scale is updated to match.</summary>
    public Vector2 Scale
    {
        readonly get => m_Scale;
        set
        {
            var parent = new ParentPose(this);
            m_Scale = value;
            m_LocalScale = parent.IsIdentity ? value : new Vector2(
                Mathf.Abs(parent.Scale.X) > k_MinScale ? value.X / parent.Scale.X : value.X,
                Mathf.Abs(parent.Scale.Y) > k_MinScale ? value.Y / parent.Scale.Y : value.Y);
            m_Dirty = true;
        }
    }

    /// <summary>Position relative to the parent. The world position is updated to match.</summary>
    public Vector2 LocalPosition
    {
        readonly get => m_LocalPosition;
        set
        {
            var parent = new ParentPose(this);
            m_LocalPosition = value;
            m_Position = parent.PointToWorld(value);
            m_Dirty = true;
        }
    }

    /// <summary>Scale relative to the parent. The world scale is updated to match.</summary>
    public Vector2 LocalScale
    {
        readonly get => m_LocalScale;
        set
        {
            var parent = new ParentPose(this);
            m_LocalScale = value;
            m_Scale = parent.IsIdentity ? value : new Vector2(parent.Scale.X * value.X, parent.Scale.Y * value.Y);
            m_Dirty = true;
        }
    }

    public bool Dirty
    {
        readonly get => m_Dirty;
        set => m_Dirty = value;
    }

    /// <summary>World rotation in degrees. Under a parent the local rotation is updated to match.</summary>
    public float Rotation
    {
        readonly get => m_RotationRadians * Mathf.Rad2Deg;
        set
        {
            float parentRotation = m_RotationRadians - m_LocalRotationRadians;
            m_RotationRadians = value * Mathf.Deg2Rad;
            m_LocalRotationRadians = parentRotation == 0f ? m_RotationRadians : m_RotationRadians - parentRotation;
            m_Dirty = true;
        }
    }

    /// <summary>Rotation relative to the parent in degrees. The world rotation is updated to match.</summary>
    public float LocalRotation
    {
        readonly get => m_LocalRotationRadians * Mathf.Rad2Deg;
        set
        {
            float parentRotation = m_RotationRadians - m_LocalRotationRadians;
            m_LocalRotationRadians = value * Mathf.Deg2Rad;
            m_RotationRadians = parentRotation == 0f ? m_LocalRotationRadians : parentRotation + m_LocalRotationRadians;
            m_Dirty = true;
        }
    }

    // Direction vectors derived from world Rotation (0 degrees -> Up = (0, 1)).
    public readonly Vector2 Up    => new(-Mathf.Sin(m_RotationRadians), Mathf.Cos(m_RotationRadians));
    public readonly Vector2 Down  => -Up;
    public readonly Vector2 Right => new(Mathf.Cos(m_RotationRadians),  Mathf.Sin(m_RotationRadians));
    public readonly Vector2 Left  => -Right;

    public readonly float RotationDegrees => Rotation;

    // Native serialized/display name used by the binding layer to find this
    // component's pool.
    internal const string NativeName = "Transform 2D";

    public static NativeTransform2D FromPosition(Vector2 position) => new() { Position = position };
    public static NativeTransform2D FromScale(Vector2 scale) => new() { Scale = scale };
    public static NativeTransform2D FromRotation(float rotationDegrees) => new() { Rotation = rotationDegrees };
    public static NativeTransform2D FromPositionScaleRotation(Vector2 position, Vector2 scale, float rotationDegrees) => new() {
        Position = position,
        Scale = scale,
        Rotation = rotationDegrees
    };

    public void SetPosition(Vector2 position)
    {
        Position = position;
    }
    public void SetScale(float scale)
    {
        Scale = new Vector2(scale, scale);
    }
    public void SetRotation(float rotationDegrees)
    {
        Rotation = rotationDegrees;
    }
}
