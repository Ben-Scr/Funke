using System;
using System.Collections.Generic;
using Funke;

/// <summary>What the police care about. New ones go to the end: the rules are saved by number.</summary>
public enum Crime { Crash, BreakIn, Gunfire, Theft, Assault, Mugging, Robbery, Shooting, Killing, ShootPolice, KillPolice, Trespass }
public enum FireRule { Never, WhenShotAt, Always }

[Serializable] public class CrimeRow
{
    public Crime Kind;
    [ToolTip("What the radio calls it.")] public string Name = "";
    public float Points = 10f;
    [ToolTip("Seconds until the same thing done to the same victim counts again.")] public float Again = 8f;
}

/// <summary>What one more star brings.</summary>
[Serializable] public class StarRow
{
    [ToolTip("Points of all crimes together from which this star shines.")] public float Points = 10f;
    [Header("Who comes")] public int Patrols = 1;
    public int Vans, Trucks, Armour;
    [ToolTip("Seconds between two cars that set out.")] public float Every = 3f;
    public bool Blocks, Spikes, Helicopter, HelicopterShoots;
    [ToolTip("Police boats, while the player is on the water.")] public int Boats;
    [Header("What they may do")] public FireRule Fire;
    [ToolTip("They try to put handcuffs on the player.")] public bool Arrests = true;
    [ToolTip("They push the player's car off the road.")] public bool Rams;
    [Header("Giving up")]
    [ToolTip("Seconds without being seen until this star goes out, inside the search area and outside of it.")] public float Fades = 20f, FadesOutside = 8f;
    [ToolTip("Metres that the search area can grow to.")] public float Radius = 90f;
}

/// <summary>All numbers of the police. One asset; every value can be changed while playing.</summary>
[CreateDataAsset("Sunburn Keys/Police rules")]
public class PoliceData : DataAsset
{
    public List<CrimeRow> Crimes = new();
    [ToolTip("From the first to the last star.")] public List<StarRow> Stars = new();
    [Header("Witnesses")]
    [ToolTip("Metres from which people see a crime, and seconds that a call takes.")] public float WitnessSees = 24f;
    public float CallSeconds = 4f;
    [ToolTip("How many call about the same crime at a time.")] public int Callers = 2;
    [ToolTip("How many of those who saw it care enough to call.")] [ClampValue(0f, 1f)] public float CallShare = 0.6f;
    [Header("Eyes")]
    [ToolTip("Metres from which an officer on foot, one in a car and the helicopter recognise somebody who looks as described.")] public float FootSees = 30f, CarSees = 38f, AirSees = 34f;
    [ToolTip("The same for somebody who looks different.")] public float Stranger = 8f;
    [ToolTip("Half of the angle they look at, in degrees.")] public float Angle = 62f;
    [ToolTip("Seconds they need to be sure, close by and at the end of their sight.")] public float NoticeNear = 0.2f, NoticeFar = 1.3f;
    [Header("The search")]
    [ToolTip("Seconds without anybody seeing the player until they have lost them.")] public float LostAfter = 3f;
    [ToolTip("Metres of the area at the beginning, and metres a second that it grows: for somebody on foot, and in a car.")] public float FirstRadius = 16f, GrowsFoot = 4.5f, GrowsCar = 11f;
    [ToolTip("Seconds that a place stays hot after the last star, and its radius in metres.")] public float HotSeconds = 170f, HotRadius = 70f;
    [Header("Arrest")]
    [ToolTip("Seconds that an officer needs to put on the handcuffs, and how close they have to be.")] public float CuffSeconds = 1.5f, CuffReach = 1.9f;
    [ToolTip("Share of the cash that is gone after an arrest.")] [ClampValue(0f, 1f)] public float Fine = 0.1f;

    public CrimeRow? Of(Crime kind) => Crimes.Find(c => c.Kind == kind);
    /// <summary>How many stars so many points are.</summary>
    public int StarsFor(float points) { int n = 0; while (n < Stars.Count && points >= Stars[n].Points) n++; return n; }
}
