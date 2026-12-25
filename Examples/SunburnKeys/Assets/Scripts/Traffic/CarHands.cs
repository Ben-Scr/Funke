using System;
using Funke;

/// <summary>Wheel and pedals of a town driver: follows the way and the speed that CarRules asks for.</summary>
public static class CarHands
{
    public static void Drive(TownCar c, float dt)
    {
        CarBody car = c.Body; if (car.Data is not { } data) return;
        bool back = c.Lane.Row.Reverse; float v = c.Speed, look = c.Lane.Kind == LaneKind.Park ? 2.8f : Mathf.Clamp(2.6f + v * 0.42f, 3.4f, 10f);
        Vector3 to = c.Ahead(look) - car.Position, way = car.Forward * (back ? -1f : 1f); float right = Vector3.Dot(to, TownCar.Right(way)), front = Vector3.Dot(to, way), far = MathF.Max(MathF.Sqrt(right * right + front * front), 0.5f);
        // A circle through the car and the point ahead; the wheel is that curve as a share of the tightest one.
        float bend = 2f * right / (far * far), most = MathF.Min(data.TurnRate * Mathf.Deg2Rad / MathF.Max(v, 6f), data.Grip * 1.12f / MathF.Max(v * v, 1f));
        car.Steering = Mathf.Clamp(bend / most, -1f, 1f) * (back ? -1f : 1f); car.Blink = c.Blink;
        if (c.Backing > 0f) { car.Handbrake = false; car.SpeedLimit = 2.2f; car.Throttle = -1f; car.Steering = 0f; return; }
        float want = MathF.Max(0f, v + c.Accel * 0.22f);
        if (want < 0.2f && c.Accel <= 0.05f) { car.Throttle = 0f; car.Handbrake = true; car.SpeedLimit = 0f; return; }
        car.Handbrake = false; car.SpeedLimit = MathF.Max(want, 0.3f);
        car.Throttle = back ? -1f : c.Accel < -1.3f && v > 0.6f ? c.Accel / data.Braking : 1f;
    }
    /// <summary>Feet off, brake on.</summary>
    public static void Hold(CarBody car) { car.Throttle = car.Steering = 0f; car.Handbrake = true; }
}
