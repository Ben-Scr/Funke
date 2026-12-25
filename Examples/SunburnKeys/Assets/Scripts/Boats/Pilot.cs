using System;
using Funke;

/// <summary>Steers a boat to a point and around the land in between.</summary>
public sealed class Pilot
{
    private float m_Think = Dice.Roll() * 0.2f, m_Stuck, m_Back;
    private Vector3 m_Way;
    /// <summary>Metres of open water in a direction, up to far.</summary>
    public static float Open(Vector3 from, Vector3 way, float far) { for (float d = 3f; d < far; d += 3f) if (!Sea.At(from + way * d)) return d; return far; }

    public void Drive(CarBody boat, Vector3 to, float speed, float dt)
    {
        Vector3 me = boat.Position, d = to - me; d.Y = 0f; float far = d.Length(); if (far > 0.1f) d /= far; if (m_Back > 0f) { m_Back -= dt; boat.Throttle = -1f; boat.Steering = 0.6f; return; }
        if ((m_Think -= dt) <= 0f)
        {
            m_Think = 0.18f; float best = float.MinValue, look = MathF.Min(far, 34f);
            for (int i = 0; i < 17; i++) { float a = (i + 1) / 2 * (i % 2 == 0 ? 1f : -1f) * 0.2f, c = MathF.Cos(a), s = MathF.Sin(a); Vector3 w = new(d.X * c - d.Z * s, 0f, d.X * s + d.Z * c); float free = Open(me, w, look), good = free / look * 2f - MathF.Abs(a) * 0.8f + Vector3.Dot(w, boat.Forward) * 0.15f; if (good > best) { best = good; m_Way = w; } }
        }
        m_Stuck = speed > 2f && MathF.Abs(boat.ForwardSpeed) < 0.8f ? m_Stuck + dt : 0f; if (m_Stuck > 1.6f) { m_Stuck = 0f; m_Back = 1.4f; }
        boat.Steering = boat.SteerTo(me + m_Way * 10f, 1.5f); boat.SpeedLimit = MathF.Max(speed, 0.5f); boat.Throttle = speed < 0.5f ? 0f : boat.ForwardSpeed > speed + 2f ? -0.6f : MathF.Abs(boat.Steering) > 0.9f ? 0.6f : 1f;
    }
}
