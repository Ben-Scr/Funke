using System;
using Funke.Interop;

namespace Funke;

/// <summary>How <see cref="Rigidbody3D.AddForce"/> interprets its vector.</summary>
public enum ForceMode3D
{
    /// <summary>Continuous force (mass * distance / time²), applied over the next physics step.</summary>
    Force = 0,
    /// <summary>Instant impulse (mass * distance / time).</summary>
    Impulse = 1,
    /// <summary>Continuous acceleration, independent of mass.</summary>
    Acceleration = 2,
    /// <summary>Instant velocity change, independent of mass.</summary>
    VelocityChange = 3,
}

// Values must match the native CapsuleAxis (serialized as int).
public enum CapsuleDirection
{
    X = 0,
    Y = 1,
    Z = 2,
}

/// <summary>Per-axis movement locks of a <see cref="Rigidbody3D"/>.</summary>
[Flags]
public enum RigidbodyConstraints3D
{
    None = 0,
    FreezePositionX = 1 << 0,
    FreezePositionY = 1 << 1,
    FreezePositionZ = 1 << 2,
    FreezeRotationX = 1 << 3,
    FreezeRotationY = 1 << 4,
    FreezeRotationZ = 1 << 5,
    FreezePosition = FreezePositionX | FreezePositionY | FreezePositionZ,
    FreezeRotation = FreezeRotationX | FreezeRotationY | FreezeRotationZ,
    FreezeAll = FreezePosition | FreezeRotation,
}

// ── Rigidbody3D ─────────────────────────────────────────────────────

/// <summary>
/// Simulates the entity with Jolt Physics. Colliders on this entity and on child entities without their own
/// Rigidbody3D form its shape. Velocities and forces only take effect in play mode.
/// </summary>
public unsafe class Rigidbody3D : Component
{
    // Packed layout documented in ScriptBindingsPhysics3D.cpp.
    private const int k_ValueCount = 7;

    private float Read(int index)
    {
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.Rigidbody3D_Get(RequireComponent<Rigidbody3D>(), values, k_ValueCount);
        return values[index];
    }

    private void Write(int index, float value)
    {
        ulong id = RequireComponent<Rigidbody3D>();
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.Rigidbody3D_Get(id, values, k_ValueCount);
        values[index] = value;
        NativeCallbacks.Bindings.Rigidbody3D_Set(id, values, k_ValueCount);
    }

    public BodyType BodyType
    {
        get => (BodyType)(int)Read(0);
        set => Write(0, (int)value);
    }

    public float Mass
    {
        get => Read(1);
        set => Write(1, value);
    }

    public float LinearDrag
    {
        get => Read(2);
        set => Write(2, value);
    }

    public float AngularDrag
    {
        get => Read(3);
        set => Write(3, value);
    }

    public float GravityScale
    {
        get => Read(4);
        set => Write(4, value);
    }

    /// <summary>Sweeps the body between steps so fast objects don't pass through thin colliders.</summary>
    public bool ContinuousCollision
    {
        get => Read(5) != 0.0f;
        set => Write(5, value ? 1.0f : 0.0f);
    }

    public RigidbodyConstraints3D Constraints
    {
        get => (RigidbodyConstraints3D)(int)Read(6);
        set => Write(6, (int)value);
    }

    public Vector3 LinearVelocity
    {
        get => ReadVelocity(0);
        set => NativeCallbacks.Bindings.Rigidbody3D_SetVelocity(RequireComponent<Rigidbody3D>(), 0, value.X, value.Y, value.Z);
    }

    /// <summary>Angular velocity in radians per second.</summary>
    public Vector3 AngularVelocity
    {
        get => ReadVelocity(1);
        set => NativeCallbacks.Bindings.Rigidbody3D_SetVelocity(RequireComponent<Rigidbody3D>(), 1, value.X, value.Y, value.Z);
    }

    public bool IsSleeping => NativeCallbacks.Bindings.Rigidbody3D_IsSleeping(RequireComponent<Rigidbody3D>()) != 0;

