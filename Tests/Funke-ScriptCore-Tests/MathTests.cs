using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

public class Vector2Tests
{
    [Fact]
    public void StepsAndRotationsRetainSmallAndLargeFiniteInputs()
    {
        Assert.Equal(Vector2.Zero, Vector2.MoveTowards(Vector2.Zero, new(1e-7f, 0), 0));
        Assert.Equal(1e-8f, Vector2.MoveTowards(Vector2.Zero, new(1e-7f, 0), 1e-8f).X);
        Assert.Equal(-1e38f, Vector2.MoveTowards(new(-2e38f, 0), new(2e38f, 0), 1e38f).X);
        foreach (float degrees in new[] { -1e11f, 1e11f, float.MaxValue })
        {
            var expected = Quaternion.Euler(0, 0, degrees % 360f);
            Assert.InRange(Quaternion.Angle(expected, Quaternion.Euler(0, 0, degrees)), 0f, .001f);
            Assert.InRange(Quaternion.Angle(expected, Quaternion.AngleAxis(degrees, new(0, 0, 1))), 0f, .001f);
        }
    }

    [Fact]
    public void LargeFiniteAnglesAndReflectionsStayRepresentable()
    {
        Assert.Equal(32f, TransformUtility.DeltaAngleDegrees(0, 1e11f));
        Assert.Equal(-32f, TransformUtility.DeltaAngleDegrees(1e11f, 0));
        Assert.Equal(16f, TransformUtility.LerpAngleDegrees(1e11f, 0, .5f));
        Assert.Equal(1e11f % Mathf.TwoPI, TransformUtility.DeltaAngleRadians(0, 1e11f), 5);
        Assert.InRange(TransformUtility.DeltaAngleRadians(-float.MaxValue, float.MaxValue), -Mathf.PI, Mathf.PI);
        var v = new Vector2(0, 2e38f);
        Assert.Equal(new Vector2(0, -v.Y), Vector2.Reflect(v, Vector2.Up));
        var diagonal = new Vector2(.6f, .8f);
        var reflected = Vector2.Reflect(v, diagonal);
        Assert.InRange(System.MathF.Sqrt(System.MathF.Pow(reflected.X / v.Y, 2) + System.MathF.Pow(reflected.Y / v.Y, 2)), .99999f, 1.00001f);
        var restored = Vector2.Reflect(reflected, diagonal);
        Assert.InRange(restored.X / v.Y, -.00001f, .00001f);
        Assert.InRange(restored.Y / v.Y, .99999f, 1.00001f);
        var w = new Vector3(0, 2e38f, 0);
        Assert.Equal(new Vector3(0, -w.Y, 0), Vector3.Reflect(w, new Vector3(0, 1, 0)));
        var n = new Vector3(1, 1, 0);
        var twice = Vector3.Reflect(Vector3.Reflect(w, n), n);
        Assert.InRange(twice.Y / w.Y, .99999f, 1.00001f);
    }

    [Fact]
    public void AngleAndLengthsRemainStableAcrossScales()
    {
        var axis = new Vector2(1e10f, 0);
        Assert.Equal(0f, Vector2.Angle(axis, axis));
        Assert.Equal(90f, Vector2.Angle(new(1e-4f, 0), new(0, 1e-4f)), 4);
        Assert.Equal(0f, Vector2.Angle(Vector2.Zero, axis));
        var a = new Vector2(1e20f, 0);
        var b = new Vector3(1e20f, 0, 0);
        Assert.Equal(1e20f, a.Length());
        Assert.Equal(1e20f, b.Length());
        Assert.Equal(1e20f, new Vector4(1e20f, 0, 0, 0).Length());
        Assert.Equal(new Vector2(1, 0), a.Normalized());
        Assert.Equal(new Vector3(1, 0, 0), b.Normalized());
        a.Normalize();
        b.Normalize();
        Assert.Equal(new Vector2(1, 0), a);
        Assert.Equal(new Vector3(1, 0, 0), b);
        Assert.Equal(Vector2.Zero, Vector2.Zero.Normalized());
        Assert.Equal(Vector3.Zero, Vector3.Zero.Normalized());
    }

