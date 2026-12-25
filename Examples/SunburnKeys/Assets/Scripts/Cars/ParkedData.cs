using System;
using System.Collections.Generic;
using Funke;

/// <summary>A car that stands somewhere: which of the kinds, where, and its colour.</summary>
[Serializable] public class ParkedRow { [ToolTip("Number in the list of the parked cars.")] public int Kind; public float X, Z, Yaw, R, G, B; [ToolTip("Height in metres: a roof, or the water.")] public float Y; }

/// <summary>Where cars stand that nobody drives. Tools/build_all.py writes it.</summary>
public class ParkedData : DataAsset { public List<ParkedRow> Cars = new(); }