    public void AddForce(Vector3 force, ForceMode3D mode = ForceMode3D.Force)
        => NativeCallbacks.Bindings.Rigidbody3D_AddForce(RequireComponent<Rigidbody3D>(), 0, (int)mode, force.X, force.Y, force.Z, 0, 0, 0);

    public void AddForceAtPosition(Vector3 force, Vector3 worldPosition, ForceMode3D mode = ForceMode3D.Force)
        => NativeCallbacks.Bindings.Rigidbody3D_AddForce(RequireComponent<Rigidbody3D>(), 1, (int)mode, force.X, force.Y, force.Z, worldPosition.X, worldPosition.Y, worldPosition.Z);

    public void AddTorque(Vector3 torque, ForceMode3D mode = ForceMode3D.Force)
        => NativeCallbacks.Bindings.Rigidbody3D_AddForce(RequireComponent<Rigidbody3D>(), 2, (int)mode, torque.X, torque.Y, torque.Z, 0, 0, 0);

    public void WakeUp() => NativeCallbacks.Bindings.Rigidbody3D_SetSleeping(RequireComponent<Rigidbody3D>(), 0);
    public void Sleep() => NativeCallbacks.Bindings.Rigidbody3D_SetSleeping(RequireComponent<Rigidbody3D>(), 1);

    private Vector3 ReadVelocity(int angular)
    {
        float x, y, z;
        NativeCallbacks.Bindings.Rigidbody3D_GetVelocity(RequireComponent<Rigidbody3D>(), angular, &x, &y, &z);
        return new Vector3(x, y, z);
    }
}

// ── Colliders ───────────────────────────────────────────────────────

/// <summary>Shared settings of every 3D collider. Sizes are local; the entity's scale applies on top.</summary>
public abstract unsafe class Collider3D : Component
{
    // Packed layout documented in ScriptBindingsPhysics3D.cpp.
    private const int k_ValueCount = 9;

    private protected abstract int Kind { get; }
    private protected abstract ulong RequireSelf();

    private protected float Read(int index)
    {
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.Collider3D_Get(RequireSelf(), Kind, values, k_ValueCount);
        return values[index];
    }

    private protected void Write(int index, float value)
    {
        ulong id = RequireSelf();
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.Collider3D_Get(id, Kind, values, k_ValueCount);
        values[index] = value;
        NativeCallbacks.Bindings.Collider3D_Set(id, Kind, values, k_ValueCount);
    }

    private protected Vector3 ReadVector(int index) => new(Read(index), Read(index + 1), Read(index + 2));

    private protected void WriteVector(int index, Vector3 value)
    {
        ulong id = RequireSelf();
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.Collider3D_Get(id, Kind, values, k_ValueCount);
        values[index] = value.X;
        values[index + 1] = value.Y;
        values[index + 2] = value.Z;
        NativeCallbacks.Bindings.Collider3D_Set(id, Kind, values, k_ValueCount);
    }

    /// <summary>Shape offset in the entity's local space.</summary>
    public Vector3 Center
    {
        get => ReadVector(0);
        set => WriteVector(0, value);
    }

    /// <summary>Reports OnTrigger*3D overlaps instead of colliding. A body is a trigger only when all of its colliders are.</summary>
    public bool IsTrigger
    {
        get => Read(3) != 0.0f;
        set => Write(3, value ? 1.0f : 0.0f);
    }

    public float Friction
    {
        get => Read(4);
        set => Write(4, value);
    }

    /// <summary>Restitution, 0 (no bounce) to 1.</summary>
    public float Bounciness
    {
        get => Read(5);
        set => Write(5, value);
    }
}

public class BoxCollider3D : Collider3D
{
    private protected override int Kind => 0;
    private protected override ulong RequireSelf() => RequireComponent<BoxCollider3D>();

    public Vector3 Size
    {
        get => ReadVector(6);
        set => WriteVector(6, value);
    }
}

public class SphereCollider3D : Collider3D
{
    private protected override int Kind => 1;
    private protected override ulong RequireSelf() => RequireComponent<SphereCollider3D>();

