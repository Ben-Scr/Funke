using System;
using static Funke.Physics.PhysicsShared;

namespace Funke.Physics;

public struct RaycastHit2D
{
    /// <summary>The body that was hit (the owner of a compound body).</summary>
    public Entity? Entity;
    /// <summary>The entity whose collider was hit: <see cref="Entity"/> itself, or a child collider of a body with
    /// <see cref="Rigidbody2D.CompoundChildren"/>.</summary>
    public Entity? Collider;
    public Vector2 Point;
    public Vector2 Normal;
    public float Distance;
    public bool Hit;
}

// Box2D Physics Checks
public static class Physics2D
{
    /// <summary>Most points OverlapPolygon and OverlapPolygonAll accept; a limit of Box2D.</summary>
    public static readonly int MaxPolygonVertices = 8;

    /// <summary>World gravity in world units/s². Starts from Project Settings > Physics on each Play. Applies to every 2D body; scripts can override it for the current run.</summary>
    public static Vector2 Gravity
    {
        get
        {
            InternalCalls.Physics2D_GetGravity(out float x, out float y);
            return new Vector2(x, y);
        }
        set => InternalCalls.Physics2D_SetGravity(value.X, value.Y);
    }

    /// <summary>Finds the nearest hit. Casts, including an infinite maxDistance, are capped at 1,000,000 world units.</summary>
    public static RaycastHit2D Raycast(Vector2 origin, Vector2 direction, float maxDistance = Mathf.Infinity)
    {
        RaycastHit2D result = new();

        if (!IsValidDirection(direction) || !IsValidDistance(maxDistance))
            return result;

        Span<ulong> ids = stackalloc ulong[2];
        Span<float> values = stackalloc float[5];
        bool hit = InternalCalls.Physics2D_RaycastCollider(
            origin.X, origin.Y,
            direction.X, direction.Y,
            maxDistance, ids, values);

        result.Hit = hit;
        if (hit)
        {
            result.Entity = ToEntity(ids[0]);
            result.Collider = ToEntity(ids[1]);
            result.Point = new Vector2(values[0], values[1]);
            result.Normal = new Vector2(values[2], values[3]);
            result.Distance = values[4];
        }

        return result;
    }

    public static bool RaycastCheck(Vector2 origin, Vector2 direction, float maxDistance = Mathf.Infinity)
    {
        return Raycast(origin, direction, maxDistance).Hit;
    }

    // ── Layer-filtered queries: only colliders whose Layer intersects layerMask are considered ──

    public static RaycastHit2D Raycast(Vector2 origin, Vector2 direction, float maxDistance, ulong layerMask)
        => WithLayerMask(layerMask, () => Raycast(origin, direction, maxDistance));

    public static Entity? OverlapCircle(Vector2 origin, float radius, ulong layerMask)
        => WithLayerMask(layerMask, () => OverlapCircle(origin, radius));

    public static Entity? OverlapBox(Vector2 origin, Vector2 size, float rotation, ulong layerMask)
        => WithLayerMask(layerMask, () => OverlapBox(origin, size, rotation));

    public static Entity[] OverlapCircleAll(Vector2 origin, float radius, ulong layerMask)
        => WithLayerMask(layerMask, () => OverlapCircleAll(origin, radius));

    public static Entity[] OverlapBoxAll(Vector2 origin, Vector2 size, float rotation, ulong layerMask)
        => WithLayerMask(layerMask, () => OverlapBoxAll(origin, size, rotation));

    public static Entity? ContainsPoint(Vector2 origin, ulong layerMask)
        => WithLayerMask(layerMask, () => ContainsPoint(origin));

    /// <summary>Finds an entity containing the point on any of the selected layers.</summary>
    public static Entity? ContainsPoint(Vector2 origin, PhysicsLayer layerMask)
        => ContainsPoint(origin, layerMask.Mask);

    public static Entity[] ContainsPointAll(Vector2 origin, PhysicsLayer layerMask)
        => WithLayerMask(layerMask.Mask, () => ContainsPointAll(origin));

    public static bool ContainsPointCheck(Vector2 origin, PhysicsLayer layerMask)
        => ContainsPoint(origin, layerMask) != null;

