using System.Diagnostics;
using System;

namespace Funke;
/// <summary>A random sequence with its own state, for seeded or per-system randomness. <see cref="RandomHandler"/> is the shared generator for ordinary gameplay code and <see cref="ParallelRandom"/> the thread-safe one for jobs.</summary>
public sealed class Random
{
    private ulong state;
    private ulong seed;

    public Random(ulong seed)
    {
        SetSeed(seed);
    }

    public Random()
    {
        RemoveSeed();
    }

    private ulong NextState()
    {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return state * 2685821657736338717UL;
    }

    public void SetSeed(ulong seed)
    {
        this.seed = seed;
        // xorshift* has a fixed point at 0 (state stays 0 -> every draw is 0); remap the zero seed.
        state = seed != 0 ? seed : 0x9E3779B97F4A7C15UL;
    }
    public void RemoveSeed()
    {
        ulong t = (ulong)DateTime.Now.Ticks;
        ulong g = (ulong)Guid.NewGuid().GetHashCode();
        ulong s = (ulong)Stopwatch.GetTimestamp();
        SetSeed(t ^ g ^ s);
    }

    /// <summary>The seed the sequence started from: the value given to <see cref="SetSeed"/>, or the one <see cref="RemoveSeed"/> picked. Drawing numbers does not change it.</summary>
    public ulong GetSeed() => seed;

    public Vector2 InsideUnitCircle()
    {
        double radius = Math.Sqrt(NextDouble());
        double angle = Math.Tau * NextDouble();
        return new((float)(radius * Math.Cos(angle)), (float)(radius * Math.Sin(angle)));
    }

    public Vector3 OnUnitSphere()
    {
        double z = 2 * NextDouble() - 1;
        double radius = Math.Sqrt((1 - z) * (1 + z));
        double angle = Math.Tau * NextDouble();
        return new((float)(radius * Math.Cos(angle)), (float)(radius * Math.Sin(angle)), (float)z);
    }

    public Vector3 InsideUnitSphere() => OnUnitSphere() * (float)Math.Cbrt(NextDouble());

    public Quaternion UniformRotation()
    {
        double u = NextDouble();
        double a = Math.Tau * NextDouble(), b = Math.Tau * NextDouble();
        double r = Math.Sqrt(1 - u), s = Math.Sqrt(u);
        return new((float)(r * Math.Sin(a)), (float)(r * Math.Cos(a)), (float)(s * Math.Sin(b)), (float)(s * Math.Cos(b)));
    }

    public int WeightedIndex(ReadOnlySpan<float> weights)
    {
        double total = 0;
        foreach (float weight in weights)
        {
            if (!float.IsFinite(weight) || weight < 0) throw new ArgumentOutOfRangeException(nameof(weights));
            total += weight;
        }
        if (total == 0) throw new ArgumentException("A positive weight is required.", nameof(weights));
        double draw = NextDouble() * total;
        double end = 0;
        int lastPositive = 0;
        for (int i = 0; i < weights.Length; ++i)
        {
            if (weights[i] > 0) lastPositive = i;
            end += weights[i];
            if (draw < end) return i;
        }
        return lastPositive;
    }

    public void Shuffle<T>(Span<T> values)
    {
        for (int i = values.Length - 1; i > 0; --i)
        {
            uint count = (uint)i + 1;
            // Reject the incomplete interval before reducing to [0, count).
            uint lowerBound = unchecked(0u - count) % count;
            uint sample;
            do { sample = (uint)(NextState() >> 32); } while (sample < lowerBound);
            int j = (int)(sample % count);
            (values[i], values[j]) = (values[j], values[i]);
        }
    }

    private uint NextBelow(uint count)
    {
        // xorshift* visits 1..ulong.MaxValue. Reject the incomplete group before taking the remainder.
        ulong remainder = ulong.MaxValue % count;
        ulong sample;
        do { sample = NextState(); } while (sample <= remainder);
        return (uint)(sample % count);
    }

    public bool NextBool() => NextInt(0, 2) == 0;

    public byte NextByte()
    {
        return (byte)(NextState() & 0xFF);
    }
    public byte NextByte(byte max)
    {
        if (max <= 0) throw new ArgumentOutOfRangeException(nameof(max));
        return (byte)NextBelow(max);
    }
    public byte NextByte(byte min, byte max)
    {
        if (min >= max) throw new ArgumentOutOfRangeException($"Next({min},{max}) is wrong, min can't be more or equal to max.");
        return (byte)(min + NextBelow((uint)(max - min)));
    }

