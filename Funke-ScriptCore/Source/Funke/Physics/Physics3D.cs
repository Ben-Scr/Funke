using System;
using System.Runtime.InteropServices;
using Funke.Interop;

namespace Funke.Physics;

/// <summary>
/// A ray or shape-cast hit. For a shape cast, <see cref="Distance"/> is how far the shape travelled before touching,
/// <see cref="Point"/> lies on the hit collider and <see cref="Normal"/> points from that surface toward the cast shape.
/// Distance 0 means the shape already overlapped the collider at its start.
/// </summary>
[StructLayout(LayoutKind.Sequential)]
public readonly struct RaycastHit3D
{
    // Native code writes this layout in place (PackedHit3D in ScriptBindingsPhysics3D.cpp); keep the field order.
    private readonly ulong m_EntityID;
    private readonly Vector3 m_Point;
    private readonly Vector3 m_Normal;
    private readonly float m_Distance;

    internal RaycastHit3D(Entity entity, Vector3 point, Vector3 normal, float distance)
        : this(entity.ID, point, normal, distance) { }

    internal RaycastHit3D(ulong entityId, Vector3 point, Vector3 normal, float distance)
    {
        m_EntityID = entityId;
        m_Point = point;
        m_Normal = normal;
        m_Distance = distance;
    }

    /// <summary>The entity whose collider was hit (a child collider reports its own entity, not the Rigidbody3D's).</summary>
    public Entity Entity => Entity.FromID(m_EntityID);
    /// <summary>The hit entity's ID; reading it does not create an <see cref="Funke.Entity"/> wrapper.</summary>
    public ulong EntityID => m_EntityID;
    public Vector3 Point => m_Point;
    public Vector3 Normal => m_Normal;
    public float Distance => m_Distance;
}

/// <summary>A collider found by an overlap query.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly struct OverlapHit3D
{
    private readonly ulong m_EntityID;

    internal OverlapHit3D(ulong entityId) => m_EntityID = entityId;

    /// <summary>The entity owning the overlapping collider (a compound child reports itself).</summary>
    public Entity Entity => Entity.FromID(m_EntityID);
    public ulong EntityID => m_EntityID;
}

/// <summary>
/// Which colliders a 3D query considers. <c>default</c> means every layer, no triggers, nothing ignored.
/// Layers are matched against the body owner (the Rigidbody3D entity of a compound), like contacts.
/// </summary>
public readonly struct QueryFilter3D
{
    // Stored inverted so default(QueryFilter3D) selects every layer.
    private readonly ulong m_ExcludedMask;
    private readonly ulong m_IgnoreEntityID;

    public QueryFilter3D(PhysicsLayer layers, bool includeTriggers = false, Entity? ignore = null)
    {
        m_ExcludedMask = ~layers.Mask;
        IncludeTriggers = includeTriggers;
        m_IgnoreEntityID = ignore?.ID ?? 0;
    }

    /// <summary>Every layer, no triggers, nothing ignored.</summary>
    public static QueryFilter3D Default => default;

    public PhysicsLayer Layers => PhysicsLayer.FromMask(~m_ExcludedMask);
    public bool IncludeTriggers { get; }
    /// <summary>Colliders of the body holding this entity are skipped (pass your own entity to ignore yourself).</summary>
    public Entity? Ignore => m_IgnoreEntityID != 0 ? Entity.FromID(m_IgnoreEntityID) : null;
    internal ulong IgnoreEntityID => m_IgnoreEntityID;

    public QueryFilter3D WithTriggers(bool includeTriggers = true) => new(Layers, includeTriggers, Ignore);
    public QueryFilter3D Ignoring(Entity? entity) => new(Layers, IncludeTriggers, entity);

    public static implicit operator QueryFilter3D(PhysicsLayer layers) => new(layers);
}

/// <summary>
/// Outcome of a multi-hit query: <see cref="Count"/> results were written, <see cref="TotalHits"/> were found.
/// When the buffer was too small the nearest results are kept and <see cref="Overflowed"/> is true.
/// </summary>
public readonly struct QueryResult3D
{
    internal QueryResult3D(int count, int totalHits)
    {
        Count = count;
        TotalHits = totalHits;
    }

    public int Count { get; }
    public int TotalHits { get; }
    public bool Overflowed => TotalHits > Count;

    public static implicit operator int(QueryResult3D result) => result.Count;
}

