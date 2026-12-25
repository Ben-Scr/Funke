using System;
using System.Collections.Generic;
using Funke;

public enum LaneKind { Road, Turn, Park }
/// <summary>What a car does before it drives into a turn: nothing, stop, wait for the lights, or let others go first.</summary>
public enum LaneRule { Go, Stop, Light, Yield }
/// <summary>The first one in goes on, this lane waits for the other, or both begin in the same place.</summary>
public enum Clash { FirstIn, Yields, SameStart }

[Serializable] public class LaneRow { public string Name = ""; public int First, Count; public float Limit; public LaneKind Kind; public LaneRule Rule; public int Junction, Group, Side, Origin, Left, Right, Against; public bool Reverse; public int Lot, FirstNext, NextCount; }
[Serializable] public class ConflictRow { public int Lane, Other; public float From, To, OtherFrom, OtherTo; public Clash How; }
[Serializable] public class SpotRow { public string Place = ""; public int Lane; public float S; public int Enter, Back, Out, Joins; public float At; public int Lot; public float X, Z, Yaw; public int Goal, FirstStep, StepCount; }
[Serializable] public class ZebraRow { public float AX, AZ, BX, BZ; public int Lights, Group; }
[Serializable] public class CrossedRow { public int Zebra, Lane; public float S; }

/// <summary>The lanes of the town, every permitted turn, who waits for whom, places to park and zebra crossings. Tools/net.py writes it.</summary>
public class RoadNet : DataAsset
{
    public List<Vector2> Points = new();
    public List<LaneRow> Lanes = new();
    public List<int> Next = new();
    public List<ConflictRow> Conflicts = new();
    public List<SpotRow> Spots = new();
    public List<ZebraRow> Zebras = new();
    public List<CrossedRow> Crossed = new();
    [ToolTip("The ways from parked cars to doors.")] public List<Vector2> Steps = new();
}