    [Fact]
    public void Constructors_SetComponents()
    {
        var s = new Vector2(2f);
        Assert.Equal(2f, s.X);
        Assert.Equal(2f, s.Y);

        var v = new Vector2(3f, 4f);
        Assert.Equal(3f, v.X);
        Assert.Equal(4f, v.Y);
    }

    [Fact]
    public void Operators_AddSubtractScaleNegateDivide()
    {
        var a = new Vector2(1f, 2f);
        var b = new Vector2(3f, 5f);

        Assert.Equal(new Vector2(4f, 7f), a + b);
        Assert.Equal(new Vector2(-2f, -3f), a - b);
        Assert.Equal(new Vector2(2f, 4f), a * 2f);
        Assert.Equal(new Vector2(2f, 4f), 2f * a);
        Assert.Equal(new Vector2(-1f, -2f), -a);
        Assert.Equal(new Vector2(0.5f, 1f), a / 2f);
    }

    [Fact]
    public void Length_OfThreeFour_IsFive()
    {
        var v = new Vector2(3f, 4f);
        Assert.Equal(25f, v.LengthSquared());
        Assert.Equal(5.0, v.Length(), 4);
    }

    [Fact]
    public void Normalized_HasUnitLength()
    {
        var n = new Vector2(3f, 4f).Normalized();
        Assert.Equal(1.0, n.Length(), 4);
    }

    [Fact]
    public void Normalized_OfZero_ReturnsZero()
    {
        // Below Mathf.Epsilon the method must return Zero, not NaN.
        Assert.Equal(Vector2.Zero, Vector2.Zero.Normalized());
    }

    [Fact]
    public void Dot_And_Distance()
    {
        Assert.Equal(11f, Vector2.Dot(new Vector2(1f, 2f), new Vector2(3f, 4f)));
        Assert.Equal(5.0, Vector2.Distance(Vector2.Zero, new Vector2(3f, 4f)), 4);
    }

    [Fact]
    public void Lerp_ClampsParameter()
    {
        var a = new Vector2(0f, 0f);
        var b = new Vector2(10f, 20f);

        Assert.Equal(new Vector2(5f, 10f), Vector2.Lerp(a, b, 0.5f));
        Assert.Equal(a, Vector2.Lerp(a, b, -1f)); // t clamped to 0
        Assert.Equal(b, Vector2.Lerp(a, b, 2f));  // t clamped to 1
    }

    [Fact]
    public void Perpendicular_And_Reflect()
    {
        Assert.Equal(new Vector2(-2f, 1f), Vector2.Perpendicular(new Vector2(1f, 2f)));

        // A vector travelling down-right, reflected off flat ground (normal Up),
        // should travel up-right.
        Assert.Equal(new Vector2(1f, 1f), Vector2.Reflect(new Vector2(1f, -1f), Vector2.Up));
    }

    [Fact]
    public void Equality_And_HashCode()
    {
        Assert.True(new Vector2(1f, 1f) == Vector2.One);
        Assert.True(new Vector2(1f, 0f) != Vector2.One);
        Assert.Equal(Vector2.One.GetHashCode(), new Vector2(1f, 1f).GetHashCode());
    }
}

public class MathfTests
{
    [Fact]
    public void Clamp_BoundsValue()
    {
        Assert.Equal(5f, Mathf.Clamp(10f, 0f, 5f));
        Assert.Equal(0f, Mathf.Clamp(-3f, 0f, 5f));
        Assert.Equal(3f, Mathf.Clamp(3f, 0f, 5f));
        Assert.Equal(1f, Mathf.Clamp01(2f));
        Assert.Equal(0f, Mathf.Clamp01(-2f));
    }

    [Fact]
    public void Lerp_Clamps_LerpUnclamped_DoesNot()
    {
        Assert.Equal(5f, Mathf.Lerp(0f, 10f, 0.5f));
        Assert.Equal(10f, Mathf.Lerp(0f, 10f, 2f));         // clamped
        Assert.Equal(20f, Mathf.LerpUnclamped(0f, 10f, 2f)); // not clamped
    }

    [Fact]
    public void InverseLerp_IncludingDegenerateRange()
    {
        Assert.Equal(0.25, Mathf.InverseLerp(0f, 8f, 2f), 4);
        Assert.Equal(0f, Mathf.InverseLerp(5f, 5f, 5f)); // a==b guarded to 0
    }

