using System;
using System.Collections.Generic;
using Funke;

/// <summary>Whoever drives something without a roof can be seen on it: a doll in the clothes of the driver.</summary>
public class Rider : EntityScript
{
    public CarBody? Car;
    public Entity? Doll;
    public Outfit? Clothes;
    public List<SkinnedMeshRenderer> Parts = new();
    [ToolTip("The clip they sit in, and its pictures a second.")] public string Clip = "Ride";
    public float Pictures = 10f;
    private bool m_On;
    private object? m_Who;

    public override void OnUpdate()
    {
        bool on = Car is { Driven: true }; if (on != m_On) { m_On = on; if (Doll != null) Doll.IsEnabled = on; m_Who = null; } if (!on) return;
        object? who = Player.Current is { } p && p.Car == Car ? p : Car!.Guided ? Party.Driver(Car) : Traffic.Current?.Of(Car); if (who != m_Who) { m_Who = who; Dress(who); }
        foreach (SkinnedMeshRenderer s in Parts) { s.Speed = 0f; if (s.Clip != Clip) s.Play(Clip, 0f); s.Time = MathF.Floor(Time.ElapsedTime * Pictures) / Pictures % Mathf.Max(s.GetClipLength(Clip), 0.1f); }
    }
    private void Dress(object? who)
    {
        if (who is Player p) { if (p.Clothes is { } own) Clothes?.Wear(own.Now); }
        else if (who is Friend f) Clothes?.Wear(f.Look);
        else if (who is TownCar c) Clothes?.Wear(Drivers.Of(c).Look);
    }
}
