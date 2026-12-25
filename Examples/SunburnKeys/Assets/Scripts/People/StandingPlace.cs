using System;
using System.Collections.Generic;
using Funke;

/// <summary>A place where somebody stands around. TownPeople puts a person there while the player is near. Move, turn or copy it freely.</summary>
public class StandingPlace : EntityScript
{
    [ToolTip("What the person here may wear.")] public WardrobeData? Wardrobe;
    [ToolTip("Which look of the wardrobe. 0 takes one that belongs to this place.")] public int Seed;
    [ToolTip("One of the police stands here. Nothing: somebody of the town.")] public UnitData? Unit;
    [ToolTip("Behind a counter: looks ahead and does nothing else.")] public bool Works;
    public static readonly List<StandingPlace> All = new();
    [ResetOnPlay] private static void Forget() => All.Clear();

    public Vector3 Position { get; private set; }
    public Vector3 Facing { get; private set; }
    /// <summary>Who stands here right now.</summary>
    public Citizen? Person { get; set; }

    public override void OnStart()
    {
        if (Transform3D == null) return;
        Position = Transform3D.WorldPosition; Facing = Transform3D.WorldRotation * new Vector3(0f, 0f, -1f); All.Add(this);
    }
    public override void OnDestroy() => All.Remove(this);
    /// <summary>What to do here: talk with somebody who stands near by, look at the phone, or nothing.</summary>
    public string Act() { if (Works) return ""; foreach (StandingPlace s in All) if (s != this && CarEyes.Flat(s.Position, Position) < 2.4f) return All.IndexOf(this) < All.IndexOf(s) ? "Talk" : ""; return (int)(MathF.Abs(Position.X) * 10f) % 3 == 0 ? "Phone" : ""; }
    /// <summary>The same place always gives the same look.</summary>
    public Clothes Look() => Wardrobe == null ? default : Wardrobe.Pick(Seed != 0 ? (uint)Seed : (uint)(int)(Position.X * 8f) * 73856093u ^ (uint)(int)(Position.Z * 8f) * 19349663u);
}
