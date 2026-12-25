using System;
using Funke;

/// <summary>Somebody of the police or the army. While they sit in their car only this exists; outside they are a Citizen with Doing.Duty, see OfficerDuty.</summary>
public sealed class Officer
{
    public readonly UnitData Unit;
    public PoliceCar? Car { get; set; }
    /// <summary>Who walks around as this officer, or nobody while they sit in the car.</summary>
    public Citizen? Who { get; set; }
    public bool Aboard => Who == null && !Gone;
    /// <summary>Dead, or left behind for good.</summary>
    public bool Gone { get; private set; }
    public float Health { get; set; }
    public float Vest { get; set; }
    public readonly Eyes Eyes = new();
    /// <summary>On the way back to the car.</summary>
    public bool Returns { get; set; }
    /// <summary>Where they stand when nothing happens, or behind a road block.</summary>
    public Vector3? Post { get; set; }
    /// <summary>The place they are searching now, seconds until they give up on it, and how many are left.</summary>
    public Vector3? Goal { get; set; }
    public float Wait { get; set; }
    public int Places { get; set; }
    public float Shouts { get; set; }
    private readonly uint m_Seed = (uint)(Dice.Roll() * 1e6f) + 1u;
    private readonly Clothes m_Look;

    public Officer(UnitData unit, PoliceCar? car) { Unit = unit; Car = car; Health = unit.Temper?.Health ?? 80f; Vest = unit.Vest; m_Look = unit.Wardrobe?.Pick(m_Seed) ?? default; }

    /// <summary>Steps out of the car. False when there is no body for them right now.</summary>
    public bool GetOut(Vector3 at, Vector3 facing)
    {
        if (Who != null || Gone || Unit.Temper == null || TownPeople.Current is not { } people) return false;
        Citizen c = new(m_Look, 2.2f, Unit.Temper) { Position = at, Facing = facing, Officer = this, Extra = true, Doing = Doing.Duty }; people.ShowNow(c, true); if (c.Body == null) return false;
        c.Health?.Set(Health); if (c.Health != null) c.Health.Vest = Vest; people.All.Add(c); Who = c; Returns = false; Goal = null; Wait = 0f; return true;
    }
    /// <summary>Back in the car, or out of sight while the car still counts on them.</summary>
    public void GetIn() { if (Who is not { } c) return; Health = c.Health?.Now ?? Health; Vest = c.Health?.Vest ?? Vest; Who = null; c.Officer = null; Eyes.Close(); if (c.Doing != Doing.Dead) TownPeople.Current?.Remove(c); if (Car == null) Gone = true; }
    /// <summary>Nobody sees them any more: back in the car, or gone.</summary>
    public void OutOfSight() { Health = Who?.Health?.Now ?? Health; Vest = Who?.Health?.Vest ?? Vest; Who = null; Eyes.Close(); if (Car == null) Gone = true; }
    public void Die() { Who = null; Gone = true; Eyes.Close(); Car?.Crew.Remove(this); Car = null; }
    /// <summary>Their car is no longer theirs: they stay on foot.</summary>
    public void LoseCar() { Car = null; Returns = false; }
}
