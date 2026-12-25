using System;
using Funke;

/// <summary>What a car throws up: smoke from sliding tyres, dust and grass off the road, sparks along a wall, a little exhaust. Only seen, never felt.</summary>
public class CarTrail : EntityScript
{
    public CarBody? Car;
    [Header("What flies")]
    public EffectData? Smoke, Grass, Sand, Exhaust;
    [Header("Amounts, particles a second")]
    public float SmokePerWheel = 30f, DustPerWheel = 24f, ExhaustIdle = 3f;
    /// <summary>What is under the car.</summary>
    public Soil On { get; private set; }
    public bool Loose => On is Soil.Grass or Soil.Sand or Soil.Dirt;
    /// <summary>It scrapes along something hard. The sound listens to this.</summary>
    public float Scrapes { get; private set; }
    /// <summary>0 to 1: how much the tyres slide or spin.</summary>
    public float Slide { get; private set; }
    private float m_Look, m_Spin, m_Rest, m_Air, m_Throttle;
    private float m_OwedLeft, m_OwedRight, m_OwedPipe;

    public override void OnUpdate()
    {
        if (Car?.Data is not { } d || CameraFollow.Current is not { } view) return;
        float dt = Time.DeltaTime, v = MathF.Abs(Car.ForwardSpeed); Scrapes = MathF.Max(0f, Scrapes - dt * 5f); m_Rest -= dt;
        // Far away nothing of it can be seen.
        if (CarEyes.Flat(Car.Position, view.At) > 55f) { Slide = 0f; return; }
        if ((m_Look -= dt) <= 0f) { m_Look = 0.12f; On = TownLoader.Current?.Town?.SoilAt(Car.Position) ?? Soil.Road; }
        bool down = Car.Grounded > 1; float land = 0f; if (Car.Grounded == 0) m_Air += dt; else { land = m_Air; m_Air = 0f; }
        // Full throttle from standing still: the tyres spin for a moment.
        if (Car.Driven && Car.Throttle > 0.9f && m_Throttle < 0.5f && v < 3f) m_Spin = 0.55f; m_Throttle = Car.Driven ? Car.Throttle : 0f; m_Spin -= dt;
        float slide = !down ? 0f : Car.Slides ? 0.45f + 0.55f * Mathf.Clamp01(Car.Slip / 9f) : m_Spin > 0f && Car.Throttle > 0.9f ? 0.55f : 0f;
        Slide = slide; EffectData? kind = On is Soil.Sand or Soil.Dirt ? Sand : On == Soil.Grass ? Grass : Smoke; float rate = !Loose ? slide * SmokePerWheel : down && v > 3f ? MathF.Min(1f, v / 20f) * DustPerWheel * (0.55f + slide) : 0f;
        Vector3 f = Car.Forward, side = TownCar.Right(f) * d.Track, rear = Car.Position - f * MathF.Abs(d.RearAxle) + new Vector3(0f, 0.12f, 0f), back = f * (Car.ForwardSpeed < -1f ? 0.7f : -0.7f) + Vector3.Up, drift = Car.Velocity * (Loose ? 0.3f : 0.16f);
        Puffs.Flow(kind, ref m_OwedLeft, rate, rear - side, back, drift); Puffs.Flow(kind, ref m_OwedRight, rate, rear + side, back, drift);
        if (land > 0.3f) for (int i = 0; i < 4; i++) Puffs.Throw(kind, Car.Position + f * (i < 2 ? d.FrontAxle : -MathF.Abs(d.RearAxle)) + side * (i % 2 * 2 - 1), Vector3.Up, 3, Car.Velocity * 0.3f);
        Puffs.Flow(Exhaust, ref m_OwedPipe, Car.Driven && v < 14f ? ExhaustIdle * (Car.Throttle > 0.3f ? 3f : 1f) : 0f, rear - f * 0.95f - side * 0.55f + new Vector3(0f, 0.2f, 0f), f * -1f + new Vector3(0f, 0.25f, 0f), Car.Velocity * 0.5f);
    }

    public override void OnCollisionStay3D(Collision3D hit)
    {
        if (Car == null || MathF.Abs(hit.Normal.Y) > 0.7f || hit.Other.GetComponent<Walker>() != null || hit.Other.GetComponent<Rigidbody3D>() is { BodyType: BodyType.Dynamic, Mass: < 100f }) return;
        Vector3 v = Car.Velocity, along = v - hit.Normal * Vector3.Dot(v, hit.Normal); along.Y = 0f; float speed = along.Length(); if (speed < 5f) return;
        Scrapes = Mathf.Clamp01(speed / 16f); if (m_Rest > 0f) return;
        m_Rest = 0.05f; Effects.Play("Spark", hit.ContactPoint + new Vector3(0f, 0.25f, 0f), along * -0.6f + hit.Normal * MathF.Sign(Vector3.Dot(hit.Normal, Car.Position - hit.ContactPoint)) * speed * 0.3f + new Vector3(0f, speed * 0.35f, 0f), 2);
    }
}
