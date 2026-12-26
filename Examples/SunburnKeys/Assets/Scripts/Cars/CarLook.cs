using System;
using System.Collections.Generic;
using Funke;

/// <summary>What is seen of a car: turns it in steps like drawn pictures, wheels, lights and tyre marks. Logic never depends on it.</summary>
public class CarLook : EntityScript
{
    public CarBody? Car;
    [Header("Parts")]
    public Entity? Visual;
    public MeshRenderer? Body;
    [ToolTip("Front left, front right, rear left, rear right. Two are the wheels of a bike.")] public List<Entity> Wheels = new();
    [Header("Picture")]
    [ToolTip("Directions the car is drawn in. 0 turns smoothly.")] public int Directions = 64;
    public float RollDegrees = 4.5f, PitchDegrees = 2.5f;
    /// <summary>It lies on its side.</summary>
    public bool Lies { get; set; }
    /// <summary>Its place among the things that fade because they hide the player, 1 to 4, or 0. See Veils.</summary>
    public int Veil { get; set; }
    private int m_Veil;
    private float m_Roll, m_Pitch, m_Lie;
    private int m_Switches = -1;
    private float m_Dents;

    public override void OnUpdate()
    {
        if (Car?.Data is not { } data || Transform3D == null || Visual?.Transform3D is not { } look) return;
        float dt = Time.DeltaTime; Vector3 at = Transform3D.Position; Quaternion own = Quaternion.Euler(Transform3D.Rotation), back = new(-own.X, -own.Y, -own.Z, own.W);
        Vector3 f = own * new Vector3(0f, 0f, -1f); float yaw = MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg, step = Directions == 0 ? yaw : MathF.Round(yaw * Directions / 360f) * 360f / Directions;
        Vector3 shown = PixelCamera.Current is { } picture ? picture.Snap(at) : at;
        m_Roll = Mathf.Lerp(m_Roll, Mathf.Clamp(Car.Steered * Car.ForwardSpeed / 20f, -1f, 1f) * RollDegrees, 1f - MathF.Exp(-9f * dt));
        m_Pitch = Mathf.Lerp(m_Pitch, (Car.Braking ? -1f : Car.Throttle > 0.1f ? 0.6f : 0f) * PitchDegrees, 1f - MathF.Exp(-7f * dt));
        m_Lie = Mathf.MoveTowards(m_Lie, Lies ? 1f : 0f, dt * (Lies ? 4f : 3f)); bool rides = Car.Ride is { Takes: true }; if (rides) (m_Pitch, m_Roll) = (Car.Ride!.Pitch, Car.Ride.Roll); if (rides) { shown.Y += Car.Ride!.Rise; if (Car.Height > 0.3f && PixelCamera.Current is { } air) shown.Y = air.SnapUp(shown.Y); } shown.Y += m_Lie * 0.24f;
        // The body keeps its true pitch and roll; only the direction and the place jump from step to step.
        Quaternion turn = Quaternion.Euler(0f, -yaw, 0f) * own; look.LocalPosition = back * (shown - at); look.LocalRotation = back * (Quaternion.Euler(0f, step, 0f) * turn * Quaternion.Euler(m_Pitch, 0f, m_Roll + m_Lie * 76f + (Wheels.Count == 2 && !Car.Driven ? 9f * (1f - m_Lie) : 0f)));
        for (int i = 0; i < Wheels.Count; i++) if (Wheels[i].Transform3D is { } w)
        {
            int spring = Wheels.Count == 2 ? i * 2 : i; w.Position = new Vector3(w.Position.X, data.WheelRadius + Mathf.Clamp(Car.WheelLift(spring), -0.12f, 0.16f) - (Car.Damage?.Flat(spring) == true ? 0.09f : 0f), w.Position.Z);
            if (spring < 2) w.Rotation = new Vector3(0f, -Car.Steered * 28f, 0f);
        }
        bool lit = Car.Blink != 0 && Time.ElapsedTime % 0.8f < 0.45f; int s = (Car.Damage?.Bits ?? 0) + (Car.Driven ? 1 : 0) + (Car.Braking || Car.Driven && Car.Handbrake ? 2 : 0) + (lit && Car.Blink != 1 ? 16 : 0) + (lit && Car.Blink > 0 ? 32 : 0) + (Car.Siren ? Time.ElapsedTime % 0.44f < 0.22f ? 4 : 8 : 0) + Veil * 256;
        float dents = Car.Damage?.Dents ?? 0f;
        if ((s != m_Switches || dents != m_Dents) && Body != null) { m_Switches = s; m_Dents = dents; Body.InstanceValues.SetVector("own", new Vector4(s, 0f, 0f, dents)); }
        if (Veil != m_Veil) { m_Veil = Veil; foreach (Entity w in Wheels) w.GetComponent<MeshRenderer>()?.InstanceValues.SetVector("own", new Vector4(Veil * 256f, 0f, 0f, 0f)); }
        Tyres();
    }

    private void Tyres()
    {
        if (Wheels.Count == 0 || TyreMarks.Current is not { } marks) return;
        bool slides = Car!.Slides;
        for (int i = 2; i < (Wheels.Count == 2 ? 3 : 4); i++)
        {
            if (slides) { Vector3 at = Car.Position + new Vector3(-Car.Forward.Z, 0f, Car.Forward.X) * (Car.Data!.Kind == VehicleKind.Bike ? 0f : Car.Data.Track * (i == 2 ? -1f : 1f)) + Car.Forward * Car.Data.RearAxle; at.Y = Car.Floor(i) + 0.03f; marks.Draw(this, i, at); }
            else marks.Lift(this, i);
        }
    }
}