    public float Radius
    {
        get => Read(6);
        set => Write(6, value);
    }
}

public class CapsuleCollider3D : Collider3D
{
    private protected override int Kind => 2;
    private protected override ulong RequireSelf() => RequireComponent<CapsuleCollider3D>();

    public float Radius
    {
        get => Read(6);
        set => Write(6, value);
    }

    /// <summary>End to end, including both hemispheres.</summary>
    public float Height
    {
        get => Read(7);
        set => Write(7, value);
    }

    public CapsuleDirection Direction
    {
        get => (CapsuleDirection)(int)Read(8);
        set => Write(8, (int)value);
    }
}

public class MeshCollider3D : Collider3D
{
    private protected override int Kind => 3;
    private protected override ulong RequireSelf() => RequireComponent<MeshCollider3D>();

    /// <summary>Collide with the mesh of this entity's MeshRenderer instead of <see cref="Mesh"/>.</summary>
    public bool UseMeshRenderer
    {
        get => Read(6) != 0.0f;
        set => Write(6, value ? 1.0f : 0.0f);
    }

    public PrimitiveMesh Mesh
    {
        get => (PrimitiveMesh)(int)Read(7);
        set => Write(7, (int)value);
    }

    /// <summary>A mesh asset (.obj) used instead of <see cref="Mesh"/> when <see cref="UseMeshRenderer"/> is off.</summary>
    public global::Funke.Mesh? CustomMesh
    {
        get => global::Funke.Mesh.FromAssetUUID(InternalCalls.MeshCollider3D_GetCustomMesh(RequireSelf()));
        set => InternalCalls.MeshCollider3D_SetCustomMesh(RequireSelf(), value?.UUID ?? 0);
    }

    /// <summary>Use the convex hull. Required on dynamic bodies; a concave mesh only collides as static or kinematic.</summary>
    public bool Convex
    {
        get => Read(8) != 0.0f;
        set => Write(8, value ? 1.0f : 0.0f);
    }
}

// ── CharacterController3D ───────────────────────────────────────────

/// <summary>
/// Moves an upright capsule with collision, slopes and steps in the fixed physics step (Jolt CharacterVirtual).
/// Call <see cref="Move"/> with the walking velocity (any frame, it persists) and <see cref="Jump"/>; the controller adds
/// <see cref="Funke.Physics.Physics3D.Gravity"/> × <see cref="GravityScale"/> itself. It drives only the entity's
/// position; rotate the entity yourself. Sizes are world units: the entity's scale does not apply.
/// </summary>
public unsafe class CharacterController3D : Component
{
    // Packed layouts documented in ScriptBindingsPhysics3D.cpp.
    private const int k_ValueCount = 12;
    private const int k_StateCount = 9;

    private float Read(int index)
    {
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.CharacterController3D_Get(RequireComponent<CharacterController3D>(), values, k_ValueCount);
        return values[index];
    }

    private void Write(int index, float value)
    {
        ulong id = RequireComponent<CharacterController3D>();
        float* values = stackalloc float[k_ValueCount];
        NativeCallbacks.Bindings.CharacterController3D_Get(id, values, k_ValueCount);
        values[index] = value;
        NativeCallbacks.Bindings.CharacterController3D_Set(id, values, k_ValueCount);
    }

    private int ReadState(float* values) => NativeCallbacks.Bindings.CharacterController3D_GetState(RequireComponent<CharacterController3D>(), values, k_StateCount);

    public float Radius
    {
        get => Read(0);
        set => Write(0, value);
    }

    /// <summary>End to end, caps included (at least 2 × <see cref="Radius"/>).</summary>
    public float Height
    {
        get => Read(1);
        set => Write(1, value);
    }

