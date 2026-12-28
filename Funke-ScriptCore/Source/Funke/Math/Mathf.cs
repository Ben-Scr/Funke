using System;

namespace Funke;
/// <summary>
/// Static math utility functions and constants.
/// Uses System.MathF for native float-precision math on CoreCLR.
/// </summary>
public static class Mathf
{
    public const float PI = MathF.PI;
    public const float TwoPI = PI * 2.0f;
    public const float HalfPI = PI * 0.5f;
    public const float Deg2Rad = PI / 180.0f;
    public const float Rad2Deg = 180.0f / PI;
    public const float Epsilon = 1e-6f;
    public const float Infinity = float.PositiveInfinity;

    /// <summary>Degrees to radians, for <see cref="Sin"/>, <see cref="Cos"/> and physics angles.</summary>
    public static float ToRadians(float degrees) => degrees * Deg2Rad;
    /// <summary>Radians to degrees, for <c>Transform2D.Rotation</c> and other degree-based APIs.</summary>
    public static float ToDegrees(float radians) => radians * Rad2Deg;

    public static float Sin(float x) => MathF.Sin(x);
    public static float Cos(float x) => MathF.Cos(x);
    public static float Tan(float x) => MathF.Tan(x);
    public static float Asin(float x) => MathF.Asin(x);
    public static float Acos(float x) => MathF.Acos(x);
    public static float Atan(float x) => MathF.Atan(x);
    public static float Atan2(float y, float x) => MathF.Atan2(y, x);

    public static float Sqrt(float x) => MathF.Sqrt(x);
    public static float Abs(float x) => MathF.Abs(x);
    public static float Pow(float x, float y) => MathF.Pow(x, y);
    public static float Log(float x) => MathF.Log(x);
    public static float Log10(float x) => MathF.Log10(x);
    public static float Exp(float x) => MathF.Exp(x);

    public static float Floor(float x) => MathF.Floor(x);
    public static float Ceil(float x) => MathF.Ceiling(x);
    public static float Round(float x) => MathF.Round(x);

    public static float Sign(float x) => x < 0.0f ? -1.0f : (x > 0.0f ? 1.0f : 0.0f);

    public static float Min(float a, float b) => a < b ? a : b;
    public static float Max(float a, float b) => a > b ? a : b;
    public static int Min(int a, int b) => a < b ? a : b;
    public static int Max(int a, int b) => a > b ? a : b;
    public static int Min(int a, params int[] b)
    {
        int min = a;

        foreach (int value in b)
        {
            if (value < min)
                min = value;
        }

        return min;
    }
    public static int Max(int a, params int[] b)
    {
        int max = a;

        foreach (int value in b)
        {
            if (value > max)
                max = value;
        }

        return max;
    }

    public static float Clamp(float value, float min, float max)
    {
        if (value < min) return min;
        if (value > max) return max;
        return value;
    }

    public static int Clamp(int value, int min, int max)
    {
        if (value < min) return min;
        if (value > max) return max;
        return value;
    }

    public static float Clamp01(float value) => Clamp(value, 0.0f, 1.0f);

    public static float Lerp(float a, float b, float t) => LerpUnclamped(a, b, Clamp01(t));

    public static float LerpUnclamped(float a, float b, float t)
    {
        if (t == 0) return a;
        if (t == 1) return b;
        // Widen before subtracting opposite extremes. Preserve extrapolation outside [0, 1].
        return (float)(a + ((double)b - a) * t);
    }

    public static float InverseLerp(float a, float b, float value)
    {
        if (a == b) return 0.0f;
        return Clamp01((float)(((double)value - a) / ((double)b - a)));
    }

    /// <summary>Moves a value toward the target by at most maxDelta. A negative maxDelta moves away from it.</summary>
    public static float MoveTowards(float current, float target, float maxDelta)
    {
        if (Abs(target - current) <= maxDelta) return target;
        return current + Sign(target - current) * maxDelta;
    }

    public static float SmoothStep(float a, float b, float t)
    {
        t = Clamp01(t);
        t = t * t * (3.0f - 2.0f * t);
        return LerpUnclamped(a, b, t);
    }

    public static bool Approximately(float a, float b) => Abs(a - b) < Epsilon;

    public static float Repeat(float value, float length)
    {
        if (!float.IsFinite(value)) throw new ArgumentOutOfRangeException(nameof(value));
        if (!float.IsFinite(length) || length <= 0) throw new ArgumentOutOfRangeException(nameof(length));
        float remainder = value % length;
        if (remainder < 0) remainder += length;
        return remainder == length ? 0 : remainder;
    }

    public static float PingPong(float value, float length)
    {
        if (!float.IsFinite(length) || length <= 0) throw new ArgumentOutOfRangeException(nameof(length));
        if (!float.IsFinite(value)) throw new ArgumentOutOfRangeException(nameof(value));
        double phase = Math.Abs((double)value) % (2d * length);
        return (float)(phase <= length ? phase : 2d * length - phase);
    }

    public static float MoveTowardsAngle(float current, float target, float maxDegreesDelta)
    {
        if (!float.IsFinite(maxDegreesDelta) || maxDegreesDelta < 0) throw new ArgumentOutOfRangeException(nameof(maxDegreesDelta));
        float start = Repeat(current, 360);
        float delta = TransformUtility.DeltaAngleDegrees(start, Repeat(target, 360));
        return Repeat(start + Math.Clamp(delta, -maxDegreesDelta, maxDegreesDelta), 360);
    }

    public static float SmoothDamp(float current, float target, ref float velocity, float smoothTime, float deltaTime,
        float maxSpeed = float.PositiveInfinity)
    {
        Vector3 v = new(velocity, 0, 0);
        float result = Vector3.SmoothDamp(new(current, 0, 0), new(target, 0, 0), ref v, smoothTime, deltaTime, maxSpeed).X;
        velocity = v.X;
        return result;
    }

    public static float SmoothDampAngle(float current, float target, ref float velocity, float smoothTime, float deltaTime,
        float maxSpeed = float.PositiveInfinity)
    {
        float start = Repeat(current, 360);
        float delta = TransformUtility.DeltaAngleDegrees(start, Repeat(target, 360));
        return Repeat(SmoothDamp(start, start + delta, ref velocity, smoothTime, deltaTime, maxSpeed), 360);
    }

    internal static float DampingFactor(float rate, float deltaTime)
    {
        if (!float.IsFinite(rate) || rate < 0) throw new ArgumentOutOfRangeException(nameof(rate));
        if (!float.IsFinite(deltaTime) || deltaTime < 0) throw new ArgumentOutOfRangeException(nameof(deltaTime));
        return (float)(1 - Math.Exp(-(double)rate * deltaTime));
    }

    public static float Damp(float current, float target, float rate, float deltaTime) =>
        float.Lerp(current, target, DampingFactor(rate, deltaTime));
}
