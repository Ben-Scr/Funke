using System;
using System.Collections.Generic;
using Funke;

/// <summary>A place with a name, and where to arrive at it.</summary>
[Serializable] public class Landmark { public string Name = ""; public float X, Z; }
/// <summary>A part of the town, from corner to corner. Where two overlap, the first of the list counts.</summary>
[Serializable] public class District { public string Name = ""; public float West, North, East, South; public bool Holds(Vector3 p) => p.X >= West && p.X < East && p.Z >= North && p.Z < South; }
/// <summary>What a sign on the map stands for.</summary>
public enum MapSignKind { Food, Weapons, Clothes, Doctor, Garage, Police, Home, ForSale }
[Serializable] public class MapSign { public MapSignKind Kind; public string Name = ""; public float X, Z; }
/// <summary>A safe house. X, Z is its door; Price 0 belongs to the player from the start.</summary>
[Serializable] public class HomeRow { public string Id = "", Name = ""; public int Price; public float X, Z, Yaw; }

/// <summary>What lies on the ground.</summary>
public enum Soil { Road, Walk, Grass, Sand, Water, Lot, Dirt, House }

/// <summary>How the town is cut into scenes, and what is where. Tools/build_all.py writes it together with them.</summary>
public class TownData : DataAsset
{
    [ToolTip("Places with a name.")] public List<Landmark> Landmarks = new();
    public List<District> Districts = new();
    [ToolTip("What the map shows.")] public List<MapSign> Signs = new();
    public List<HomeRow> Homes = new();
    [ToolTip("Scenes are called Piece_<column>_<row>.")] public int Columns = 4, Rows = 3;
    [ToolTip("Edge of a piece in metres.")] public float Size = 130f;
    [ToolTip("The north-west corner of the first piece.")] public Vector2 Corner = new(-260f, -195f);
    [ToolTip("How high the water stands. The ground is 0.")] public float SeaLevel = -0.35f;
    [ToolTip("Pieces of open sea. They have no scene.")] public List<int> Open = new();
    [ToolTip("The middle of the highway from west to east.")] public List<Vector2> Highway = new();
    [ToolTip("One letter for every square metre, row by row: r road, w walk, g grass, s sand, o water, l parking lot, d dirt, b house.")] public List<string> Ground = new();

    public Soil SoilAt(Vector3 p) => SoilAt((int)MathF.Floor(p.X - Corner.X), (int)MathF.Floor(p.Z - Corner.Y));
    /// <summary>A square metre, counted from the corner.</summary>
    public Soil SoilAt(int x, int z)
    {
        if (z < 0 || z >= Ground.Count || x < 0 || x >= Ground[z].Length) return Soil.Water;
        return Ground[z][x] switch { 'g' => Soil.Grass, 's' => Soil.Sand, 'o' => Soil.Water, 'w' => Soil.Walk, 'l' => Soil.Lot, 'd' => Soil.Dirt, 'b' => Soil.House, _ => Soil.Road };
    }
    public string? DistrictAt(Vector3 p) => Districts.Find(d => d.Holds(p))?.Name;
    public int Count => Columns * Rows;
    public string Name(int piece) => $"Piece_{piece % Columns}_{piece / Columns}";
    /// <summary>The piece that holds a point, or -1.</summary>
    public int At(Vector3 p) { int x = (int)MathF.Floor((p.X - Corner.X) / Size), z = (int)MathF.Floor((p.Z - Corner.Y) / Size); return x < 0 || z < 0 || x >= Columns || z >= Rows ? -1 : z * Columns + x; }
    /// <summary>Metres from a point to the nearest edge of a piece, 0 inside.</summary>
    public float Distance(int piece, Vector3 p)
    {
        float x = Corner.X + piece % Columns * Size, z = Corner.Y + piece / Columns * Size;
        return new Vector2(Mathf.Max(Mathf.Max(x - p.X, p.X - x - Size), 0f), Mathf.Max(Mathf.Max(z - p.Z, p.Z - z - Size), 0f)).Length();
    }
}
