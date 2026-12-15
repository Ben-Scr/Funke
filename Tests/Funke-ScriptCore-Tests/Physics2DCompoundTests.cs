using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Funke.Physics;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe class Physics2DCompoundTests
{
    [Fact]
    public void RaycastReportsTheBodyAndTheHitCollider()
    {
        NativeBindingsStruct previous = NativeCallbacks.Bindings;
        try
        {
            NativeCallbacks.Bindings.Physics2D_RaycastCollider = &RaycastCollider;
            RaycastHit2D hit = Physics2D.Raycast(new Vector2(0f, 10f), new Vector2(0f, -1f), 20f);
            Assert.True(hit.Hit);
            Assert.Equal(7UL, hit.Entity!.ID);
            Assert.Equal(9UL, hit.Collider!.ID);
            Assert.Equal(new Vector2(2f, 0.5f), hit.Point);
            Assert.Equal(new Vector2(0f, 1f), hit.Normal);
            Assert.Equal(9.5f, hit.Distance);
        }
        finally { NativeCallbacks.Bindings = previous; }
    }

    [Fact]
    public void CollisionColliderFallsBackToTheBodyEntity()
    {
        var compound = new Collision2D(1, 2, 1, 2, Vector2.Zero, false, 5, 6);
        Assert.Equal(5UL, compound.Collider.ID);
        Assert.Equal(6UL, compound.OtherCollider.ID);
        var plain = new Collision2D(1, 2, 1, 2, Vector2.Zero);
        Assert.Equal(1UL, plain.Collider.ID);
        Assert.Equal(2UL, plain.OtherCollider.ID);
    }

    [UnmanagedCallersOnly]
    private static int RaycastCollider(float originX, float originY, float dirX, float dirY, float distance, ulong* ids, float* values)
    {
        ids[0] = 7;
        ids[1] = 9;
        values[0] = 2f; values[1] = 0.5f; values[2] = 0f; values[3] = 1f; values[4] = 9.5f;
        return 1;
    }
}
