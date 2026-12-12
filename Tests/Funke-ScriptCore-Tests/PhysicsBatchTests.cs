using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Funke.Physics;
using Xunit;

namespace FunkeScriptCoreTests;

// Fake batch natives record what one call received, so id conversion, packing and argument checks are verified.
[Collection(NativeCallbacksCollection.Name)]
public unsafe class PhysicsBatchTests : IDisposable
{
    private readonly NativeBindingsStruct m_Previous;
    private static ulong[] s_Ids = Array.Empty<ulong>();
    private static float[] s_Values = Array.Empty<float>();
    private static int s_Calls, s_Op, s_Mode, s_Wake;
    // Which outputs the last read asked for (bit 0 positions, 1 linear, 2 angular velocities).
    private static int s_Outputs;

    public PhysicsBatchTests()
    {
        m_Previous = NativeCallbacks.Bindings;
        var b = m_Previous;
        b.Rigidbody2D_ReadBatch = &Read2D;
        b.Rigidbody2D_WriteBatch = &Write2D;
        b.Rigidbody3D_ReadBatch = &Read3D;
        b.Rigidbody3D_WriteBatch = &Write3D;
        NativeCallbacks.Bindings = b;
        s_Calls = 0;
        s_Outputs = s_Op = s_Mode = s_Wake = -1;
    }

    public void Dispose() => NativeCallbacks.Bindings = m_Previous;

    private static void Record(ulong* ids, int count, float* values, int stride)
    {
        ++s_Calls;
        s_Ids = new ReadOnlySpan<ulong>(ids, count).ToArray();
        s_Values = new ReadOnlySpan<float>(values, count * stride).ToArray();
    }

    // Reads answer id * 10 + component index (+ 100 per output); ids of 0 count as missing.
    private static int Fill(ulong* ids, int count, int stride, params IntPtr[] outputs)
    {
        ++s_Calls;
        s_Outputs = 0;
        int found = 0;
        for (int o = 0; o < outputs.Length; ++o)
        {
            if (outputs[o] == IntPtr.Zero) continue;
            s_Outputs |= 1 << o;
            float* values = (float*)outputs[o];
            for (int i = 0; i < count; ++i)
                for (int c = 0; c < stride; ++c)
                    values[i * stride + c] = ids[i] == 0 ? 0 : ids[i] * 10 + (ulong)c + 100ul * (ulong)o;
        }
        for (int i = 0; i < count; ++i)
            if (ids[i] != 0) ++found;
        return found;
    }

    [UnmanagedCallersOnly]
    private static int Read2D(ulong* ids, int count, float* positions, float* velocities)
        => Fill(ids, count, 2, (IntPtr)positions, (IntPtr)velocities);

    [UnmanagedCallersOnly]
    private static int Write2D(ulong* ids, int count, int op, float* values, int wake)
    {
        s_Op = op; s_Wake = wake;
        Record(ids, count, values, 2);
        return count;
    }

    [UnmanagedCallersOnly]
    private static int Read3D(ulong* ids, int count, float* positions, float* linear, float* angular)
        => Fill(ids, count, 3, (IntPtr)positions, (IntPtr)linear, (IntPtr)angular);

    [UnmanagedCallersOnly]
    private static int Write3D(ulong* ids, int count, int op, int mode, float* values)
    {
        s_Op = op; s_Mode = mode;
        Record(ids, count, values, 3);
        return count;
    }

    [Fact]
    public void EntitySpansBecomeOneCallWithNullsAsZero()
    {
        Entity?[] bodies = { new Entity(5), null, new Entity(7) };
        var velocities = new Vector2[] { new(1, 2), new(3, 4), new(5, 6) };

        Assert.Equal(3, Physics2D.SetLinearVelocities(bodies!, velocities));
        Assert.Equal(1, s_Calls);
        Assert.Equal(0, s_Op);
        Assert.Equal(new ulong[] { 5, 0, 7 }, s_Ids);
        Assert.Equal(new float[] { 1, 2, 3, 4, 5, 6 }, s_Values);

        var read = new Vector2[3];
        Assert.Equal(2, Physics2D.GetLinearVelocities(bodies!, read));
        Assert.Equal(0b10, s_Outputs);
        Assert.Equal(new Vector2(150, 151), read[0]);
        Assert.Equal(new Vector2(0, 0), read[1]);
        Assert.Equal(new Vector2(170, 171), read[2]);

        Assert.Equal(2, Physics2D.GetPositions(bodies!, read));
        Assert.Equal(0b01, s_Outputs);
        Assert.Equal(new Vector2(50, 51), read[0]);

        var positions = new Vector2[3];
        s_Calls = 0;
        Assert.Equal(2, Physics2D.GetPositionsAndVelocities(bodies!, positions, read));
        Assert.Equal(1, s_Calls);
        Assert.Equal(0b11, s_Outputs);
        Assert.Equal(new Vector2(70, 71), positions[2]);
        Assert.Equal(new Vector2(170, 171), read[2]);
    }