    /// <summary>Capsule centre relative to the entity origin; the default (0, Height/2, 0) puts the origin at the feet.</summary>
    public Vector3 Center
    {
        get
        {
            float* values = stackalloc float[k_ValueCount];
            NativeCallbacks.Bindings.CharacterController3D_Get(RequireComponent<CharacterController3D>(), values, k_ValueCount);
            return new Vector3(values[2], values[3], values[4]);
        }
        set
        {
            ulong id = RequireComponent<CharacterController3D>();
            float* values = stackalloc float[k_ValueCount];
            NativeCallbacks.Bindings.CharacterController3D_Get(id, values, k_ValueCount);
            values[2] = value.X; values[3] = value.Y; values[4] = value.Z;
            NativeCallbacks.Bindings.CharacterController3D_Set(id, values, k_ValueCount);
        }
    }

    /// <summary>Steepest walkable slope in degrees; steeper ground blocks walking up and is slid down.</summary>
    public float MaxSlope
    {
        get => Read(5);
        set => Write(5, value);
    }

    /// <summary>Highest step walked up without jumping; also how far it snaps down to follow descending ground.</summary>
    public float StepHeight
    {
        get => Read(6);
        set => Write(6, value);
    }

    public float SkinWidth
    {
        get => Read(7);
        set => Write(7, value);
    }

    public float GravityScale
    {
        get => Read(8);
        set => Write(8, value);
    }

    /// <summary>Render between the last two physics steps (smooth at any frame rate, one step of latency).</summary>
    public bool Interpolate
    {
        get => Read(9) != 0.0f;
        set => Write(9, value ? 1.0f : 0.0f);
    }

    /// <summary>
    /// Puts a solid capsule into the physics world, so raycasts, shape casts, triggers, dynamic bodies and other controllers
    /// meet the character (default off). Its own queries then need the entity as the ignored one.
    /// </summary>
    public bool HasBody
    {
        get => Read(10) != 0.0f;
        set => Write(10, value ? 1.0f : 0.0f);
    }

    /// <summary>Largest force in newtons it pushes dynamic bodies with; 0 (default) = they block it like walls.</summary>
    public float PushStrength
    {
        get => Read(11);
        set => Write(11, value);
    }

    /// <summary>
    /// Sets the walking velocity in world space (m/s) used from the next fixed step on, until changed. The vertical
    /// part is ignored: gravity and <see cref="Jump"/> own it. Pass zero to stop.
    /// </summary>
    public void Move(Vector3 velocity)
        => NativeCallbacks.Bindings.CharacterController3D_Move(RequireComponent<CharacterController3D>(), velocity.X, velocity.Y, velocity.Z);

    /// <summary>The walking velocity last set with <see cref="Move"/>.</summary>
    public Vector3 MoveVelocity
    {
        get
        {
            float* values = stackalloc float[k_StateCount];
            ReadState(values);
            return new Vector3(values[6], values[7], values[8]);
        }
    }

    /// <summary>
    /// Leaves the ground with <paramref name="speed"/> (m/s upward) in the next fixed step. Returns false, and does
    /// nothing, when the controller was not grounded after the last step.
    /// </summary>
    public bool Jump(float speed)
        => NativeCallbacks.Bindings.CharacterController3D_Jump(RequireComponent<CharacterController3D>(), speed) != 0;

    /// <summary>Standing on walkable ground (not steeper than <see cref="MaxSlope"/>) after the last physics step.</summary>
    public bool IsGrounded
    {
        get
        {
            float* values = stackalloc float[k_StateCount];
            return (ReadState(values) & 1) != 0;
        }
    }

    /// <summary>Touching ground steeper than <see cref="MaxSlope"/> (sliding) after the last physics step.</summary>
    public bool IsOnSteepGround
    {
        get
        {
            float* values = stackalloc float[k_StateCount];
            return (ReadState(values) & 2) != 0;
        }
    }

    /// <summary>The velocity the controller actually moved with in the last physics step (m/s).</summary>
    public Vector3 Velocity
    {
        get
        {
            float* values = stackalloc float[k_StateCount];
            ReadState(values);
            return new Vector3(values[0], values[1], values[2]);
        }
    }

