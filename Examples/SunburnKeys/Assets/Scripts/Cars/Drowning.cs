using System;
using Funke;

/// <summary>Something heavy in deep water: it floats for a moment, then goes down with its nose first. Whoever sits in it gets out in time.</summary>
public sealed class Drowning
{
    /// <summary>Seconds that it floats, metres a second on the way down, and how far that is.</summary>
    public float Floats = 2.6f, Pace = 0.85f, Down = 4f;
    public bool On => Seconds >= 0f;
    public float Seconds { get; private set; } = -1f;
    public float Pitch { get; private set; }
    public float Roll { get; private set; }
    public float Rise { get; private set; }
    private float m_Bob;

    public void Reset() { Seconds = -1f; Pitch = Roll = Rise = 0f; }
    public void Begin(CarBody car)
    {
        if (On) return; Seconds = 0f; Vector3 top = new(car.Position.X, Sea.Level, car.Position.Z); Effects.Play("Splash", top, Vector3.Up, 26); Sfx.Play("Splash", 0.8f, top);
        if (Player.Current?.Car == car) return; if (Dispatch.Current?.Of(car) is { } unit) unit.Bail(); else if (Traffic.Current?.Of(car) is { } town) Drivers.Bail(town);
    }
    /// <summary>deep: metres that it lies in the water while it floats.</summary>
    public void Step(CarBody car, Rigidbody3D body, float deep, float dt)
    {
        float before = Seconds; Seconds += dt; m_Bob += dt * 2.4f; float over = Seconds - Floats; bool sinks = over > 0f; Vector3 at = car.Position, up = Quaternion.Euler(car.Transform3D!.Rotation) * Vector3.Up, v = body.LinearVelocity;
        if (sinks && before <= Floats) { if (Player.Current?.Car == car) Player.Current!.Leave(true); car.Damage?.Drown(); car.Driven = false; }
        Pitch = sinks ? -Mathf.Clamp(over * 9f, 0f, 16f) : 2f * MathF.Sin(m_Bob); Roll = 2.2f * MathF.Sin(m_Bob * 0.7f + 1f); Rise = 0.05f * MathF.Sin(m_Bob * 1.1f);
        float goal = Sea.Level - deep - (sinks ? MathF.Min(over * Pace, Down) : 0f), slow = MathF.Exp(-1.5f * dt);
        body.LinearVelocity = new Vector3(v.X * slow, Mathf.Clamp((goal - at.Y) * 4f, -2.5f, 2.5f), v.Z * slow); body.AngularVelocity = Vector3.Cross(up, Vector3.Up) * 3f + new Vector3(0f, body.AngularVelocity.Y * slow, 0f); car.Moved(0f, 0f, 0f, false);
        if (sinks && over < 3f && Dice.Chance(dt * 9f)) Effects.Play("Foam", new Vector3(at.X, Sea.Level + 0.05f, at.Z), Vector3.Up, 2);
    }
}
