using System;
using System.Collections.Generic;
using Funke;

/// <summary>What somebody does at a place: goes in at a door, stands, sits or lies.</summary>
public enum PlaceUse { Inside, Stand, Sit, Lie }
/// <summary>Zebra is the number of the crossing that lies on this piece of the way, or -1.</summary>
[Serializable] public class PathEdge { public int A, B, Zebra; }
[Serializable] public class PlaceRow { public string Name = ""; public int Node; public PlaceUse Use; public float X, Z, Yaw; [ToolTip("Number of the wardrobe in Town people.")] public int Clothes; }

/// <summary>Where people walk and what they walk to. Tools/net.py writes it.</summary>
public class PathNet : DataAsset
{
    public List<Vector2> Nodes = new();
    public List<PathEdge> Edges = new();
    public List<PlaceRow> Places = new();
}