    [Fact]
    public void ImpulsesAndForcesCarryOpAndWake2D()
    {
        ulong[] ids = { 11, 12 };
        var values = new Vector2[] { new(1, 0), new(0, 1) };

        Physics2D.ApplyImpulses(ids, values, wake: false);
        Assert.Equal(1, s_Op);
        Assert.Equal(0, s_Wake);
        Assert.Equal(ids, s_Ids);

        Physics2D.ApplyForces(ids, values);
        Assert.Equal(2, s_Op);
        Assert.Equal(1, s_Wake);
    }

    [Fact]
    public void Batches3DPackVector3AndForceMode()
    {
        ulong[] ids = { 21, 22 };
        var values = new Vector3[] { new(1, 2, 3), new(4, 5, 6) };

        Physics3D.SetLinearVelocities(ids, values);
        Assert.Equal(0, s_Op);
        Assert.Equal(new float[] { 1, 2, 3, 4, 5, 6 }, s_Values);

        Physics3D.SetAngularVelocities(ids, values);
        Assert.Equal(1, s_Op);

        Physics3D.AddForces(ids, values, ForceMode3D.Acceleration);
        Assert.Equal(2, s_Op);
        Assert.Equal((int)ForceMode3D.Acceleration, s_Mode);

        Physics3D.ApplyImpulses(new[] { new Entity(21), new Entity(22) }, values);
        Assert.Equal((int)ForceMode3D.Impulse, s_Mode);
        Assert.Equal(ids, s_Ids);

        var read = new Vector3[2];
        Assert.Equal(2, Physics3D.GetAngularVelocities(ids, read));
        Assert.Equal(0b100, s_Outputs);
        Assert.Equal(new Vector3(420, 421, 422), read[1]);
        Physics3D.GetLinearVelocities(ids, read);
        Assert.Equal(0b010, s_Outputs);
        Physics3D.GetPositions(ids, read);
        Assert.Equal(0b001, s_Outputs);

        var linear = new Vector3[2];
        Physics3D.GetPositionsAndVelocities(ids, read, linear);
        Assert.Equal(0b011, s_Outputs);
        Assert.Equal(new Vector3(320, 321, 322), linear[1]);
        Physics3D.GetPositionsAndVelocities(ids, read, linear, new Vector3[2]);
        Assert.Equal(0b111, s_Outputs);
    }

    [Fact]
    public void ShortSpansThrowAndEmptyBatchesSkipTheNativeCall()
    {
        ulong[] ids = { 1, 2, 3 };
        Assert.Throws<ArgumentException>(() => Physics2D.SetLinearVelocities(ids, new Vector2[2]));
        Assert.Throws<ArgumentException>(() => Physics3D.GetPositions(ids, new Vector3[1]));
        Assert.Throws<ArgumentException>(() => Physics2D.GetPositionsAndVelocities(ids, new Vector2[3], Span<Vector2>.Empty));
        Assert.Throws<ArgumentException>(() => Physics3D.GetPositionsAndVelocities(ids, new Vector3[3], new Vector3[3], new Vector3[2]));
        Assert.Equal(0, s_Calls);

        Assert.Equal(0, Physics2D.ApplyImpulses(ReadOnlySpan<ulong>.Empty, ReadOnlySpan<Vector2>.Empty));
        Assert.Equal(0, Physics3D.GetLinearVelocities(ReadOnlySpan<Entity>.Empty, Span<Vector3>.Empty));
        Assert.Equal(0, s_Calls);

        // Longer value spans are fine: only the first bodies.Length entries are used.
        Assert.Equal(3, Physics2D.SetLinearVelocities(ids, new Vector2[5]));
        Assert.Equal(6, s_Values.Length);
    }
}
