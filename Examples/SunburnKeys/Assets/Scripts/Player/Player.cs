using System;
using Funke;
using Funke.Physics;

/// <summary>What it takes to get into a car: nothing, a broken window, or pulling somebody out.</summary>
public enum Entry { Open, Locked, Taken }

/// <summary>Who the player is right now: a person on foot or the driver of a car. PlayerOnFoot and PlayerDriver read the keys for each, PlayerEntry gets into cars.</summary>
public class Player : EntityScript
{
    public Walker? Person;
    public PersonLook? Look;
    public PersonFall? Fall;
    public PersonHealth? Health;
    public Arms? Arms;
    public PlayerEntry? Entry;
    public CameraFollow? View;
    public Outfit? Clothes;
    [ToolTip("How far from a car its door can be reached, in metres.")] public float Reach = 1.7f;
    [ToolTip("A car can be left below this speed, and somebody pulled out of one.")] public float LeaveSpeed = 4f;

    public static Player? Current { get; private set; }
    /// <summary>False while menus are open or the town is loading.</summary>
    public bool HasControl { get; set; }
    /// <summary>The car the player sits in, and the one they sat in last.</summary>
    public CarBody? Car { get; private set; }
    public CarBody? Last { get; private set; }
    /// <summary>This one counts as the last car, as after loading a game.</summary>
    public void Owns(CarBody car) => Last = car;
    /// <summary>The car whose door is in reach.</summary>
    public CarBody? Near { get; private set; }
    /// <summary>The counter, bed or booth in reach. It goes before a car.</summary>
    public Usable? Spot { get; private set; }
    public bool OnFoot => Car == null && Entry is not { Into: not null };
    public Vector3 Position => Car != null ? Car.Position : Person?.Transform3D?.Position ?? Vector3.Zero;
    public event Action<CarBody>? GotIn;
    [ResetOnPlay] private static void Forget() => Current = null;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    public override void OnStart() => Watch(true);
    /// <summary>The camera follows the car or the person.</summary>
    private void Watch(bool cut = false) { if (Car != null) View?.Follow(Car.Entity, 3.8f, 1.6f, cut); else if (Person != null) View?.Follow(Person.Entity, 2.6f, 0.9f, cut); }

    public override void OnUpdate()
    {
        if (Person == null || !OnFoot && Car == null || Health is { Dead: true }) return;
        bool up = Fall is not { IsDown: true }; Spot = up && HasControl ? Usable.Near(this) : null; Near = Car == null && up ? Nearest(Position) : null;
        if (!HasControl || !(Input.GetKeyDown(KeyCode.E) || Input.GetGamepadButtonDown(GamepadButton.Y) || Pad.Pressed(PadKey.Use))) return;
        if (Spot != null) Spot.Use(); else if (Car != null) GetOut(); else if (Near != null) Entry?.Begin(Near);
    }
    private CarBody? Nearest(Vector3 at)
    {
        CarBody? best = null; float reach = Reach;
        foreach (CarBody c in CarBody.All) if (c.Entity.IsEnabled && c.Damage is not { Wrecked: true } && PoliceBoats.Current?.Is(c) != true && !(c.Guided && c.Driven) && c.Velocity.Length() < LeaveSpeed && c.Ride?.Rests != false && MathF.Abs(c.Position.Y - at.Y) < 1.9f && c.Distance(at) is var d && d < reach) { best = c; reach = d; }
        return best;
    }

    public void Sit(CarBody car)
    {
        Near = null; Car = Last = car; Look!.Offset = Vector3.Zero; Look.Done(); Person!.Eyes = null; Person.Entity.IsEnabled = false;
        car.Guided = false; car.Driven = true; car.Throttle = car.Steering = 0f; car.Handbrake = false; car.SpeedLimit = float.MaxValue; car.Blink = 0; if (car.Entity.GetComponent<CarDoors>() is { } doors) doors.Locked = false; Sfx.Play(car.Data?.Doors != false ? "DoorShut" : "Mount", 0.7f); Sfx.Play(car.Data?.Starts ?? "EngineStart", 0.6f); Watch(); GotIn?.Invoke(car);
    }

    /// <summary>Puts the player somewhere else, with the car they sit in. What swims stays in the water.</summary>
    public void Travel(Vector3 to)
    {
        if (Car is { Kind: VehicleKind.Boat or VehicleKind.Plane } && !Sea.At(to)) Leave(true);
        if (Car != null) Car.Place(to, MathF.Atan2(-Car.Forward.X, -Car.Forward.Z) * Mathf.Rad2Deg); else if (Person != null && OnFoot) Person.Place(to, Person.Facing); else return;
        Watch(true);
    }

    /// <summary>Somebody opens the door from outside and pulls.</summary>
    public void DragOut(Vector3 to)
    {
        if (Car is not { } car || Health is { Dead: true }) return;
        if (!OutAt(car, to)) Leave(true); if (Person?.Transform3D is not { } t) return; Vector3 way = to - car.Position; way.Y = 0f; Fall?.Push(way.Normalized() * 4.2f, 1.3f); Health?.Take(new Hurt(4f, Blow.Car, t.Position, way)); Sfx.Play("DoorOpen", 0.7f);
    }
    /// <summary>Out of the car on the side of whoever pulls, beside them.</summary>
    private bool OutAt(CarBody car, Vector3 to)
    {
        int side = (to.X - car.Position.X) * -car.Forward.Z + (to.Z - car.Position.Z) * car.Forward.X > 0f ? 1 : -1; if (Person == null) return false;
        foreach (float along in new[] { 0f, 1.1f, -1.1f })
        {
            Vector3 at = car.Door(side) + car.Forward * along; at.Y = car.Position.Y + 0.05f; if (Physics3D.CheckCapsule(at + new Vector3(0f, 0.65f, 0f), at + new Vector3(0f, 1.5f, 0f), 0.36f)) continue;
            Place(car, at); return true;
        }
        return false;
    }
    /// <summary>Out of the car. now: also at speed and where there is little room.</summary>
    public bool Leave(bool now)
    {
        if (GetOut() || !now || Car is not { } car || Person == null) return Car == null;
        StepOut.Find(car, true, out Vector3 at); Place(car, at); return true;
    }
    private void Place(CarBody car, Vector3 spot)
    {
        Vector3 at = spot, away = at - car.Position; away.Y = 0f;
        car.Throttle = car.Steering = car.Lift = 0f; car.Handbrake = false; car.Driven = false; Car = null; Person!.Entity.IsEnabled = true; Person.Place(at, away.Normalized()); Arms?.Take(Arms.Now); if (car.Data?.Doors != false) { Sfx.Play("DoorOpen", 0.6f); Sfx.Play("DoorShut", 0.5f); } else Sfx.Play("Mount", 0.6f); Watch();
    }
    /// <summary>Leaves the car on a side where nothing stands. False when it is too fast or there is no room.</summary>
    public bool GetOut()
    {
        if (Car is not { } car || Person == null || Mathf.Abs(car.ForwardSpeed) > LeaveSpeed || car.Velocity.Length() > LeaveSpeed + 1f || car.Ride is { Rests: false } || !StepOut.Find(car, false, out Vector3 at)) return false;
        Place(car, at); return true;
    }
}
