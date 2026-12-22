using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

// Fake natives hold one controller so the wrapper's packing, Move/Jump forwarding and state decoding are checked.
[Collection(NativeCallbacksCollection.Name)]
public unsafe class CharacterController3DTests : IDisposable
{
    private const ulong k_Player = 95001;
    private readonly NativeBindingsStruct m_Previous;
    private static readonly float[] s_Settings = new float[12];
    private static readonly float[] s_State = new float[9];
    private static int s_Flags;
    private static float s_JumpSpeed;
    private static ulong s_LastId;

    public CharacterController3DTests()
    {
        m_Previous = NativeCallbacks.Bindings;
        var b = m_Previous;
        b.Entity_HasComponent = &Has;
        b.Entity_HasComponentByTypeId = &HasId;
        b.Entity_IsValid = &Valid;
        b.Component_GetTypeId = &TypeId;
        b.CharacterController3D_Get = &Get;
        b.CharacterController3D_Set = &Set;
        b.CharacterController3D_Move = &Move;
        b.CharacterController3D_Jump = &Jump;
        b.CharacterController3D_GetState = &GetState;
        NativeCallbacks.Bindings = b;
        float[] defaults = { 0.4f, 1.8f, 0, 0.9f, 0, 45, 0.3f, 0.02f, 1, 1, 0, 0 };
        defaults.CopyTo(s_Settings, 0);
        Array.Clear(s_State);
        s_Flags = 0;
        s_JumpSpeed = 0;
    }

    public void Dispose()
    {
        Entity.ClearManagedComponentStore();
        NativeCallbacks.Bindings = m_Previous;
    }

    [UnmanagedCallersOnly] private static int Has(ulong id, byte* name) => 1;
    [UnmanagedCallersOnly] private static int HasId(ulong id, uint type) => 1;
    [UnmanagedCallersOnly] private static int Valid(ulong id) => 1;
    [UnmanagedCallersOnly] private static uint TypeId(byte* name) => 82;

    [UnmanagedCallersOnly]
    private static void Get(ulong id, float* values, int count)
    {
        s_LastId = id;
        for (int i = 0; i < Math.Min(count, s_Settings.Length); ++i) values[i] = s_Settings[i];
    }

    [UnmanagedCallersOnly]
    private static void Set(ulong id, float* values, int count)
    {
        s_LastId = id;
        for (int i = 0; i < Math.Min(count, s_Settings.Length); ++i) s_Settings[i] = values[i];
    }

    [UnmanagedCallersOnly]
    private static void Move(ulong id, float x, float y, float z)
    {
        s_LastId = id;
        s_State[6] = x; s_State[7] = y; s_State[8] = z;
    }

    [UnmanagedCallersOnly]
    private static int Jump(ulong id, float speed)
    {
        if ((s_Flags & 1) == 0) return 0;
        s_JumpSpeed = speed;
        return 1;
    }

    [UnmanagedCallersOnly]
    private static int GetState(ulong id, float* values, int count)
    {
        for (int i = 0; i < Math.Min(count, s_State.Length); ++i) values[i] = s_State[i];
        return s_Flags;
    }

    private static CharacterController3D Player => new Entity(k_Player).GetComponent<CharacterController3D>()!;

    [Fact]
    public void SettingsRoundTripThroughThePackedLayout()
    {
        var controller = Player;
        Assert.Equal(0.4f, controller.Radius);
        Assert.Equal(new Vector3(0, 0.9f, 0), controller.Center);
        controller.Height = 2.2f;
        controller.MaxSlope = 35;
        controller.StepHeight = 0.45f;
        controller.SkinWidth = 0.05f;
        controller.GravityScale = 2;
        controller.Interpolate = false;
        Assert.False(controller.HasBody);
        controller.HasBody = true;
        controller.PushStrength = 150;
        controller.Center = new Vector3(0.1f, 1.1f, 0.2f);
        Assert.Equal(k_Player, s_LastId);
        Assert.Equal(new[] { 0.4f, 2.2f, 0.1f, 1.1f, 0.2f, 35f, 0.45f, 0.05f, 2f, 0f, 1f, 150f }, s_Settings);
        Assert.True(controller.HasBody);
        Assert.Equal(150f, controller.PushStrength);
        Assert.False(controller.Interpolate);
        Assert.Equal(0.45f, controller.StepHeight);
    }

    [Fact]
    public void MoveJumpAndStateAreForwarded()
    {
        var controller = Player;
        controller.Move(new Vector3(3, 1, -2));
        Assert.Equal(new Vector3(3, 1, -2), controller.MoveVelocity);

        Assert.False(controller.IsGrounded);
        Assert.False(controller.Jump(5));
        Assert.Equal(0f, s_JumpSpeed);

        s_Flags = 1;
        s_State[0] = 1; s_State[1] = 2; s_State[2] = 3;
        s_State[3] = 0; s_State[4] = 1; s_State[5] = 0;
        Assert.True(controller.IsGrounded);
        Assert.False(controller.IsOnSteepGround);
        Assert.True(controller.Jump(5));
        Assert.Equal(5f, s_JumpSpeed);
        Assert.Equal(new Vector3(1, 2, 3), controller.Velocity);
        Assert.Equal(new Vector3(0, 1, 0), controller.GroundNormal);

        s_Flags = 2;
        Assert.False(controller.IsGrounded);
        Assert.True(controller.IsOnSteepGround);
    }
}
