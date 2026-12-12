using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Funke.Physics;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe class PhysicsShapeQueryTests
{
    private static int s_Kind, s_Flags, s_Capacity, s_Calls, s_Total;
    private static ulong s_Mask, s_Ignore;
    private static float s_MaxDistance;
    private static readonly float[] s_Shape = new float[10];
    private static Vector3 s_Direction;

    private static void Record(int kind, float* shape, ulong mask, int flags, ulong ignore, int capacity)
    {
        ++s_Calls;
        s_Kind = kind; s_Mask = mask; s_Flags = flags; s_Ignore = ignore; s_Capacity = capacity;
        for (int i = 0; i < s_Shape.Length; ++i) s_Shape[i] = shape[i];
    }

    // Writes the native PackedHit3D layout: ulong entity, float3 point, float3 normal, float distance.
    [UnmanagedCallersOnly]
    private static int Cast(int kind, float* shape, float dx, float dy, float dz, float maxDistance, ulong mask, int flags,
        ulong ignore, void* hits, int capacity)
    {
        Record(kind, shape, mask, flags, ignore, capacity);
        s_Direction = new Vector3(dx, dy, dz);
        s_MaxDistance = maxDistance;
        int written = Math.Min(s_Total, capacity);
        byte* record = (byte*)hits;
        for (int i = 0; i < written; ++i, record += 40)
        {
            *(ulong*)record = 100UL + (ulong)i;
            float* values = (float*)(record + 8);
            for (int v = 0; v < 6; ++v) values[v] = i * 10 + v;
            values[6] = i + 0.5f;
        }
        return s_Total;
    }

    [UnmanagedCallersOnly]
    private static int Overlap(int kind, float* shape, ulong mask, int flags, ulong ignore, ulong* ids, int capacity)
    {
        Record(kind, shape, mask, flags, ignore, capacity);
        for (int i = 0; i < Math.Min(s_Total, capacity); ++i) ids[i] = 200UL + (ulong)i;
        return s_Total;
    }

    private static NativeBindingsStruct Install()
    {
        var previous = NativeCallbacks.Bindings;
        NativeCallbacks.Bindings.Physics3D_Cast = &Cast;
        NativeCallbacks.Bindings.Physics3D_Overlap = &Overlap;
        s_Calls = 0;
        return previous;
    }

    [Fact]
    public void HitStructsMatchTheNativeRecordLayout()
    {
        Assert.Equal(40, Unsafe.SizeOf<RaycastHit3D>());
        Assert.Equal(8, Unsafe.SizeOf<OverlapHit3D>());
        Assert.Equal(8, (int)Marshal.OffsetOf<RaycastHit3D>("m_Point"));
        Assert.Equal(20, (int)Marshal.OffsetOf<RaycastHit3D>("m_Normal"));
        Assert.Equal(32, (int)Marshal.OffsetOf<RaycastHit3D>("m_Distance"));
    }

    [Fact]
    public void DefaultFilterSelectsEveryLayerWithoutTriggersOrIgnore()
    {
        QueryFilter3D filter = default;
        Assert.Equal(ulong.MaxValue, filter.Layers.Mask);
        Assert.False(filter.IncludeTriggers);
        Assert.Null(filter.Ignore);
        QueryFilter3D fromLayer = PhysicsLayer.FromIndex(3);
        Assert.Equal(8UL, fromLayer.Layers.Mask);
        var withAll = fromLayer.WithTriggers().Ignoring(Entity.FromID(77));
        Assert.True(withAll.IncludeTriggers);
        Assert.Equal(77UL, withAll.Ignore!.ID);
        Assert.Equal(8UL, withAll.Layers.Mask);
        Assert.Equal(0UL, new QueryFilter3D(PhysicsLayer.None).Layers.Mask);
    }

    [Fact]
    public void SingleCastsPassShapeFilterAndDecodeTheHit()
    {
        var previous = Install();
        try
        {
            s_Total = 1;
            var filter = new QueryFilter3D(PhysicsLayer.FromIndex(2), includeTriggers: true, ignore: Entity.FromID(55));
            Assert.True(Physics3D.SphereCast(new Vector3(1, 2, 3), 0.5f, new Vector3(0, -1, 0), out RaycastHit3D hit, 20, filter));
            Assert.Equal(1, s_Kind);
            Assert.Equal(new[] { 1f, 2f, 3f, 0.5f }, s_Shape[..4]);
            Assert.Equal(4UL, s_Mask);
            Assert.Equal(1, s_Flags);
            Assert.Equal(55UL, s_Ignore);
            Assert.Equal(1, s_Capacity);
            Assert.Equal(20f, s_MaxDistance);
            Assert.Equal(new Vector3(0, -1, 0), s_Direction);
            Assert.Equal(100UL, hit.EntityID);
            Assert.Equal(100UL, hit.Entity.ID);
            Assert.Equal(new Vector3(0, 1, 2), hit.Point);
            Assert.Equal(new Vector3(3, 4, 5), hit.Normal);
            Assert.Equal(0.5f, hit.Distance);

            Assert.True(Physics3D.CapsuleCast(new Vector3(0, 1, 0), new Vector3(0, 2, 0), 0.3f, Vector3.Forward, out _));
            Assert.Equal(2, s_Kind);
            Assert.Equal(new[] { 0f, 1f, 0f, 0f, 2f, 0f, 0.3f }, s_Shape[..7]);
            Assert.Equal(ulong.MaxValue, s_Mask);
            Assert.Equal(0, s_Flags);
            Assert.Equal(0UL, s_Ignore);

            var orientation = new Quaternion(0.1f, 0.2f, 0.3f, 0.9f);
            Assert.True(Physics3D.BoxCast(new Vector3(4, 5, 6), new Vector3(1, 2, 3), orientation, Vector3.Forward, out _));
            Assert.Equal(3, s_Kind);
            Assert.Equal(new[] { 4f, 5f, 6f, 1f, 2f, 3f, 0.1f, 0.2f, 0.3f, 0.9f }, s_Shape);

            Assert.True(Physics3D.Raycast(new Vector3(7, 8, 9), Vector3.Forward, out _, 5, QueryFilter3D.Default));
            Assert.Equal(0, s_Kind);
            Assert.Equal(new[] { 7f, 8f, 9f }, s_Shape[..3]);

            s_Total = 0;
            Assert.False(Physics3D.SphereCast(Vector3.Zero, 1, Vector3.Forward, out hit));
            Assert.Equal(0UL, hit.EntityID);
        }
        finally { NativeCallbacks.Bindings = previous; }
    }

    [Fact]
    public void MultiHitQueriesWriteIntoTheSpanAndReportOverflow()
    {
        var previous = Install();
        try
        {
            Span<RaycastHit3D> hits = stackalloc RaycastHit3D[2];
            s_Total = 5;
            QueryResult3D result = Physics3D.RaycastAll(Vector3.Zero, Vector3.Forward, hits, 30, PhysicsLayer.FromIndex(1));
            Assert.Equal(2, s_Flags);
            Assert.Equal(2, s_Capacity);
            Assert.Equal(2UL, s_Mask);
            Assert.Equal(2, result.Count);
            Assert.Equal(5, result.TotalHits);
            Assert.True(result.Overflowed);
            int count = result;
            Assert.Equal(2, count);
            Assert.Equal(100UL, hits[0].EntityID);
            Assert.Equal(101UL, hits[1].EntityID);
            Assert.Equal(1.5f, hits[1].Distance);

            s_Total = 1;
            result = Physics3D.SphereCastAll(Vector3.Zero, 1, Vector3.Forward, hits, 10, new QueryFilter3D(PhysicsLayer.All, true));
            Assert.Equal(3, s_Flags);
            Assert.Equal(1, result.Count);
            Assert.False(result.Overflowed);
            Physics3D.CapsuleCastAll(Vector3.Zero, Vector3.Up, 1, Vector3.Forward, hits);
            Assert.Equal(2, s_Kind);
            Physics3D.BoxCastAll(Vector3.Zero, Vector3.One, Quaternion.Identity, Vector3.Forward, hits);
            Assert.Equal(3, s_Kind);

            Span<OverlapHit3D> overlaps = stackalloc OverlapHit3D[3];
            s_Total = 4;
            result = Physics3D.OverlapSphere(new Vector3(1, 1, 1), 2, overlaps, new QueryFilter3D(PhysicsLayer.All, ignore: Entity.FromID(9)));
            Assert.Equal(1, s_Kind);
            Assert.Equal(0, s_Flags);
            Assert.Equal(9UL, s_Ignore);
            Assert.Equal(3, s_Capacity);
            Assert.Equal(3, result.Count);
            Assert.Equal(4, result.TotalHits);
            Assert.Equal(202UL, overlaps[2].EntityID);
            Assert.Equal(202UL, overlaps[2].Entity.ID);

            Physics3D.OverlapCapsule(Vector3.Zero, Vector3.Up, 1, overlaps);
            Assert.Equal(2, s_Kind);
            Physics3D.OverlapBox(Vector3.Zero, Vector3.One, Quaternion.Identity, overlaps);
            Assert.Equal(3, s_Kind);
            Assert.True(Physics3D.CheckBox(Vector3.Zero, Vector3.One, Quaternion.Identity));
            Assert.Equal(0, s_Capacity);
            s_Total = 0;
            Assert.False(Physics3D.CheckCapsule(Vector3.Zero, Vector3.Up, 1));

            // A native failure (negative) never yields a negative count.
            s_Total = -3;
            result = Physics3D.RaycastAll(Vector3.Zero, Vector3.Forward, hits);
            Assert.Equal(0, result.Count);
            Assert.Equal(0, result.TotalHits);
        }
        finally { NativeCallbacks.Bindings = previous; }
    }
}
