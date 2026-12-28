using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe class TransformPositionBindingTests : IDisposable
{
    private readonly NativeBindingsStruct m_Previous = NativeCallbacks.Bindings;
    private static int s_Lookups, s_Reads, s_Writes;
    private static bool s_Alive, s_Attached;

    public TransformPositionBindingTests()
    {
        s_Alive = s_Attached = true;
        s_Lookups = s_Reads = s_Writes = 0;
        var bindings = m_Previous;
        bindings.Transform2D_GetPosition = &Read;
        bindings.Transform2D_SetPosition = &Write;
        bindings.Entity_HasComponent = &Has;
        bindings.Entity_HasComponentByTypeId = &HasId;
        bindings.Entity_IsValid = &Valid;
        bindings.Component_GetTypeId = &TypeId;
        NativeCallbacks.Bindings = bindings;
    }

    public void Dispose()
    {
        Entity.ClearManagedComponentStore();
        NativeCallbacks.Bindings = m_Previous;
    }

    [UnmanagedCallersOnly] private static int Valid(ulong id) => s_Alive ? 1 : 0;
    [UnmanagedCallersOnly] private static uint TypeId(byte* name) => 81;
    [UnmanagedCallersOnly] private static int Has(ulong id, byte* name) { ++s_Lookups; return s_Attached ? 1 : 0; }
    [UnmanagedCallersOnly] private static int HasId(ulong id, uint type) { ++s_Lookups; return s_Attached ? 1 : 0; }

    [UnmanagedCallersOnly]
    private static int Read(ulong id, float* x, float* y)
    {
        ++s_Reads;
        *x = 2;
        *y = 3;
        return s_Attached ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int Write(ulong id, float x, float y)
    {
        ++s_Writes;
        return s_Attached ? 1 : 0;
    }

    [Fact]
    public void SuccessfulAccessUsesOneBindingPerOperation()
    {
        var transform = Entity.FromID(775).Transform2D;
        s_Lookups = 0;
        Assert.Equal(new Vector2(2, 3), transform.Position);
        transform.WorldPosition = new Vector2(4, 5);
        Assert.Equal((1, 1, 0), (s_Reads, s_Writes, s_Lookups));
    }

    [Theory]
    [InlineData(true, "entity 775")]
    [InlineData(false, "a live entity")]
    public void MissingTransformPreservesErrors(bool alive, string message)
    {
        var transform = Entity.FromID(775).Transform2D;
        s_Attached = false;
        s_Alive = alive;
        Assert.Contains(message, Assert.Throws<InvalidOperationException>(() => transform.Position).Message);
        Assert.Contains(message, Assert.Throws<InvalidOperationException>(() => transform.Position = default).Message);
    }
}
