using System;
using System.Runtime.InteropServices;

namespace Funke;
[StructLayout(LayoutKind.Explicit, Size = 8)]
public struct Vector2 : IEquatable<Vector2>, ISpanFormattable
{
    [FieldOffset(0)] public float X;
    [FieldOffset(4)] public float Y;

    public static readonly Vector2 Zero = new(0.0f, 0.0f);
    public static readonly Vector2 One = new(1.0f, 1.0f);
    public static readonly Vector2 Right = new(1.0f, 0.0f);
    public static readonly Vector2 Left = new(-1.0f, 0.0f);
    public static readonly Vector2 Up = new(0.0f, 1.0f);
    public static readonly Vector2 Down = new(0.0f, -1.0f);

    public Vector2(float scalar) { X = scalar; Y = scalar; }
    public Vector2(float x, float y) { X = x; Y = y; }
    public Vector2(Vector3 v) { X = v.X; Y = v.Y; }

    private double LengthDouble() => Math.Sqrt((double)X * X + (double)Y * Y);
    public float Length() => (float)LengthDouble();
    public float LengthSquared() => X * X + Y * Y;

    public Vector2 Normalized()
    {
        double length = LengthDouble();
        return length > Mathf.Epsilon ? new Vector2((float)(X / length), (float)(Y / length)) : Zero;
    }

    public void Normalize()
    {
        double length = LengthDouble();
        if (length > Mathf.Epsilon) this = new Vector2((float)(X / length), (float)(Y / length));
    }

    public static float Dot(Vector2 a, Vector2 b) => a.X * b.X + a.Y * b.Y;

    public static float Distance(Vector2 a, Vector2 b) => (a - b).Length();

    public static Vector2 SmoothDamp(Vector2 current, Vector2 target, ref Vector2 velocity, float smoothTime,
        float deltaTime, float maxSpeed = float.PositiveInfinity)
    {
        Vector3 v = new(velocity);
        Vector2 result = Vector3.SmoothDamp(new(current), new(target), ref v, smoothTime, deltaTime, maxSpeed).XY;
        velocity = v.XY;
        return result;
    }

    public static Vector2 Lerp(Vector2 a, Vector2 b, float t)
    {
        t = Mathf.Clamp01(t);
        return new Vector2(Mathf.LerpUnclamped(a.X, b.X, t), Mathf.LerpUnclamped(a.Y, b.Y, t));
    }

    /// <summary>Moves a point toward the target by at most maxDelta. A negative maxDelta moves away from it; Vector3.MoveTowards throws instead.</summary>
    public static Vector2 MoveTowards(Vector2 current, Vector2 target, float maxDelta)
    {
        double x = (double)target.X - current.X, y = (double)target.Y - current.Y;
        double distance = Math.Sqrt(x * x + y * y);
        if (distance == 0 || distance <= maxDelta) return target;
        double scale = maxDelta / distance;
        return new Vector2((float)(current.X + x * scale), (float)(current.Y + y * scale));
    }

    public static Vector2 Reflect(Vector2 direction, Vector2 normal)
    {
        double twice = 2.0 * ((double)direction.X * normal.X + (double)direction.Y * normal.Y);
        return new Vector2((float)(direction.X - twice * normal.X), (float)(direction.Y - twice * normal.Y));
    }

    public static Vector2 Perpendicular(Vector2 v) => new(-v.Y, v.X);

    public static float Angle(Vector2 from, Vector2 to)
    {
        double cross = (double)from.X * to.Y - (double)from.Y * to.X;
        double dot = (double)from.X * to.X + (double)from.Y * to.Y;
        if (cross == 0 && dot == 0) return 0;
        return (float)(Math.Atan2(Math.Abs(cross), dot) * Mathf.Rad2Deg);
    }

    public void Clamp(Vector2 min, Vector2 max)
    {
        X = Mathf.Clamp(X, min.X, max.X);
        Y = Mathf.Clamp(Y, min.Y, max.Y);
    }

    // Operators
    public static Vector2 operator +(Vector2 a, Vector2 b) => new(a.X + b.X, a.Y + b.Y);
    public static Vector2 operator -(Vector2 a, Vector2 b) => new(a.X - b.X, a.Y - b.Y);
    public static Vector2 operator *(Vector2 a, Vector2 b) => new(a.X * b.X, a.Y * b.Y);
    public static Vector2 operator /(Vector2 a, Vector2 b) => new(a.X / b.X, a.Y / b.Y);
    public static Vector2 operator *(Vector2 v, float s) => new(v.X * s, v.Y * s);
    public static Vector2 operator *(float s, Vector2 v) => new(s * v.X, s * v.Y);
    public static Vector2 operator /(Vector2 v, float s) => new(v.X / s, v.Y / s);
    public static Vector2 operator -(Vector2 v) => new(-v.X, -v.Y);

    public static bool operator ==(Vector2 a, Vector2 b) => a.Equals(b);
    public static bool operator !=(Vector2 a, Vector2 b) => !a.Equals(b);

    public bool Equals(Vector2 other) => X == other.X && Y == other.Y;
    public override bool Equals(object? obj) => obj is Vector2 other && Equals(other);
    public override int GetHashCode() => HashCode.Combine(X, Y);
    public override string ToString() => ToString(null, null);

    public string ToString(string? format, IFormatProvider? formatProvider = null) =>
        $"Vector2({X.ToString(format, formatProvider)}, {Y.ToString(format, formatProvider)})";

    public bool TryFormat(Span<char> destination, out int charsWritten, ReadOnlySpan<char> format, IFormatProvider? provider)
    {
        charsWritten = 0;
        int pos = 0;
        if (!TryAppend(destination, ref pos, "Vector2(")) return false;
        if (!X.TryFormat(destination[pos..], out int w, format, provider)) return false;
        pos += w;
        if (!TryAppend(destination, ref pos, ", ")) return false;
        if (!Y.TryFormat(destination[pos..], out w, format, provider)) return false;
        pos += w;
        if (!TryAppend(destination, ref pos, ")")) return false;
        charsWritten = pos;
        return true;

        static bool TryAppend(Span<char> dest, ref int pos, ReadOnlySpan<char> text)
        {
            if (!text.TryCopyTo(dest[pos..])) return false;
            pos += text.Length;
            return true;
        }
    }

    // ── Conversions ─────────────────────────────────────────────
    public static implicit operator Vector3(Vector2 v) => new(v.X, v.Y, 0f);
    public static implicit operator Vector4(Vector2 v) => new(v.X, v.Y, 0f, 0f);
    public static explicit operator Vector2(Vector3 v) => new(v.X, v.Y);
    public static explicit operator Vector2(Vector4 v) => new(v.X, v.Y);
}
