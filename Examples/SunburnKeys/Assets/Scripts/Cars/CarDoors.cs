using System;
using Funke;
using Random = Funke.Random;

/// <summary>Locks and the alarm of a car.</summary>
public class CarDoors : EntityScript
{
    public CarBody? Car;
    public bool Locked;
    [ToolTip("How many of the cars that stand around at the start are locked.")] [ClampValue(0f, 1f)] public float LockedShare = 0.5f;
    [ToolTip("How often breaking in sets off the alarm.")] [ClampValue(0f, 1f)] public float AlarmChance = 0.35f;
    public float AlarmSeconds = 13f;
    public bool Alarmed => m_Alarm > 0f;
    private float m_Alarm;
    private static readonly Random s_Random = new(31u);

    public override void OnStart() { if (!Locked && Car != null && Traffic.Current?.Of(Car) == null && Transform3D is { } t && t.Position.Y > -1f) { float n = MathF.Abs(MathF.Sin(t.Position.X * 12.9898f + t.Position.Z * 78.233f)) * 43758.547f; Locked = n - MathF.Floor(n) < LockedShare; } }
    public void Break()
    {
        Locked = false; if (Car == null) return; Sfx.Play("Glass", 0.7f, Car.Position); if (Player.Current?.Entry?.Into == Car) Crimes.Happen(Crime.BreakIn, Car.Position, Car); Alarm.Raise(Fright.Theft, Car.Position, 11f);
        if (s_Random.NextFloat() < AlarmChance) m_Alarm = AlarmSeconds;
    }
    /// <summary>Tests and the owner's key.</summary>
    public void Ring(float seconds) => m_Alarm = seconds;
    public override void OnUpdate()
    {
        if (m_Alarm <= 0f || Car == null) return;
        float before = m_Alarm; m_Alarm -= Time.DeltaTime; Car.Blink = m_Alarm > 0f ? 2 : 0; if ((int)(before / 0.44f) != (int)(m_Alarm / 0.44f)) Sfx.Play("Alarm", 0.5f, Car.Position);
    }
}
