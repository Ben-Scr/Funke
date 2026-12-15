using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe sealed class FixedStepBindingTests : IDisposable
{
    private readonly NativeBindingsStruct m_Previous = NativeCallbacks.Bindings;
    private static readonly float[] s_Fields = new float[21];

    public FixedStepBindingTests()
    {
        Array.Clear(s_Fields);
        NativeCallbacks.Bindings.Entity_HasComponent = &Has;
        NativeCallbacks.Bindings.Component_GetTypeId = &TypeId;
        NativeCallbacks.Bindings.Entity_HasComponentByTypeId = &HasByType;
        NativeCallbacks.Bindings.SkinnedMeshRenderer_Get = &Read;
        NativeCallbacks.Bindings.SkinnedMeshRenderer_Set = &Write;
        NativeCallbacks.Bindings.Rigidbody2D_GetDynamics = &Read;
        NativeCallbacks.Bindings.Rigidbody2D_SetDynamics = &WriteDynamics;
    }

    public void Dispose() => NativeCallbacks.Bindings = m_Previous;

    [UnmanagedCallersOnly] private static int Has(ulong id, byte* name) => id == 42 ? 1 : 0;
    [UnmanagedCallersOnly] private static uint TypeId(byte* name) => 0;
    [UnmanagedCallersOnly] private static int HasByType(ulong id, uint type) => id == 42 ? 1 : 0;

    [UnmanagedCallersOnly]
    private static void Read(ulong id, float* buffer, int count)
    {
        if (id == 42) s_Fields.AsSpan(0, Math.Min(count, s_Fields.Length)).CopyTo(new Span<float>(buffer, count));
    }

    [UnmanagedCallersOnly]
    private static void WriteDynamics(ulong id, float* buffer, int count)
    {
        // The native setter takes only writable values, omitting inertia and both centers of mass.
        if (id != 42 || count != 5) return;
        new ReadOnlySpan<float>(buffer, 3).CopyTo(s_Fields);
        s_Fields[8] = buffer[3];
        s_Fields[9] = buffer[4];
    }

    [UnmanagedCallersOnly]
    private static void Write(ulong id, float* buffer, int count)
    {
        if (id == 42) new ReadOnlySpan<float>(buffer, Math.Min(count, s_Fields.Length)).CopyTo(s_Fields);
    }

    [Fact]
    public void CompoundOptInRoundTripsWithoutChangingInertia()
    {
        var body = new Rigidbody2D { Entity = new Entity(42) };
        s_Fields[3] = 5;
        Assert.False(body.CompoundChildren);
        body.CompoundChildren = true;
        Assert.Equal(1f, s_Fields[9]);
        Assert.True(body.CompoundChildren);
        body.CompoundChildren = false;
        Assert.Equal(0f, s_Fields[9]);
        Assert.Equal(5f, body.Inertia);
    }

    [Fact]
    public void ScriptReadsWorldMotionAndYawWithoutConsumingTheStep()
    {
        var mesh = new SkinnedMeshRenderer { Entity = new Entity(42) };
        mesh.RootMotion = RootMotionMode.Script;
        mesh.RootMotionAxes = RootMotionAxes.Horizontal | RootMotionAxes.Yaw;
        Assert.Equal((float)RootMotionMode.Script, s_Fields[15]);
        Assert.Equal(5f, s_Fields[16]);
        s_Fields[17] = -1;
        s_Fields[18] = 2;
        s_Fields[19] = 3;
        s_Fields[20] = -45;
        Assert.Equal(new Vector3(-1, 2, 3), mesh.RootMotionDeltaPosition);
        Assert.Equal(-45f, mesh.RootMotionDeltaYaw);
        Assert.Equal(new Vector3(-1, 2, 3), mesh.RootMotionDeltaPosition);
        Array.Clear(s_Fields, 17, 4);
        Assert.Equal(Vector3.Zero, mesh.RootMotionDeltaPosition);
        Assert.Equal(0f, mesh.RootMotionDeltaYaw);
    }
}