    public static Entity[] ContainsPointAll(Vector2 origin, ulong layerMask)
        => WithLayerMask(layerMask, () => ContainsPointAll(origin));

    public static bool ContainsPointCheck(Vector2 origin, ulong layerMask)
        => ContainsPoint(origin, layerMask) != null;

    public static RaycastHit2D Raycast(Vector2 origin, Vector2 direction, PhysicsLayer layerMask, float maxDistance = Mathf.Infinity)
        => Raycast(origin, direction, maxDistance, layerMask.Mask);
    public static bool RaycastCheck(Vector2 origin, Vector2 direction, PhysicsLayer layerMask, float maxDistance = Mathf.Infinity)
        => Raycast(origin, direction, maxDistance, layerMask.Mask).Hit;
    public static Entity? OverlapCircle(Vector2 origin, float radius, PhysicsLayer layerMask)
        => OverlapCircle(origin, radius, layerMask.Mask);
    public static Entity[] OverlapCircleAll(Vector2 origin, float radius, PhysicsLayer layerMask)
        => OverlapCircleAll(origin, radius, layerMask.Mask);
    public static bool OverlapCircleCheck(Vector2 origin, float radius, PhysicsLayer layerMask)
        => OverlapCircle(origin, radius, layerMask.Mask) != null;
    public static Entity? OverlapBox(Vector2 origin, Vector2 size, PhysicsLayer layerMask, float rotation = 0)
        => OverlapBox(origin, size, rotation, layerMask.Mask);
    public static Entity[] OverlapBoxAll(Vector2 origin, Vector2 size, PhysicsLayer layerMask, float rotation = 0)
        => OverlapBoxAll(origin, size, rotation, layerMask.Mask);
    public static bool OverlapBoxCheck(Vector2 origin, Vector2 size, PhysicsLayer layerMask, float rotation = 0)
        => OverlapBox(origin, size, rotation, layerMask.Mask) != null;
    public static Entity? OverlapPolygon(Vector2 origin, PhysicsLayer layerMask, params float[] points)
        => WithLayerMask(layerMask.Mask, () => OverlapPolygon(origin, points));
    public static Entity[] OverlapPolygonAll(Vector2 origin, PhysicsLayer layerMask, params float[] points)
        => WithLayerMask(layerMask.Mask, () => OverlapPolygonAll(origin, points));
    public static bool OverlapPolygonCheck(Vector2 origin, PhysicsLayer layerMask, params float[] points)
        => OverlapPolygon(origin, layerMask, points) != null;

    private static T WithLayerMask<T>(ulong layerMask, Func<T> query)
    {
        InternalCalls.Physics2D_SetQueryLayerMask(layerMask);
        try { return query(); }
        finally { InternalCalls.Physics2D_SetQueryLayerMask(PhysicsLayers.All); }
    }

    public static Entity? OverlapCircle(Vector2 origin, float radius)
    {
        if (radius <= 0.0f || float.IsNaN(radius))
            return null;

        return InternalCalls.Physics2D_OverlapCircle(origin.X, origin.Y, radius, 0, out ulong entityID)
            ? ToEntity(entityID)
            : null;
    }

    public static bool OverlapCircleCheck(Vector2 origin, float radius)
    {
        return OverlapCircle(origin, radius) != null;
    }

    public static Entity? OverlapBox(Vector2 origin, Vector2 size, float rotation = 0)
    {
        if (size.X <= 0.0f || size.Y <= 0.0f || float.IsNaN(rotation))
            return null;

        Vector2 halfExtents = size * 0.5f;
        return InternalCalls.Physics2D_OverlapBox(origin.X, origin.Y, halfExtents.X, halfExtents.Y, rotation, 0, out ulong entityID)
            ? ToEntity(entityID)
            : null;
    }

    public static bool OverlapBoxCheck(Vector2 origin, Vector2 size, float rotation = 0)
    {
        return OverlapBox(origin, size, rotation) != null;
    }

