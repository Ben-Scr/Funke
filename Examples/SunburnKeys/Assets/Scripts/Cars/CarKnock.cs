using System;
using Funke;

/// <summary>What the car hits and can move is thrown aside and falls over, instead of sliding along on the bumper.</summary>
public class CarKnock : EntityScript
{
    public CarBody? Car;
    [ToolTip("Kilograms. Heavier things are only pushed.")] public float UpTo = 150f;
    [ToolTip("Metres per second at which something falls over.")] public float From = 5f;
    [ToolTip("Speed it leaves with, as a share of the car's. Below 1 the bumper catches it again and holds it upright.")] public float Ahead = 1.12f;
    [ToolTip("How fast things fly aside and up, in m/s.")] public float Aside = 5f, Up = 3f;
    [ToolTip("How fast they fall over, in radians per second.")] public float Spin = 5.5f;

    public override void OnStart() { if (Car != null) Car.Hit += Knock; }
    public override void OnDestroy() { if (Car != null) Car.Hit -= Knock; }

    private void Knock(CarBody car, Collision3D hit, float power)
    {
        Vector3 v = car.Velocity; v.Y = 0f; float speed = v.Length();
        if (speed < From || hit.Other.GetComponent<Rigidbody3D>() is not { BodyType: BodyType.Dynamic } body || body.Mass > UpTo || body.Entity.Transform3D is not { } at) return;
        Vector3 way = v / speed, side = new(-way.Z, 0f, way.X), to = at.Position - car.Position; float hand = Vector3.Dot(to, side) >= 0f ? 1f : -1f; Vector3 fall = (way + side * (hand * 0.5f)).Normalized();
        body.LinearVelocity = way * (speed * Ahead) + side * (hand * Aside) + new Vector3(0f, Up * MathF.Min(1f, speed / 15f), 0f);
        body.AngularVelocity = Vector3.Cross(Vector3.Up, fall) * Spin;
    }
}