    /// <summary>Normal of the supporting ground, zero while in the air.</summary>
    public Vector3 GroundNormal
    {
        get
        {
            float* values = stackalloc float[k_StateCount];
            ReadState(values);
            return new Vector3(values[3], values[4], values[5]);
        }
    }
}

/// <summary>
/// Shared part of the 3D joints. Body A is the body holding this entity (its Rigidbody3D or collider, or a Rigidbody3D
/// ancestor); <see cref="ConnectedBody"/> is body B, or the world when null. The joint is built during play once both bodies
/// exist and rebuilt on the next physics step when a body is recreated or <see cref="ConnectedBody"/>, the anchors,
/// <see cref="CollideConnected"/>, the hinge axis or <see cref="DistanceJoint3D.AutoConfigureDistance"/> change.
/// Lengths in meters, angles in radians.
/// </summary>
public abstract unsafe class Joint3D : Component
{
    // Matches the kind argument of the native Joint3D_* bindings (JointKind3D).
    private protected abstract int Kind { get; }
    private protected abstract int ValueCount { get; }
    private protected abstract ulong RequireSelf();

    private const int k_MaxValues = 17;
    private const int k_StateCount = 11;

    private protected float Get(int index)
    {
        float* values = stackalloc float[k_MaxValues];
        NativeCallbacks.Bindings.Joint3D_Get(RequireSelf(), Kind, values, ValueCount);
        return values[index];
    }

    private protected void Set(int index, float a) => Set(index, 1, a, 0, 0);
    private protected void Set(int index, Vector3 v) => Set(index, 3, v.X, v.Y, v.Z);

    private void Set(int index, int count, float a, float b, float c)
    {
        ulong id = RequireSelf();
        float* values = stackalloc float[k_MaxValues];
        NativeCallbacks.Bindings.Joint3D_Get(id, Kind, values, ValueCount);
        values[index] = a;
        if (count > 1) { values[index + 1] = b; values[index + 2] = c; }
        NativeCallbacks.Bindings.Joint3D_Set(id, Kind, values, ValueCount);
    }

    private protected Vector3 GetVector(int index) => new(Get(index), Get(index + 1), Get(index + 2));

    private protected float State(int index)
    {
        float* state = stackalloc float[k_StateCount];
        NativeCallbacks.Bindings.Joint3D_GetState(RequireSelf(), Kind, state, k_StateCount);
        return state[index];
    }

    private protected Vector3 StateVector(int index)
    {
        float* state = stackalloc float[k_StateCount];
        NativeCallbacks.Bindings.Joint3D_GetState(RequireSelf(), Kind, state, k_StateCount);
        return new Vector3(state[index], state[index + 1], state[index + 2]);
    }

    /// <summary>Body B. Null attaches the joint to the world.</summary>
    public Entity? ConnectedBody
    {
        get
        {
            ulong id = NativeCallbacks.Bindings.Joint3D_GetConnectedBody(RequireSelf(), Kind);
            return id != 0 ? Entity.FromID(id) : null;
        }
        set => NativeCallbacks.Bindings.Joint3D_SetConnectedBody(RequireSelf(), Kind, value?.ID ?? 0);
    }

    /// <summary>Joint point in this entity's local frame, in meters (rotated with the entity, not scaled).</summary>
    public Vector3 Anchor { get => GetVector(0); set => Set(0, value); }

    /// <summary>Joint point in <see cref="ConnectedBody"/>'s local frame (world space without one). Used only when <see cref="AutoConfigureConnectedAnchor"/> is off.</summary>
    public Vector3 ConnectedAnchor { get => GetVector(3); set => Set(3, value); }

    /// <summary>Pins the connected anchor where <see cref="Anchor"/> is when the joint is built.</summary>
    public bool AutoConfigureConnectedAnchor { get => Get(6) != 0f; set => Set(6, value ? 1f : 0f); }

    /// <summary>Lets the two jointed bodies collide with each other (off by default).</summary>
    public bool CollideConnected { get => Get(7) != 0f; set => Set(7, value ? 1f : 0f); }

