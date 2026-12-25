using System.Collections.Generic;
using Funke;

/// <summary>A kind of police car with the people in it. Another kind is one more asset.</summary>
[CreateDataAsset("Sunburn Keys/Police unit")]
public class UnitData : DataAsset
{
    public string Title = "Patrol";
    [ToolTip("The prefab, and how many of them are kept ready.")] public Entity? Car;
    public int Ready = 5;
    [Header("The crew")]
    public int Crew = 2;
    public WardrobeData? Wardrobe;
    [ToolTip("Health, speed and weapons.")] public TemperData? Temper;
    [ToolTip("Armour of the crew, 0 to 100.")] public float Vest;
    [Header("How they shoot")]
    [ToolTip("From this far away.")] public float Range = 13f;
    [ToolTip("Shots in a row, seconds until the next ones, and degrees that they miss by.")] public int Burst = 1;
    public float Pause = 1.2f, Unsteady = 6f;
    [Header("The car")]
    [ToolTip("Metres per second on the way to the player, and while they search.")] public float Hurry = 24f, Calm = 9f;
    [ToolTip("A weapon on the roof that shoots while they drive.")] public WeaponData? Mounted;
    [ToolTip("They stay in the car and only shoot from it.")] public bool StaysInside;
    [ToolTip("How often the weapon on the roof shoots, in seconds.")] public float MountedEvery = 0.16f;
    [Header("Words")] public List<string> Stop = new(), Search = new();
}
