using System;
using Funke;
using Funke.Physics;

/// <summary>Finds the place where somebody can step out: beside the doors of a car, on the jetty or the beach next to a boat, or into the water.</summary>
public static class StepOut
{
    private static bool Free(Vector3 at) => !Physics3D.CheckCapsule(at + new Vector3(0f, 0.65f, 0f), at + new Vector3(0f, 1.5f, 0f), 0.36f);
    /// <summary>now: somewhere, even where there is little room.</summary>
    public static bool Find(CarBody car, bool now, out Vector3 at)
    {
        if (Sea.At(car.Position) && car.Position.Y < 0.6f && Shore(car, out at)) return true;
        foreach (Vector3 spot in new[] { car.Door(-1), car.Door(1), car.Position - car.Forward * 3.4f, car.Position + car.Forward * 3.4f }) { at = new Vector3(spot.X, car.Position.Y + 0.05f, spot.Z); if (Free(at)) return true; }
        at = car.Door(-1); at.Y = car.Position.Y + 0.05f; return now;
    }
    /// <summary>The nearest dry place around something that floats.</summary>
    private static bool Shore(CarBody car, out Vector3 at)
    {
        at = default; float best = 3.4f; Vector3 me = car.Position;
        for (int i = 0; i < 24; i++) for (float r = 1.6f; r < 7.5f; r += 0.7f)
        {
            float a = i * MathF.Tau / 24f; Vector3 p = me + new Vector3(MathF.Cos(a) * r, 0f, MathF.Sin(a) * r); float far = car.Distance(p); if (far < 0.45f || far >= best) continue;
            float y = Sea.Floor(new Vector3(p.X, me.Y + 2.4f, p.Z), 3.2f); if (y < Sea.Level - 0.25f || !Free(p = new Vector3(p.X, y + 0.05f, p.Z))) continue;
            best = far; at = p;
        }
        return best < 3.4f;
    }
}