    /// <summary>True once the Jolt constraint exists (during play, with both bodies present).</summary>
    public bool IsCreated => State(0) != 0f;

    /// <summary>World-space force in newtons the joint applied to this entity's body (body A) in the last physics step.</summary>
    public Vector3 ReactionForce => StateVector(1);
}

/// <summary>Glues body B to body A in their relative pose when the joint is built.</summary>
public sealed class FixedJoint3D : Joint3D
{
    private protected override int Kind => 0;
    private protected override int ValueCount => 8;
    private protected override ulong RequireSelf() => RequireComponent<FixedJoint3D>();

    /// <summary>World-space torque in newton-meters the joint applied to this entity's body (body A) in the last physics step.</summary>
    public Vector3 ReactionTorque => StateVector(4);
}

/// <summary>
/// Body B turns around <see cref="Axis"/> through the anchor, e.g. a door on its frame. Angles in radians, counted from the
/// pose the bodies had when the joint was built; the limits stay within -π..0 and 0..π.
/// </summary>
public sealed class HingeJoint3D : Joint3D
{
    private protected override int Kind => 1;
    private protected override int ValueCount => 17;
    private protected override ulong RequireSelf() => RequireComponent<HingeJoint3D>();

    /// <summary>Hinge axis in this entity's local frame.</summary>
    public Vector3 Axis { get => GetVector(8); set => Set(8, value); }
    public bool EnableLimit { get => Get(11) != 0f; set => Set(11, value ? 1f : 0f); }
    /// <summary>Radians, clamped to -π..0.</summary>
    public float LowerAngle { get => Get(12); set => Set(12, value); }
    /// <summary>Radians, clamped to 0..π.</summary>
    public float UpperAngle { get => Get(13); set => Set(13, value); }
    public bool EnableMotor { get => Get(14) != 0f; set => Set(14, value ? 1f : 0f); }
    /// <summary>Target speed of body B relative to body A around <see cref="Axis"/>, in radians per second.</summary>
    public float MotorSpeed { get => Get(15); set => Set(15, value); }
    /// <summary>Newton-meters; 0 leaves the motor without strength.</summary>
    public float MaxMotorTorque { get => Get(16); set => Set(16, value); }

    /// <summary>Current angle in radians from the built pose.</summary>
    public float JointAngle => State(7);
    /// <summary>Radians per second of body B relative to body A around the axis.</summary>
    public float JointSpeed => State(8);
    /// <summary>Newton-meters the motor applied in the last physics step.</summary>
    public float MotorTorque => State(9);
}

/// <summary>
/// Keeps the anchors of body A and body B between <see cref="MinDistance"/> and <see cref="MaxDistance"/> meters apart: a rod
/// when they are equal, a rope when <see cref="MinDistance"/> is 0. <see cref="Joint3D.AutoConfigureConnectedAnchor"/> starts
/// off, so the connected anchor is used as given.
/// </summary>
public sealed class DistanceJoint3D : Joint3D
{
    private protected override int Kind => 2;
    private protected override int ValueCount => 13;
    private protected override ulong RequireSelf() => RequireComponent<DistanceJoint3D>();

    /// <summary>Takes <see cref="MaxDistance"/> from the anchors' distance when the joint is built; <see cref="MaxDistance"/> is then ignored.</summary>
    public bool AutoConfigureDistance { get => Get(8) != 0f; set => Set(8, value ? 1f : 0f); }
    public float MinDistance { get => Get(9); set => Set(9, value); }
    public float MaxDistance { get => Get(10); set => Set(10, value); }
    /// <summary>Hertz; 0 keeps the limits hard, above 0 they act as a spring.</summary>
    public float SpringFrequency { get => Get(11); set => Set(11, value); }
    /// <summary>Damping ratio of the spring; 1 is critical damping.</summary>
    public float SpringDamping { get => Get(12); set => Set(12, value); }

    /// <summary>Distance between the two anchors after the last physics step, in meters.</summary>
    public float CurrentDistance => State(10);
}