    [Fact]
    public void Sign_ZeroMapsToZero()
    {
        Assert.Equal(-1f, Mathf.Sign(-4f));
        Assert.Equal(1f, Mathf.Sign(4f));
        Assert.Equal(0f, Mathf.Sign(0f));
    }

    [Fact]
    public void Approximately_UsesEpsilon()
    {
        Assert.True(Mathf.Approximately(1f, 1f + Mathf.Epsilon * 0.5f));
        Assert.False(Mathf.Approximately(1f, 1.001f));
    }

    [Fact]
    public void SmoothStep_EndpointsAndMidpoint()
    {
        Assert.Equal(0f, Mathf.SmoothStep(0f, 1f, 0f));
        Assert.Equal(1f, Mathf.SmoothStep(0f, 1f, 1f));
        Assert.Equal(0.5, Mathf.SmoothStep(0f, 1f, 0.5f), 4);
    }

    [Fact]
    public void MinMax_ParamsOverloads()
    {
        Assert.Equal(1, Mathf.Min(5, 3, 1, 9));
        Assert.Equal(9, Mathf.Max(5, 3, 1, 9));
    }
}

public class MathBoundaryTests
{
    [Fact]
    public void IntegerVectorLengthsWidenBeforeArithmetic()
    {
        Assert.Equal(50000f, new Vector2Int(50000, 0).Length());
        Assert.Equal(50000f, new Vector3Int(50000, 0, 0).Length());
        Assert.Equal(50000f, new Vector4Int(50000, 0, 0, 0).Length());
        Assert.Equal(50000f, new Vector4Int(-30000, 0, 40000, 0).Length());
        Assert.Equal(4294967296f, Vector2Int.Distance(new(int.MinValue, 0), new(int.MaxValue, 0)));
        Assert.Equal(4294967296f, Vector3Int.Distance(new(0, int.MaxValue, 0), new(0, int.MinValue, 0)));
        Assert.Equal(1f, Vector2Int.Distance(new(int.MaxValue, 0), new(int.MaxValue - 1, 0)));
    }

    [Fact]
    public void InterpolationPreservesEndpointsAndFiniteMidpoints()
    {
        const float lo = float.MinValue, hi = float.MaxValue;
        Assert.Equal(lo, Mathf.Lerp(lo, hi, -1));
        Assert.Equal(1f, Mathf.Lerp(1e8f, 1, 1));
        Assert.Equal(1f, Mathf.SmoothStep(1e8f, 1, 1));
        Assert.Equal(0f, Mathf.SmoothStep(lo, hi, 0.5f));
        Assert.Equal(0.5f, Mathf.InverseLerp(lo, hi, 0));
        Assert.Equal(0.5f, Mathf.InverseLerp(hi, lo, 0));
        Assert.Equal(1f, Mathf.InverseLerp(0, float.Epsilon, float.Epsilon));
        Assert.Equal(6f, Mathf.LerpUnclamped(2, 4, 2));
        Assert.Equal(new Vector2(1f), Vector2.Lerp(new(1e8f), new(1f), 1));
        Assert.Equal(new Vector3(1f), Vector3.Lerp(new(hi), new(1f), 2));
        Assert.Equal(new Vector4(1f), Vector4.Lerp(new(hi), new(1f), 1));
        Assert.Equal(new Vector3(-2f), Vector3.LerpUnclamped(new(0f), new(2f), -1));
        Assert.Equal(Vector2.Zero, Vector2.Lerp(new(lo), new(hi), 0.5f));
        Assert.Equal(Vector3.Zero, Vector3.Lerp(new(lo), new(hi), 0.5f));
        Assert.Equal(Vector4.Zero, Vector4.Lerp(new(lo), new(hi), 0.5f));
        var a = new Color(lo, hi, lo, hi);
        var b = new Color(hi, lo, hi, lo);
        Assert.Equal(a, Color.Lerp(a, b, 0));
        Assert.Equal(b, Color.Lerp(a, b, 1));
        Assert.Equal(Color.Clear, Color.Lerp(a, b, 0.5f));
    }