/// <summary>Queries and settings of the active scene's 3D (Jolt) physics world. Only available in play mode.</summary>
public static unsafe class Physics3D
{
    private const int k_HitValueCount = 7;

    public static Vector3 Gravity
    {
        get
        {
            float x, y, z;
            NativeCallbacks.Bindings.Physics3D_GetGravity(&x, &y, &z);
            return new Vector3(x, y, z);
        }
        set => NativeCallbacks.Bindings.Physics3D_SetGravity(value.X, value.Y, value.Z);
    }

    /// <summary>Closest non-trigger collider along the ray.</summary>
    public static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit3D hit, float maxDistance = 1000.0f)
    {
        hit = default;
        if (maxDistance <= 0.0f || float.IsNaN(maxDistance) || direction.LengthSquared() <= Mathf.Epsilon * Mathf.Epsilon)
            return false;

        ulong entityId;
        float* values = stackalloc float[k_HitValueCount];
        if (NativeCallbacks.Bindings.Physics3D_Raycast(origin.X, origin.Y, origin.Z, direction.X, direction.Y, direction.Z,
                maxDistance, &entityId, values, k_HitValueCount) == 0)
            return false;

        hit = new RaycastHit3D(entityId, new Vector3(values[0], values[1], values[2]),
            new Vector3(values[3], values[4], values[5]), values[6]);
        return true;
    }

    /// <summary>Closest collider whose body owner intersects the mask; trigger inclusion is explicit.</summary>
    public static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit3D hit, PhysicsLayer layers,
        float maxDistance = 1000.0f, bool includeTriggers = false)
    {
        hit = default;
        if (layers.IsEmpty || !float.IsFinite(maxDistance) || maxDistance <= 0
            || !float.IsFinite(origin.X) || !float.IsFinite(origin.Y) || !float.IsFinite(origin.Z)
            || !float.IsFinite(direction.LengthSquared()) || direction.LengthSquared() <= Mathf.Epsilon * Mathf.Epsilon) return false;
        ulong id = 0;
        float* values = stackalloc float[k_HitValueCount];
        if (NativeCallbacks.Bindings.Physics3D_RaycastMasked(origin.X, origin.Y, origin.Z, direction.X, direction.Y, direction.Z,
            maxDistance, layers.Mask, includeTriggers ? 1 : 0, &id, values, k_HitValueCount) == 0) return false;
        hit = new RaycastHit3D(id, new Vector3(values[0], values[1], values[2]), new Vector3(values[3], values[4], values[5]), values[6]);
        return true;
    }

    public static bool Raycast(Ray ray, out RaycastHit3D hit, PhysicsLayer layers, float maxDistance = 1000.0f, bool includeTriggers = false)
        => Raycast(ray.Origin, ray.Direction, out hit, layers, maxDistance, includeTriggers);

    /// <summary>Tests overlap with at least one collider matching the body-owner mask.</summary>
    public static bool CheckSphere(Vector3 center, float radius, PhysicsLayer layers, bool includeTriggers = false)
        => !layers.IsEmpty && radius > 0 && float.IsFinite(radius)
        && float.IsFinite(center.X) && float.IsFinite(center.Y) && float.IsFinite(center.Z)
        && NativeCallbacks.Bindings.Physics3D_CheckSphere(center.X, center.Y, center.Z, radius, layers.Mask, includeTriggers ? 1 : 0) != 0;

    public static bool CheckSphere(Vector3 center, float radius) => CheckSphere(center, radius, PhysicsLayer.All);

    public static bool Raycast(Vector3 origin, Vector3 direction, float maxDistance = 1000.0f)
        => Raycast(origin, direction, out _, maxDistance);

    /// <summary>Closest non-trigger collider along the ray.</summary>
    public static bool Raycast(Ray ray, out RaycastHit3D hit, float maxDistance = 1000.0f)
        => Raycast(ray.Origin, ray.Direction, out hit, maxDistance);

    public static bool Raycast(Ray ray, float maxDistance = 1000.0f) => Raycast(ray.Origin, ray.Direction, out _, maxDistance);

    /// <summary>
    /// What is under a screen point (viewport pixels, origin top-left: <c>Input.MousePosition</c>, a touch position), seen
    /// through the camera at the screen point. False without a visible camera or hit.
    /// </summary>
    public static bool RaycastFromScreen(Vector2 screenPoint, out RaycastHit3D hit, float maxDistance = 1000.0f)
    {
        hit = default;
        Camera3D? camera = Camera3D.AtScreenPoint(screenPoint);
        return camera != null && Raycast(camera.ScreenPointToRay(screenPoint), out hit, maxDistance);
    }

    // ── Filtered casts and overlaps ──────────────────────────────
    // Native shape kinds and float layouts: ScriptBindingsPhysics3D.cpp DecodeQueryShape.
    private const int k_KindRay = 0, k_KindSphere = 1, k_KindCapsule = 2, k_KindBox = 3;
    private const int k_FlagTriggers = 1, k_FlagAllHits = 2;
    private const int k_ShapeFloats = 10;

    /// <summary>Closest collider along the ray that passes the filter (layers, triggers, an ignored body).</summary>
    public static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit3D hit, float maxDistance, QueryFilter3D filter)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        shape[0] = origin.X; shape[1] = origin.Y; shape[2] = origin.Z;
        return CastSingle(k_KindRay, shape, direction, maxDistance, filter, out hit);
    }

    /// <summary>
    /// Every collider along the ray, nearest first, at most one hit per collider. Writes into <paramref name="results"/>
    /// without allocating; check <see cref="QueryResult3D.Overflowed"/> to learn whether farther hits were dropped.
    /// </summary>
    public static QueryResult3D RaycastAll(Vector3 origin, Vector3 direction, Span<RaycastHit3D> results,
        float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        shape[0] = origin.X; shape[1] = origin.Y; shape[2] = origin.Z;
        return CastAll(k_KindRay, shape, direction, maxDistance, filter, results);
    }

    public static QueryResult3D RaycastAll(Ray ray, Span<RaycastHit3D> results, float maxDistance = 1000.0f, QueryFilter3D filter = default)
        => RaycastAll(ray.Origin, ray.Direction, results, maxDistance, filter);

    /// <summary>
    /// Sweeps a sphere from <paramref name="origin"/> along <paramref name="direction"/> and returns the first collider it
    /// touches. A collider the sphere already overlaps at the start is a hit with Distance 0 (the deepest one wins).
    /// </summary>
    public static bool SphereCast(Vector3 origin, float radius, Vector3 direction, out RaycastHit3D hit,
        float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteSphere(shape, origin, radius);
        return CastSingle(k_KindSphere, shape, direction, maxDistance, filter, out hit);
    }

    public static QueryResult3D SphereCastAll(Vector3 origin, float radius, Vector3 direction, Span<RaycastHit3D> results,
        float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteSphere(shape, origin, radius);
        return CastAll(k_KindSphere, shape, direction, maxDistance, filter, results);
    }

    /// <summary>
    /// Sweeps the capsule whose end spheres are centred on <paramref name="point1"/> and <paramref name="point2"/>.
    /// Starting overlaps are hits with Distance 0, as for <see cref="SphereCast(Vector3, float, Vector3, out RaycastHit3D, float, QueryFilter3D)"/>.
    /// </summary>
    public static bool CapsuleCast(Vector3 point1, Vector3 point2, float radius, Vector3 direction, out RaycastHit3D hit,
        float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteCapsule(shape, point1, point2, radius);
        return CastSingle(k_KindCapsule, shape, direction, maxDistance, filter, out hit);
    }

    public static QueryResult3D CapsuleCastAll(Vector3 point1, Vector3 point2, float radius, Vector3 direction, Span<RaycastHit3D> results,
        float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteCapsule(shape, point1, point2, radius);
        return CastAll(k_KindCapsule, shape, direction, maxDistance, filter, results);
    }

    /// <summary>Sweeps an oriented box (<paramref name="halfExtents"/> along its local axes). Starting overlaps are Distance 0 hits.</summary>
    public static bool BoxCast(Vector3 center, Vector3 halfExtents, Quaternion orientation, Vector3 direction, out RaycastHit3D hit,
        float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteBox(shape, center, halfExtents, orientation);
        return CastSingle(k_KindBox, shape, direction, maxDistance, filter, out hit);
    }

    public static QueryResult3D BoxCastAll(Vector3 center, Vector3 halfExtents, Quaternion orientation, Vector3 direction,
        Span<RaycastHit3D> results, float maxDistance = 1000.0f, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteBox(shape, center, halfExtents, orientation);
        return CastAll(k_KindBox, shape, direction, maxDistance, filter, results);
    }

    /// <summary>
    /// Colliders overlapping the sphere, one entry per collider entity in a stable (entity) order, not by distance.
    /// Pass an empty span to only count them.
    /// </summary>
    public static QueryResult3D OverlapSphere(Vector3 center, float radius, Span<OverlapHit3D> results, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteSphere(shape, center, radius);
        return Overlap(k_KindSphere, shape, filter, results);
    }

    public static QueryResult3D OverlapCapsule(Vector3 point1, Vector3 point2, float radius, Span<OverlapHit3D> results, QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteCapsule(shape, point1, point2, radius);
        return Overlap(k_KindCapsule, shape, filter, results);
    }

    public static QueryResult3D OverlapBox(Vector3 center, Vector3 halfExtents, Quaternion orientation, Span<OverlapHit3D> results,
        QueryFilter3D filter = default)
    {
        float* shape = stackalloc float[k_ShapeFloats];
        WriteBox(shape, center, halfExtents, orientation);
        return Overlap(k_KindBox, shape, filter, results);
    }

    /// <summary>True when any collider passing the filter overlaps the capsule.</summary>
    public static bool CheckCapsule(Vector3 point1, Vector3 point2, float radius, QueryFilter3D filter = default)
        => OverlapCapsule(point1, point2, radius, Span<OverlapHit3D>.Empty, filter).TotalHits > 0;

    /// <summary>True when any collider passing the filter overlaps the box.</summary>
    public static bool CheckBox(Vector3 center, Vector3 halfExtents, Quaternion orientation, QueryFilter3D filter = default)
        => OverlapBox(center, halfExtents, orientation, Span<OverlapHit3D>.Empty, filter).TotalHits > 0;

    private static void WriteSphere(float* shape, Vector3 center, float radius)
    {
        shape[0] = center.X; shape[1] = center.Y; shape[2] = center.Z; shape[3] = radius;
    }

    private static void WriteCapsule(float* shape, Vector3 point1, Vector3 point2, float radius)
    {
        shape[0] = point1.X; shape[1] = point1.Y; shape[2] = point1.Z;
        shape[3] = point2.X; shape[4] = point2.Y; shape[5] = point2.Z;
        shape[6] = radius;
    }

    private static void WriteBox(float* shape, Vector3 center, Vector3 halfExtents, Quaternion orientation)
    {
        shape[0] = center.X; shape[1] = center.Y; shape[2] = center.Z;
        shape[3] = halfExtents.X; shape[4] = halfExtents.Y; shape[5] = halfExtents.Z;
        shape[6] = orientation.X; shape[7] = orientation.Y; shape[8] = orientation.Z; shape[9] = orientation.W;
    }

    private static int Flags(QueryFilter3D filter, bool allHits) => (filter.IncludeTriggers ? k_FlagTriggers : 0) | (allHits ? k_FlagAllHits : 0);

    private static bool CastSingle(int kind, float* shape, Vector3 direction, float maxDistance, QueryFilter3D filter, out RaycastHit3D hit)
    {
        hit = default;
        RaycastHit3D result = default;
        if (NativeCallbacks.Bindings.Physics3D_Cast(kind, shape, direction.X, direction.Y, direction.Z, maxDistance,
                filter.Layers.Mask, Flags(filter, false), filter.IgnoreEntityID, &result, 1) == 0)
            return false;
        hit = result;
        return true;
    }

    private static QueryResult3D CastAll(int kind, float* shape, Vector3 direction, float maxDistance, QueryFilter3D filter,
        Span<RaycastHit3D> results)
    {
        fixed (RaycastHit3D* buffer = results)
        {
            int total = NativeCallbacks.Bindings.Physics3D_Cast(kind, shape, direction.X, direction.Y, direction.Z, maxDistance,
                filter.Layers.Mask, Flags(filter, true), filter.IgnoreEntityID, buffer, results.Length);
            total = Math.Max(total, 0);
            return new QueryResult3D(Math.Min(total, results.Length), total);
        }
    }

    private static QueryResult3D Overlap(int kind, float* shape, QueryFilter3D filter, Span<OverlapHit3D> results)
    {
        fixed (OverlapHit3D* buffer = results)
        {
            int total = NativeCallbacks.Bindings.Physics3D_Overlap(kind, shape, filter.Layers.Mask, Flags(filter, false),
                filter.IgnoreEntityID, (ulong*)buffer, results.Length);
            total = Math.Max(total, 0);
            return new QueryResult3D(Math.Min(total, results.Length), total);
        }
    }

    // ── Rigidbody batches ───────────────────────────────────────────
    // One native call per batch instead of one per body. Use them on the main thread, for example after a parallel
    // job filled a velocity array. Entities without a Rigidbody 3D body (null, destroyed, disabled, outside Play)
    // read zero and are skipped on write. Each returns how many entities had a body.

    /// <summary>Reads each body's position (the Jolt body origin as of the last physics step) into <paramref name="positions"/>.</summary>
    public static int GetPositions(ReadOnlySpan<Entity> bodies, Span<Vector3> positions)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetPositions(batch.Ids, positions);
    }

    /// <inheritdoc cref="GetPositions(ReadOnlySpan{Entity}, Span{Vector3})"/>
    public static int GetPositions(ReadOnlySpan<ulong> bodyIds, Span<Vector3> positions) => ReadBodies(bodyIds, positions, default, default);

    /// <summary>Reads each body's linear velocity into <paramref name="velocities"/>.</summary>
    public static int GetLinearVelocities(ReadOnlySpan<Entity> bodies, Span<Vector3> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetLinearVelocities(batch.Ids, velocities);
    }

    /// <inheritdoc cref="GetLinearVelocities(ReadOnlySpan{Entity}, Span{Vector3})"/>
    public static int GetLinearVelocities(ReadOnlySpan<ulong> bodyIds, Span<Vector3> velocities) => ReadBodies(bodyIds, default, velocities, default);

    /// <summary>Reads each body's angular velocity in radians per second into <paramref name="velocities"/>.</summary>
    public static int GetAngularVelocities(ReadOnlySpan<Entity> bodies, Span<Vector3> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetAngularVelocities(batch.Ids, velocities);
    }

    /// <inheritdoc cref="GetAngularVelocities(ReadOnlySpan{Entity}, Span{Vector3})"/>
    public static int GetAngularVelocities(ReadOnlySpan<ulong> bodyIds, Span<Vector3> velocities) => ReadBodies(bodyIds, default, default, velocities);

    /// <summary>
    /// Reads positions, linear and (unless <paramref name="angularVelocities"/> is empty) angular velocities in one pass,
    /// cheaper than the single reads because each body is looked up once.
    /// </summary>
    public static int GetPositionsAndVelocities(ReadOnlySpan<Entity> bodies, Span<Vector3> positions, Span<Vector3> linearVelocities,
        Span<Vector3> angularVelocities = default)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetPositionsAndVelocities(batch.Ids, positions, linearVelocities, angularVelocities);
    }

    /// <inheritdoc cref="GetPositionsAndVelocities(ReadOnlySpan{Entity}, Span{Vector3}, Span{Vector3}, Span{Vector3})"/>
    public static int GetPositionsAndVelocities(ReadOnlySpan<ulong> bodyIds, Span<Vector3> positions, Span<Vector3> linearVelocities,
        Span<Vector3> angularVelocities = default)
    {
        BodyBatchIds.CheckLength(bodyIds.Length, positions.Length, nameof(positions));
        BodyBatchIds.CheckLength(bodyIds.Length, linearVelocities.Length, nameof(linearVelocities));
        return ReadBodies(bodyIds, positions, linearVelocities, angularVelocities);
    }

    /// <summary>Sets each body's linear velocity, like <see cref="Rigidbody3D.LinearVelocity"/>. Static bodies ignore it.</summary>
    public static int SetLinearVelocities(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector3> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return SetLinearVelocities(batch.Ids, velocities);
    }

    /// <inheritdoc cref="SetLinearVelocities(ReadOnlySpan{Entity}, ReadOnlySpan{Vector3})"/>
    public static int SetLinearVelocities(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector3> velocities)
        => WriteBodies(bodyIds, 0, 0, velocities);

    /// <summary>Sets each body's angular velocity in radians per second. Static bodies ignore it.</summary>
    public static int SetAngularVelocities(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector3> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return SetAngularVelocities(batch.Ids, velocities);
    }

    /// <inheritdoc cref="SetAngularVelocities(ReadOnlySpan{Entity}, ReadOnlySpan{Vector3})"/>
    public static int SetAngularVelocities(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector3> velocities)
        => WriteBodies(bodyIds, 1, 0, velocities);

    /// <summary>Adds each force at the body's center of mass, like <see cref="Rigidbody3D.AddForce(Vector3, ForceMode3D)"/>. Only dynamic bodies react.</summary>
    public static int AddForces(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector3> forces, ForceMode3D mode = ForceMode3D.Force)
    {
        using var batch = new BodyBatchIds(bodies);
        return AddForces(batch.Ids, forces, mode);
    }

    /// <inheritdoc cref="AddForces(ReadOnlySpan{Entity}, ReadOnlySpan{Vector3}, ForceMode3D)"/>
    public static int AddForces(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector3> forces, ForceMode3D mode = ForceMode3D.Force)
        => WriteBodies(bodyIds, 2, (int)mode, forces);

    /// <summary>Applies each impulse at the body's center of mass: <see cref="AddForces(ReadOnlySpan{Entity}, ReadOnlySpan{Vector3}, ForceMode3D)"/> with <see cref="ForceMode3D.Impulse"/>.</summary>
    public static int ApplyImpulses(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector3> impulses)
        => AddForces(bodies, impulses, ForceMode3D.Impulse);

    /// <inheritdoc cref="ApplyImpulses(ReadOnlySpan{Entity}, ReadOnlySpan{Vector3})"/>
    public static int ApplyImpulses(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector3> impulses)
        => AddForces(bodyIds, impulses, ForceMode3D.Impulse);

    // An empty output span is skipped (fixed yields null); a non-empty one must cover every body.
    private static int ReadBodies(ReadOnlySpan<ulong> ids, Span<Vector3> positions, Span<Vector3> linear, Span<Vector3> angular)
    {
        if (positions.IsEmpty && linear.IsEmpty && angular.IsEmpty)
            BodyBatchIds.CheckLength(ids.Length, 0, nameof(positions));
        if (!positions.IsEmpty) BodyBatchIds.CheckLength(ids.Length, positions.Length, nameof(positions));
        if (!linear.IsEmpty) BodyBatchIds.CheckLength(ids.Length, linear.Length, nameof(linear));
        if (!angular.IsEmpty) BodyBatchIds.CheckLength(ids.Length, angular.Length, "angularVelocities");
        if (ids.IsEmpty)
            return 0;
        fixed (ulong* idPtr = ids)
        fixed (Vector3* p = positions)
        fixed (Vector3* l = linear)
        fixed (Vector3* a = angular)
            return NativeCallbacks.Bindings.Rigidbody3D_ReadBatch(idPtr, ids.Length, (float*)p, (float*)l, (float*)a);
    }

    private static int WriteBodies(ReadOnlySpan<ulong> ids, int op, int mode, ReadOnlySpan<Vector3> input)
    {
        BodyBatchIds.CheckLength(ids.Length, input.Length, nameof(input));
        if (ids.IsEmpty)
            return 0;
        fixed (ulong* idPtr = ids)
        fixed (Vector3* values = input)
            return NativeCallbacks.Bindings.Rigidbody3D_WriteBatch(idPtr, ids.Length, op, mode, (float*)values);
    }
}
