using Funke;

/// <summary>What it is. Everything but cars and bikes has a Ride of its own.</summary>
public enum VehicleKind { Car, Bike, Boat, Helicopter, Plane }

/// <summary>How something drives. One asset for each kind of car, bike, boat and aircraft.</summary>
public class CarData : DataAsset
{
    [ToolTip("What the game calls it.")] public string Title = "Car";
    [ToolTip("It belongs to the police or the army: nobody else may sit in it.")] public bool Official;
    [ToolTip("How to steer it, said once when the player gets in for the first time.")] public string Hint = "";
    public VehicleKind Kind;
    [ToolTip("It has doors that slam. Bikes, boats and open cars do not.")] public bool Doors = true;
    [ToolTip("It keeps its own colour in the traffic and at the kerb, such as a taxi.")] public bool OwnColor;
    [ToolTip("The sound of its motor starting.")] public string Starts = "EngineStart";
    [Header("Speed")]
    [ToolTip("Metres per second.")] public float TopSpeed = 25f;
    public float Acceleration = 14f, Braking = 26f, Reverse = 9f;
    [ToolTip("Slows the car while no pedal is pressed, in m/s².")] public float Coasting = 3.5f;
    [Header("Turning")]
    [ToolTip("Fastest turn in degrees per second.")] public float TurnRate = 150f;
    [ToolTip("How quickly the car answers the wheel.")] public float TurnResponse = 9f;
    [ToolTip("Sideways slip that the tyres stop each second, in m/s².")] public float Grip = 38f;
    [ToolTip("The same with the handbrake on.")] public float DriftGrip = 11f;
    [ToolTip("How much further the car turns in with the handbrake on.")] public float DriftTurn = 1.35f;
    [Header("Body")]
    public float WheelRadius = 0.42f, FrontAxle = 1.45f, RearAxle = -1.4f, Track = 0.99f;
    [ToolTip("Metres from the axles to the bumpers, and from the middle to a bumper for the distance that others keep.")] public float Overhang = 0.8f, Half = 2.45f;
    public float SpringTravel = 0.3f, SpringRate = 60f, SpringDamping = 7f;
}