    public int NextInt()
    {
        return (int)(NextState() & 0x7FFFFFFF);
    }
    public int NextInt(int max)
    {
        if (max <= 0) throw new ArgumentOutOfRangeException(nameof(max));
        return (int)NextBelow((uint)max);
    }
    public int NextInt(int min, int max)
    {
        if (min >= max) throw new ArgumentOutOfRangeException($"Next({min},{max}) is wrong, min can't be more or equal to max.");
        uint range = (uint)((long)max - min);
        return (int)(min + NextBelow(range));
    }

    public double NextDouble()
    {
        // 53-bit mantissa / 2^53 stays in [0,1): worst case 1 - 2^-53, never exactly 1.0.
        return (NextState() >> 11) * (1.0 / 9007199254740992.0);
    }
    public double NextDouble(double max) => NextDouble(0, max);

    public double NextDouble(double min, double max)
    {
        if (!double.IsFinite(min)) throw new ArgumentOutOfRangeException(nameof(min));
        if (!double.IsFinite(max) || max <= min) throw new ArgumentOutOfRangeException(nameof(max));
        double t = NextDouble();
        double span = max - min;
        double value = double.IsFinite(span) ? min + t * span : (1 - t) * min + t * max;
        return value < max ? value : double.BitDecrement(max);
    }

    public float NextFloat()
    {
        // Build from 24 bits directly: (float)NextDouble() would round 1 - 2^-53 up to 1.0f.
        // Worst case 1 - 2^-24 = 0.99999994f, so the result stays in [0,1).
        return (NextState() >> 40) * (1.0f / 16777216.0f);
    }
    public float NextFloat(float max) => NextFloat(0, max);

    public float NextFloat(float min, float max)
    {
        if (!float.IsFinite(min)) throw new ArgumentOutOfRangeException(nameof(min));
        if (!float.IsFinite(max) || max <= min) throw new ArgumentOutOfRangeException(nameof(max));
        float t = NextFloat();
        float span = max - min;
        float value = float.IsFinite(span) ? min + t * span : (1 - t) * min + t * max;
        return value < max ? value : float.BitDecrement(max);
    }

    public Color NextColor() => new Color(NextFloat(), NextFloat(), NextFloat());

    public string NextString(int length = 10, string? charset = null)
    {
        charset ??= TextUtils.Letters;
        int charsetLength = charset.Length;

        string code = string.Empty;

        for (int i = 0; i < length; i++)
            code += charset[NextInt(charsetLength)];

        return code;
    }

    public T Next<T>() where T : IComparable<T>
    {
        if (typeof(T) == typeof(int))
        {
            int result = NextInt();
            return (T)(object)result;
        }
        else if (typeof(T) == typeof(float))
        {
            float result = NextFloat();
            return (T)(object)result;
        }
        else if (typeof(T) == typeof(double))
        {
            double result = NextDouble();
            return (T)(object)result;
        }
        else if(typeof(T) == typeof(byte))
        {
            byte result = NextByte();
            return (T)(object)result;
        }
        else if (typeof(T) == typeof(bool))
        {
            bool result = NextBool();
            return (T)(object)result;
        }
        else if(typeof(T) == typeof(string))
        {
            string result = NextString();
            return (T)(object)result;
        }
        else if (typeof(T) == typeof(Color))
        {
            return (T)(object)new Color(NextFloat(), NextFloat(), NextFloat());
        }

        throw new NotSupportedException($"Type '{typeof(T)}' is not supported.");
    }

    public T Next<T>(T max) where T : IComparable<T>
    {
        if (typeof(T) == typeof(int))
        {
            int result = NextInt(Convert.ToInt32(max));
            return (T)(object)result;
        }

        if (typeof(T) == typeof(float))
        {
            float result = NextFloat(Convert.ToSingle(max));
            return (T)(object)result;
        }

        if (typeof(T) == typeof(double))
        {
            double result = NextDouble(Convert.ToDouble(max));
            return (T)(object)result;
        }

        if (typeof(T) == typeof(byte))
        {
            byte result = NextByte(Convert.ToByte(max));
            return (T)(object)result;
        }

        throw new NotSupportedException($"Type '{typeof(T)}' is not supported.");
    }

    public T Next<T>(T min, T max) where T : IComparable<T>
    {
        if (typeof(T) == typeof(int))
        {
            int result = NextInt(Convert.ToInt32(min), Convert.ToInt32(max));
            return (T)(object)result;
        }
        else if (typeof(T) == typeof(float))
        {
            float result = NextFloat(Convert.ToSingle(min), Convert.ToSingle(max));
            return (T)(object)result;
        }
        else if(typeof(T) == typeof(double))
        {
            double result = NextDouble(Convert.ToDouble(min), Convert.ToDouble(max));
            return (T)(object)result;
        }
        else if (typeof(T) == typeof(byte))
        {
            byte result = NextByte(Convert.ToByte(min), Convert.ToByte(max));
            return (T)(object)result;
        }

        throw new NotSupportedException($"Type '{typeof(T)}' is not supported.");
    }
}