    public static Entity[] OverlapCircleAll(Vector2 origin, float radius)
    {
        if (radius <= 0.0f || float.IsNaN(radius))
            return Array.Empty<Entity>();

        return ToEntities(buffer => InternalCalls.Physics2D_OverlapCircleAll(
            origin.X, origin.Y, radius, buffer));
    }

    public static Entity[] OverlapBoxAll(Vector2 origin, Vector2 size, float rotation = 0)
    {
        if (size.X <= 0.0f || size.Y <= 0.0f || float.IsNaN(rotation))
            return Array.Empty<Entity>();

        Vector2 halfExtents = size * 0.5f;
        return ToEntities(buffer => InternalCalls.Physics2D_OverlapBoxAll(
            origin.X, origin.Y, halfExtents.X, halfExtents.Y, rotation, buffer));
    }

    public static Entity? OverlapPolygon(Vector2 origin, params float[] points)
    {
        if (!IsValidPolygon(points, MaxPolygonVertices))
            return null;

        return InternalCalls.Physics2D_OverlapPolygon(origin.X, origin.Y, points, 0, out ulong entityID)
            ? ToEntity(entityID)
            : null;
    }

    public static bool OverlapPolygonCheck(Vector2 origin, params float[] points)
    {
        return OverlapPolygon(origin, points) != null;
    }

    public static Entity[] OverlapPolygonAll(Vector2 origin, params float[] points)
    {
        if (!IsValidPolygon(points, MaxPolygonVertices))
            return Array.Empty<Entity>();

        return ToEntities(buffer => InternalCalls.Physics2D_OverlapPolygonAll(origin.X, origin.Y, points, buffer));
    }

    public static Entity? ContainsPoint(Vector2 origin)
    {
        return InternalCalls.Physics2D_ContainsPoint(origin.X, origin.Y, 0, out ulong entityID)
            ? ToEntity(entityID)
            : null;
    }

    public static Entity[] ContainsPointAll(Vector2 origin)
    {
        return ToEntities(buffer => InternalCalls.Physics2D_ContainsPointAll(origin.X, origin.Y, buffer));
    }

    public static bool ContainsPointCheck(Vector2 origin)
    {
        return ContainsPoint(origin) != null;
    }

    // ── Rigidbody batches ───────────────────────────────────────────
    // One native call per batch instead of one per body. Use them on the main thread, for example after a parallel
    // job filled a velocity array. Entities without a live Rigidbody 2D body (null, destroyed, disabled, outside
    // Play) read zero and are skipped on write. Each returns how many entities had a live body.

