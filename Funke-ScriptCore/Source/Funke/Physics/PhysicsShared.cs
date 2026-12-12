using System;
using Funke.Interop;

namespace Funke.Physics;

internal static class PhysicsShared
{
    internal delegate int OverlapQuery(Span<ulong> buffer);

    internal static Entity? ToEntity(ulong entityID)
    {
        return entityID == 0 ? null : new Entity(entityID);
    }

    internal static bool IsValidDistance(float maxDistance)
    {
        return maxDistance > 0.0f && !float.IsNaN(maxDistance);
    }

    internal static bool IsValidDirection(Vector2 direction)
    {
        return direction.LengthSquared() > Mathf.Epsilon * Mathf.Epsilon;
    }

    internal static Entity[] ToEntities(OverlapQuery query)
    {
        ulong[] ids = ExecuteOverlapQuery(query);
        if (ids.Length == 0)
            return Array.Empty<Entity>();

        Entity[] entities = new Entity[ids.Length];
        for (int i = 0; i < ids.Length; i++)
            entities[i] = new Entity(ids[i]);
        return entities;
    }

    internal static bool IsValidPolygon(float[]? points, int maxVertices)
    {
        if (points == null || points.Length < 6 || points.Length % 2 != 0)
            return false;

        int vertexCount = points.Length / 2;
        if (vertexCount > maxVertices)
            return false;

        for (int i = 0; i < points.Length; i++)
        {
            if (float.IsNaN(points[i]) || float.IsInfinity(points[i]))
                return false;
        }

        return true;
    }

    private static ulong[] ExecuteOverlapQuery(OverlapQuery query)
    {
        int capacity = Math.Max(16, InternalCalls.Scene_GetEntityCount());
        ulong[] buffer = new ulong[capacity];

        while (true)
        {
            int count = query(buffer);
            if (count <= 0)
                return Array.Empty<ulong>();

            if (count <= buffer.Length)
            {
                if (count == buffer.Length)
                    return buffer;

                ulong[] result = new ulong[count];
                Array.Copy(buffer, result, count);
                return result;
            }

            buffer = new ulong[count];
        }
    }
}

// Entity IDs of a rigidbody batch in a pooled buffer; null entities become 0, which the natives skip.
internal readonly ref struct BodyBatchIds
{
    private readonly ulong[] m_Rented;
    public readonly ReadOnlySpan<ulong> Ids;

    public BodyBatchIds(ReadOnlySpan<Entity> bodies)
    {
        m_Rented = System.Buffers.ArrayPool<ulong>.Shared.Rent(Math.Max(bodies.Length, 1));
        for (int i = 0; i < bodies.Length; ++i)
            m_Rented[i] = bodies[i]?.ID ?? 0;
        Ids = m_Rented.AsSpan(0, bodies.Length);
    }

    public void Dispose() => System.Buffers.ArrayPool<ulong>.Shared.Return(m_Rented);

    internal static void CheckLength(int bodyCount, int valueCount, string paramName)
    {
        if (valueCount < bodyCount)
            throw new ArgumentException($"{paramName} holds {valueCount} values for {bodyCount} bodies.", paramName);
    }
}
