using System;
using Funke;

/// <summary>A hard crash throws the rider off. The bike lies on its side until somebody picks it up.</summary>
public class BikeFall : EntityScript
{
    public CarBody? Car;
    public CarLook? Look;
    [ToolTip("The change of speed that throws them off, in m/s, and the health that every m/s above it costs.")] public float From = 6f, Harm = 1.7f;
    [ToolTip("Share of the speed that they fly on with, and the most of it in m/s.")] public float Keeps = 0.75f, Most = 13f;

    public override void OnStart() { if (Car != null) Car.Hit += Crash; }
    public override void OnDestroy() { if (Car != null) Car.Hit -= Crash; }
    public override void OnEnable() { if (Look != null) Look.Lies = false; }
    public override void OnUpdate() { if (Look is { Lies: true } && Car is { Driven: true }) Look.Lies = false; }

    private void Crash(CarBody car, Collision3D hit, float power)
    {
        if (!car.Driven || power < From || hit.Other.GetComponent<Rigidbody3D>() is { BodyType: BodyType.Dynamic, Mass: < 100f }) return;
        Vector3 v = car.Before; v.Y = 0f; if (v.Length() < 2f) v = hit.Normal * 4f; Vector3 way = v.Normalized(); v = way * MathF.Min(v.Length() * Keeps, Most); float seconds = 1.5f + power * 0.07f;
        if (Player.Current is { } p && p.Car == car) { if (Mods.Safe) return; p.Leave(true); p.Fall?.Push(v, seconds); p.Health?.Take(new Hurt(6f + (power - From) * Harm, Blow.Car, p.Position + Vector3.Up, way)); }
        else if (Traffic.Current?.Of(car) is { } town) Drivers.Throw(town, v, seconds, 10f + (power - From) * Harm);
        car.Driven = false; CarHands.Hold(car); if (Look != null) Look.Lies = true; Sfx.Play("Ouch", 0.7f, car.Position);
    }
}