    /// <summary>Reads each body's position (the Box2D body origin as of the last physics step) into <paramref name="positions"/>.</summary>
    public static int GetPositions(ReadOnlySpan<Entity> bodies, Span<Vector2> positions)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetPositions(batch.Ids, positions);
    }

    /// <inheritdoc cref="GetPositions(ReadOnlySpan{Entity}, Span{Vector2})"/>
    public static int GetPositions(ReadOnlySpan<ulong> bodyIds, Span<Vector2> positions) => ReadBodies(bodyIds, positions, default);

    /// <summary>Reads each body's linear velocity into <paramref name="velocities"/>.</summary>
    public static int GetLinearVelocities(ReadOnlySpan<Entity> bodies, Span<Vector2> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetLinearVelocities(batch.Ids, velocities);
    }

    /// <inheritdoc cref="GetLinearVelocities(ReadOnlySpan{Entity}, Span{Vector2})"/>
    public static int GetLinearVelocities(ReadOnlySpan<ulong> bodyIds, Span<Vector2> velocities) => ReadBodies(bodyIds, default, velocities);

    /// <summary>
    /// Reads positions and linear velocities in one pass, cheaper than <see cref="GetPositions(ReadOnlySpan{Entity}, Span{Vector2})"/>
    /// plus <see cref="GetLinearVelocities(ReadOnlySpan{Entity}, Span{Vector2})"/> because each body is looked up once.
    /// </summary>
    public static int GetPositionsAndVelocities(ReadOnlySpan<Entity> bodies, Span<Vector2> positions, Span<Vector2> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return GetPositionsAndVelocities(batch.Ids, positions, velocities);
    }

    /// <inheritdoc cref="GetPositionsAndVelocities(ReadOnlySpan{Entity}, Span{Vector2}, Span{Vector2})"/>
    public static int GetPositionsAndVelocities(ReadOnlySpan<ulong> bodyIds, Span<Vector2> positions, Span<Vector2> velocities)
    {
        BodyBatchIds.CheckLength(bodyIds.Length, positions.Length, nameof(positions));
        BodyBatchIds.CheckLength(bodyIds.Length, velocities.Length, nameof(velocities));
        return ReadBodies(bodyIds, positions, velocities);
    }

    /// <summary>Sets each body's linear velocity, like <see cref="Rigidbody2D.LinearVelocity"/>.</summary>
    public static int SetLinearVelocities(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector2> velocities)
    {
        using var batch = new BodyBatchIds(bodies);
        return SetLinearVelocities(batch.Ids, velocities);
    }

    /// <inheritdoc cref="SetLinearVelocities(ReadOnlySpan{Entity}, ReadOnlySpan{Vector2})"/>
    public static int SetLinearVelocities(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector2> velocities)
        => WriteBodies(bodyIds, 0, velocities, true);

    /// <summary>Applies each impulse at the body's center of mass, like <see cref="Rigidbody2D.ApplyImpulse(Vector2, bool)"/>.</summary>
    public static int ApplyImpulses(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector2> impulses, bool wake = true)
    {
        using var batch = new BodyBatchIds(bodies);
        return ApplyImpulses(batch.Ids, impulses, wake);
    }

    /// <inheritdoc cref="ApplyImpulses(ReadOnlySpan{Entity}, ReadOnlySpan{Vector2}, bool)"/>
    public static int ApplyImpulses(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector2> impulses, bool wake = true)
        => WriteBodies(bodyIds, 1, impulses, wake);

    /// <summary>Applies each force at the body's center of mass for the next step, like <see cref="Rigidbody2D.ApplyForce(Vector2, bool)"/>.</summary>
    public static int ApplyForces(ReadOnlySpan<Entity> bodies, ReadOnlySpan<Vector2> forces, bool wake = true)
    {
        using var batch = new BodyBatchIds(bodies);
        return ApplyForces(batch.Ids, forces, wake);
    }

    /// <inheritdoc cref="ApplyForces(ReadOnlySpan{Entity}, ReadOnlySpan{Vector2}, bool)"/>
    public static int ApplyForces(ReadOnlySpan<ulong> bodyIds, ReadOnlySpan<Vector2> forces, bool wake = true)
        => WriteBodies(bodyIds, 2, forces, wake);

    // An empty output span is skipped (fixed yields null); a non-empty one must cover every body.
    private static unsafe int ReadBodies(ReadOnlySpan<ulong> ids, Span<Vector2> positions, Span<Vector2> velocities)
    {
        if (positions.IsEmpty && velocities.IsEmpty)
            BodyBatchIds.CheckLength(ids.Length, 0, nameof(positions));
        if (!positions.IsEmpty) BodyBatchIds.CheckLength(ids.Length, positions.Length, nameof(positions));
        if (!velocities.IsEmpty) BodyBatchIds.CheckLength(ids.Length, velocities.Length, nameof(velocities));
        if (ids.IsEmpty)
            return 0;
        fixed (ulong* idPtr = ids)
        fixed (Vector2* p = positions)
        fixed (Vector2* v = velocities)
            return NativeCallbacks.Bindings.Rigidbody2D_ReadBatch(idPtr, ids.Length, (float*)p, (float*)v);
    }

    private static unsafe int WriteBodies(ReadOnlySpan<ulong> ids, int op, ReadOnlySpan<Vector2> input, bool wake)
    {
        BodyBatchIds.CheckLength(ids.Length, input.Length, nameof(input));
        if (ids.IsEmpty)
            return 0;
        fixed (ulong* idPtr = ids)
        fixed (Vector2* values = input)
            return NativeCallbacks.Bindings.Rigidbody2D_WriteBatch(idPtr, ids.Length, op, (float*)values, wake ? 1 : 0);
    }
}
