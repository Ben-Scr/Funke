using System.Collections.Generic;

/// <summary>Everything a saved game remembers. Weapons are kept by their title, meshes by their id, colours as 0xRRGGBB. New fields need a value that fits old files.</summary>
public sealed class SaveFile
{
    public sealed class Gun { public string Id { get; set; } = ""; public int Loaded { get; set; } public int Spare { get; set; } }
    public sealed class Part { public string Mesh { get; set; } = "0"; public int Color { get; set; } }
    public sealed class Ride { public string Kind { get; set; } = ""; public float X { get; set; } public float Z { get; set; } public float Yaw { get; set; } public int Paint { get; set; } }

    public string Home { get; set; } = "";
    public string Place { get; set; } = "";
    public float Played { get; set; }
    public int Cash { get; set; }
    public float Health { get; set; } = 100f;
    public float Vest { get; set; }
    public List<Gun> Guns { get; set; } = new();
    /// <summary>What the police keep.</summary>
    public List<Gun> Evidence { get; set; } = new();
    /// <summary>Head, top, legs and feet, then the colours of the skin and the second one of head and top.</summary>
    public List<Part> Clothes { get; set; } = new();
    public int Skin { get; set; }
    public int Second { get; set; }
    public int TopSecond { get; set; }
    public List<string> Homes { get; set; } = new();
    /// <summary>The car that stood at the safe house.</summary>
    public Ride? Car { get; set; }
}
