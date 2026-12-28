using System;
using Funke.Interop;

namespace Funke.Jobs;

/// <summary>Blittable per-frame snapshot for parallel jobs: ECB writer, delta time, frame number, and base RNG seed. Construct via <see cref="ForFrame"/> on the main thread.</summary>
public readonly struct JobContext
{
    /// <summary>Thread-safe parallel writer for structural changes.</summary>
    public readonly EntityCommandBuffer.ParallelWriter Ecb;

    /// <summary>Scaled delta-time at snapshot time. See <see cref="Time.DeltaTime"/>.</summary>
    public readonly float DeltaTime;

    /// <summary>Frame counter at snapshot time. See <see cref="Time.FrameCount"/>.</summary>
    public readonly int FrameNumber;

    /// <summary>Base seed for <see cref="GetRng"/>, derived from the frame number when zero was passed. Even a fixed seed does not replay bit-identically, because the thread that runs a batch is part of the seed; for that, seed a <see cref="Funke.Random"/> from the job index.</summary>
    public readonly uint BaseSeed;

    public JobContext(
        EntityCommandBuffer.ParallelWriter ecb,
        float deltaTime,
        int frameNumber,
        uint baseSeed)
    {
        Ecb = ecb;
        DeltaTime = deltaTime;
        FrameNumber = frameNumber;
        // GetRng XORs in the frame salt. Shift it here so the two contributions cannot cancel.
        BaseSeed = baseSeed != 0u ? baseSeed : (JobRandom.FrameSalt(frameNumber) << 1) | 1u;
    }

    /// <summary>Returns a <see cref="JobRandom"/> seeded from <see cref="BaseSeed"/>, the frame and the calling thread. Call once per Execute and reuse it: every call on the same thread restarts the same sequence.</summary>
    public JobRandom GetRng() => JobRandom.ForCurrentWorker(BaseSeed, FrameNumber);

    /// <summary>Snapshot frame state for parallel dispatch. Call on the main thread; safe to copy into worker job structs.</summary>
    public static JobContext ForFrame(
        EntityCommandBuffer.ParallelWriter ecb,
        uint baseSeed = 0u)
    {
        float dt = InternalCalls.Application_GetDeltaTime();
        int frame = InternalCalls.Time_GetFrameCount();

        return new JobContext(ecb, dt, frame, baseSeed);
    }
}

/// <summary>Small xorshift32 RNG with one sequence per thread. Construct via <see cref="JobContext.GetRng"/>; outside jobs use <see cref="Funke.ParallelRandom"/> instead.</summary>
public struct JobRandom
{
    private uint m_State;

    internal static uint FrameSalt(int frame) => unchecked((uint)frame * 0x9E3779B1u);

    public static JobRandom ForCurrentWorker(uint baseSeed, int frame)
    {
        uint threadSalt = unchecked((uint)Environment.CurrentManagedThreadId);
        uint frameSalt = FrameSalt(frame);
        uint state = baseSeed ^ threadSalt ^ frameSalt;
        if (state == 0u) state = 1u; // xorshift cannot start from zero
        return new JobRandom { m_State = state };
    }

    /// <summary>Uniform random uint in [1, uint.MaxValue]. Marsaglia xorshift32, 2^32-1 period. Not cryptographic.</summary>
    public uint NextUInt()
    {
        uint x = m_State == 0 ? 1u : m_State;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        m_State = x;
        return x;
    }

    /// <summary>Uniform random float in [0, 1).</summary>
    public float NextFloat01()
    {
        return (NextUInt() >> 8) * (1.0f / 16777216.0f);
    }

    /// <summary>Uniform random float in [min, max).</summary>
    public float NextFloat(float min, float max)
    {
        if (!float.IsFinite(min)) throw new ArgumentOutOfRangeException(nameof(min));
        if (!float.IsFinite(max) || max <= min) throw new ArgumentOutOfRangeException(nameof(max));
        float value = Mathf.LerpUnclamped(min, max, NextFloat01());
        return value < max ? value : float.BitDecrement(max);
    }

    /// <summary>Uniform random int in [min, max). Returns <paramref name="min"/> when the range is empty.</summary>
    public int NextInt(int min, int max)
    {
        if (max <= min) return min;
        uint range = unchecked((uint)(max - min));
        uint remainder = uint.MaxValue % range;
        uint sample;
        do { sample = NextUInt(); } while (sample <= remainder);
        return (int)(min + (sample % range));
    }
}
