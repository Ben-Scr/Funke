using Funke;

public enum WeaponKind { Hands, Gun }

/// <summary>A weapon. One asset for each; the game knows those that are listed in the Armoury.</summary>
[CreateDataAsset("Sunburn Keys/Weapon")]
public class WeaponData : DataAsset
{
    [ToolTip("What the game calls it.")] public string Title = "Weapon";
    public WeaponKind Kind = WeaponKind.Gun;
    [Header("Models")]
    [ToolTip("The part that hangs on the hand, like clothes. Nothing for fists.")] public Mesh? Held;
    [ToolTip("How it lies on the ground.")] public Mesh? Lying;
    public Texture? Icon;
    [Header("In the shop")] public int Price;
    [ToolTip("For one more magazine. 0: it needs none.")] public int RoundsPrice;
    [Header("Effect")]
    [ToolTip("Taken from the health of a person, for each bullet.")] public float Damage = 20f;
    [ToolTip("How much of that a car takes.")] public float OnCars = 0.5f;
    [ToolTip("Metres.")] public float Range = 45f;
    [ToolTip("Seconds from one shot or blow to the next.")] public float Every = 0.3f;
    [ToolTip("Metres per second that it pushes somebody back.")] public float Push = 2f;
    [ToolTip("How often it knocks somebody off their feet.")] [ClampValue(0f, 1f)] public float KnockDown;
    [Header("Guns")]
    [ToolTip("Degrees.")] public float Spread = 2f;
    public int Pellets = 1;
    [ToolTip("Goes on firing while the button is held.")] public bool Automatic;
    [ToolTip("Can be used out of a car.")] public bool FromCar;
    [ToolTip("Rounds in the magazine, in one that is found, and the most that can be carried.")] public int Magazine, Found, Most;
    public float ReloadSeconds = 0.9f;
    [ToolTip("From the hand to the muzzle, in metres.")] public float Barrel = 0.4f;
    [Header("Movement and sound")]
    [ToolTip("Clip while it is raised.")] public string Hold = "Guard";
    [ToolTip("Clips of a shot or a blow, in turn, with a space between them.")] public string Attack = "PunchR PunchL";
    [ToolTip("When a blow lands, as a share of the clip.")] public float LandsAt = 0.5f;
    public string Sound = "", HitSound = "";
    public float Volume = 0.7f;
    [ToolTip("Metres in which people take fright.")] public float Loud;
    [ToolTip("How much the picture shakes.")] public float Kick;
}
