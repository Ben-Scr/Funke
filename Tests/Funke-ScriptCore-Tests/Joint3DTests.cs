using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

// Fake natives hold one packed joint per kind so the wrappers' indices, kinds and state decoding are checked.
[Collection(NativeCallbacksCollection.Name)]
public unsafe class Joint3DTests : IDisposable
{
    private const ulong k_Door = 96001;
    private const ulong k_Frame = 96002;
    private readonly NativeBindingsStruct m_Previous;
    private static readonly float[][] s_Values = { new float[8], new float[17], new float[13] };
    private static readonly float[] s_State = new float[11];
    private static ulong s_Connected;
    private static int s_LastKind;

    public Joint3DTests()
    {
        m_Previous = NativeCallbacks.Bindings;
        var b = m_Previous;
        b.Entity_HasComponent = &Has;
        b.Entity_HasComponentByTypeId = &HasId;
        b.Entity_IsValid = &Valid;
        b.Component_GetTypeId = &TypeId;
        b.Joint3D_Get = &Get;
        b.Joint3D_Set = &Set;
        b.Joint3D_GetConnectedBody = &GetConnected;
        b.Joint3D_SetConnectedBody = &SetConnected;
        b.Joint3D_GetState = &GetState;
        NativeCallbacks.Bindings = b;
        foreach (var values in s_Values) Array.Clear(values);
        Array.Clear(s_State);
        s_Connected = 0;
        s_LastKind = -1;
    }

    public void Dispose()
    {
        Entity.ClearManagedComponentStore();
        NativeCallbacks.Bindings = m_Previous;
    }

    [UnmanagedCallersOnly] private static int Has(ulong id, byte* name) => 1;
    [UnmanagedCallersOnly] private static int HasId(ulong id, uint type) => 1;
    [UnmanagedCallersOnly] private static int Valid(ulong id) => 1;
    [UnmanagedCallersOnly] private static uint TypeId(byte* name) => 83;

    [UnmanagedCallersOnly]
    private static int Get(ulong id, int kind, float* values, int count)
    {
        s_LastKind = kind;
        float[] stored = s_Values[kind];
        int n = Math.Min(count, stored.Length);
        for (int i = 0; i < n; ++i) values[i] = stored[i];
        return n;
    }

    [UnmanagedCallersOnly]
    private static void Set(ulong id, int kind, float* values, int count)
    {
        s_LastKind = kind;
        float[] stored = s_Values[kind];
        for (int i = 0; i < Math.Min(count, stored.Length); ++i) stored[i] = values[i];
    }

    [UnmanagedCallersOnly] private static ulong GetConnected(ulong id, int kind) => s_Connected;
    [UnmanagedCallersOnly] private static void SetConnected(ulong id, int kind, ulong connected) => s_Connected = connected;

    [UnmanagedCallersOnly]
    private static void GetState(ulong id, int kind, float* values, int count)
    {
        s_LastKind = kind;
        for (int i = 0; i < Math.Min(count, s_State.Length); ++i) values[i] = s_State[i];
    }

    private static Entity Door => new(k_Door);

    [Fact]
    public void HingeFieldsUseTheirPackedSlots()
    {
        var hinge = Door.GetComponent<HingeJoint3D>()!;
        hinge.Anchor = new Vector3(-0.5f, 0, 0);
        hinge.ConnectedAnchor = new Vector3(1, 2, 3);
        hinge.CollideConnected = true;
        hinge.Axis = new Vector3(0, 0, 1);
        hinge.EnableLimit = true;
        hinge.LowerAngle = -0.5f;
        hinge.UpperAngle = 1.25f;
        hinge.EnableMotor = true;
        hinge.MotorSpeed = 2;
        hinge.MaxMotorTorque = 40;
        Assert.Equal(1, s_LastKind);
        Assert.Equal(new[] { -0.5f, 0, 0, 1, 2, 3, 0, 1, 0, 0, 1, 1, -0.5f, 1.25f, 1, 2, 40 }, s_Values[1]);
        Assert.Equal(new Vector3(0, 0, 1), hinge.Axis);
        Assert.Equal(1.25f, hinge.UpperAngle);

        hinge.ConnectedBody = new Entity(k_Frame);
        Assert.Equal(k_Frame, hinge.ConnectedBody!.ID);
        hinge.ConnectedBody = null;
        Assert.Null(hinge.ConnectedBody);
    }

    [Fact]
    public void DistanceAndFixedUseTheirKindsAndState()
    {
        var rope = Door.GetComponent<DistanceJoint3D>()!;
        rope.AutoConfigureDistance = true;
        rope.MinDistance = 0.25f;
        rope.MaxDistance = 2.5f;
        rope.SpringFrequency = 3;
        rope.SpringDamping = 0.5f;
        Assert.Equal(2, s_LastKind);
        Assert.Equal(new[] { 1f, 0.25f, 2.5f, 3f, 0.5f }, s_Values[2][8..]);

        s_State[0] = 1;
        s_State[1] = 4; s_State[2] = 5; s_State[3] = 6;
        s_State[4] = 7; s_State[5] = 8; s_State[6] = 9;
        s_State[7] = 0.3f; s_State[8] = 1.5f; s_State[9] = 12; s_State[10] = 2.1f;
        Assert.True(rope.IsCreated);
        Assert.Equal(2.1f, rope.CurrentDistance);
        Assert.Equal(new Vector3(4, 5, 6), rope.ReactionForce);

        var hinge = Door.GetComponent<HingeJoint3D>()!;
        Assert.Equal(0.3f, hinge.JointAngle);
        Assert.Equal(1.5f, hinge.JointSpeed);
        Assert.Equal(12f, hinge.MotorTorque);

        var weld = Door.GetComponent<FixedJoint3D>()!;
        weld.AutoConfigureConnectedAnchor = true;
        Assert.Equal(0, s_LastKind);
        Assert.Equal(1f, s_Values[0][6]);
        Assert.Equal(new Vector3(7, 8, 9), weld.ReactionTorque);
    }
}
