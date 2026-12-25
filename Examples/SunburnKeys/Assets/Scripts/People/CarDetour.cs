using System;
using Funke;

/// <summary>The short way on foot around a car that is in between, past its corners.</summary>
public static class CarDetour
{
    private const float k_Room = 0.62f;

    /// <summary>The direction to walk in. False when the car is not in the way.</summary>
    public static bool Way(CarBody car, Vector3 at, Vector3 goal, out Vector3 way)
    {
        way = Vector3.Zero; if (car.Data is not { } d) return false;
        Vector2 half = new(d.Track + 0.1f, (d.FrontAxle - d.RearAxle) * 0.5f + 0.8f), a = Local(car, d, at), b = Local(car, d, goal);
        if (!Crosses(a, b, half)) return false;
        float best = float.MaxValue; Vector2 next = b;
        for (int i = 0; i < 4; i++)
        {
            Vector2 c = Corner(i, half); float to = (c - a).Length(); if (to < 0.3f || Crosses(a, c, half)) continue;
            float rest = float.MaxValue;
            if (!Crosses(c, b, half)) rest = (b - c).Length();
            else for (int k = 1; k < 4; k += 2) { Vector2 e = Corner((i + k) % 4, half); if (!Crosses(e, b, half)) rest = MathF.Min(rest, (e - c).Length() + (b - e).Length()); }
            if (to + rest < best) { best = to + rest; next = c; }
        }
        if (best == float.MaxValue) return false;
        Vector2 go = next - a; Vector3 f = car.Forward, r = new(-f.Z, 0f, f.X); way = r * go.X + f * go.Y; way.Y = 0f; way = way.Normalized(); return true;
    }
    // Clockwise from the front right: x to the right of the car, y to its front.
    private static Vector2 Corner(int i, Vector2 half) => new((i < 2 ? 1f : -1f) * (half.X + k_Room), (i is 0 or 3 ? 1f : -1f) * (half.Y + k_Room));
    private static Vector2 Local(CarBody car, CarData d, Vector3 p) { Vector3 v = p - car.Position, f = car.Forward; return new(v.X * -f.Z + v.Z * f.X, v.X * f.X + v.Z * f.Z - (d.FrontAxle + d.RearAxle) * 0.5f); }
    /// <summary>Does the line from a to b go through the box?</summary>
    private static bool Crosses(Vector2 a, Vector2 b, Vector2 half)
    {
        half = new(half.X + 0.2f, half.Y + 0.2f); Vector2 d = b - a; float from = 0f, to = 1f;
        return Cut(a.X, d.X, half.X, ref from, ref to) && Cut(a.Y, d.Y, half.Y, ref from, ref to) && to > from;
    }
    private static bool Cut(float p, float d, float half, ref float from, ref float to)
    {
        if (MathF.Abs(d) < 0.001f) return MathF.Abs(p) < half;
        float a = (-half - p) / d, b = (half - p) / d; if (a > b) (a, b) = (b, a); from = MathF.Max(from, a); to = MathF.Min(to, b); return true;
    }
}