    [Fact]
    public void JobSeedsVaryByFrameAndReplayOnTheSameWorker()
    {
        var draws = new System.Collections.Generic.HashSet<uint>();
        foreach (int frame in new[] { 0, 1, 2, 3, 100, int.MaxValue })
        {
            var automatic = new Funke.Jobs.JobContext(default, 0, frame, 0);
            if (frame == 2) Assert.Equal(2027808453u, automatic.BaseSeed);
            var rng = automatic.GetRng();
            uint first = rng.NextUInt();
            Assert.True(draws.Add(first));
            Assert.Equal(first, automatic.GetRng().NextUInt());

            var manual = new Funke.Jobs.JobContext(default, 0, frame, 11);
            Assert.Equal(11u, manual.BaseSeed);
            uint state = 11u ^ (uint)System.Environment.CurrentManagedThreadId ^ unchecked((uint)frame * 2654435761u);
            if (state == 0) state = 1;
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            Assert.Equal(state, manual.GetRng().NextUInt());
        }
    }

    [Fact]
    public void RandomKeepsItsSeedWhileDrawing()
    {
        var random = new Funke.Random(42);
        int first = random.NextInt(1000000);
        Assert.Equal(42ul, random.GetSeed());

        random.RemoveSeed();
        first = random.NextInt(1000000);
        random.SetSeed(random.GetSeed());
        Assert.Equal(first, random.NextInt(1000000));
    }

    [Fact]
    public void RandomRealRangesStayFiniteAndExcludeUpperBound()
    {
        var random = new Funke.Random(1);
        var job = Funke.Jobs.JobRandom.ForCurrentWorker(1, 0);
        for (int i = 0; i < 128; i++)
        {
            Assert.InRange(random.NextFloat(float.MinValue, float.MaxValue), float.MinValue, float.BitDecrement(float.MaxValue));
            Assert.InRange(random.NextDouble(double.MinValue, double.MaxValue), double.MinValue, double.BitDecrement(double.MaxValue));
            Assert.True(float.IsFinite(job.NextFloat(float.MinValue, float.MaxValue)));
            Assert.Equal(1f, random.Next(1f, float.BitIncrement(1f)));
            Assert.Equal(-1d, random.Next(-1d, double.BitIncrement(-1d)));
            Assert.Equal(0f, random.NextFloat(float.Epsilon));
            Assert.Equal(0d, random.NextDouble(double.Epsilon));
        }
        Assert.True(float.IsFinite(RandomHandler.Next(float.MinValue, float.MaxValue)));
        Assert.True(double.IsFinite(ParallelRandom.NextDouble(double.MinValue, double.MaxValue)));
        Assert.Throws<System.ArgumentOutOfRangeException>(() => random.NextFloat(float.NaN));
        Assert.Throws<System.ArgumentOutOfRangeException>(() => random.NextDouble(double.PositiveInfinity));
        Assert.Throws<System.ArgumentOutOfRangeException>(() => random.NextFloat(2, 2));
        Assert.Throws<System.ArgumentOutOfRangeException>(() => RandomHandler.NextDouble(1, 0));
        Assert.Throws<System.ArgumentOutOfRangeException>(() => ParallelRandom.Next(float.NegativeInfinity, 1f));
    }

    [Fact]
    public void SeededBoundedDrawsHaveEvenThirds()
    {
        var random = new Funke.Random(1);
        var job = Funke.Jobs.JobRandom.ForCurrentWorker((uint)System.Environment.CurrentManagedThreadId ^ 1u, 0);
        const int third = 1 << 29;
        var counts = new int[5];
        for (int i = 0; i < 100000; ++i)
        {
            if (random.NextByte(192) < 64) counts[0]++;
            if (random.NextByte(10, 202) < 74) counts[1]++;
            if (random.NextInt(3 * third) < third) counts[2]++;
            if (random.NextInt(-third, 2 * third) < 0) counts[3]++;
            if (job.NextInt(-third, 2 * third) < 0) counts[4]++;
        }
        foreach (int count in counts) Assert.InRange(count, 32500, 34200);
        Assert.InRange(random.NextInt(int.MinValue, int.MaxValue), int.MinValue, int.MaxValue - 1);
    }
}
