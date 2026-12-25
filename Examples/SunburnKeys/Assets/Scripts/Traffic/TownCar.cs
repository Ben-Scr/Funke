using System;
using System.Collections.Generic;
using Funke;

public enum CarState { Parked, Driving, Upset, Chase, Lost, Police }

/// <summary>A car of the town with somebody who wants to go somewhere. Near the player it is a real car (Body), elsewhere only a point on its lane that follows the same rules.</summary>
public sealed class TownCar
{
    public readonly int Id;
    public readonly CarBody Body;
    /// <summary>How fast this driver likes to go, 1 is the limit.</summary>
    public float Haste => m_Haste * (Rush > 0f ? 1.5f : 1f);
    private readonly float m_Haste;
    public readonly CarDoors? Doors;
    public TownCar(int id, CarBody body, float haste) { Id = id; Body = body; m_Haste = haste; Doors = body.Entity.GetComponent<CarDoors>(); }
    /// <summary>Who drives it, once somebody has seen them. Aboard: they sit in it; Called: they are on the way to it.</summary>
    public Citizen? Driver { get; set; }
    /// <summary>A patrol car on its rounds. Dispatch may take it out of the traffic.</summary>
    public bool Police { get; init; }
    public bool Aboard { get; set; }
    public bool Called { get; set; }
    /// <summary>Seconds of standing still after a shock, of fleeing, and of waiting behind something.</summary>
    public float Pause { get; set; }
    public float Rush { get; set; }
    public float Patience { get; set; }
    /// <summary>All crashes the player had with them, in m/s, and what is left of the driver when shots go through the windows.</summary>
    public float Anger { get; set; }
    public float DriverHealth { get; set; } = 60f;

    public CarState State { get; set; }
    public Lane Lane { get; private set; } = null!;
    /// <summary>Metres along the lane, of the middle of the car.</summary>
    public float S { get; private set; }
    /// <summary>In the direction of the lane, also when it is driven in reverse.</summary>
    public float Speed { get; private set; }
    public readonly List<Lane> Route = new();
    /// <summary>Where it stands or came from, and where it is going.</summary>
    public Spot? At { get; set; }
    public Spot? Goal { get; set; }
    private Lane? m_To; private float m_ToAt;
    /// <summary>Finds the way to a place on a lane, and into the parking place there.</summary>
    public bool Go(Lane from, float at, Lane to, float toAt, Spot? park)
    {
        if (!RoadMap.Current!.Route(from, at, to, toAt, Route, 4f + Speed * Speed / 6f)) return false;        // no goal nearer than it can brake
        (m_To, m_ToAt, Goal) = (to, toAt, park); if (park != null) Route.Add(park.Enter); return true;
    }
    /// <summary>The same way, beginning on the lane beside.</summary>
    public bool GoFrom(Lane beside) => m_To != null && Go(beside, beside.Near(Position, out _), m_To, m_ToAt, Goal);
    /// <summary>Is the real car there?</summary>
    public bool Shown { get; set; }
    /// <summary>Metres to the right of the lane, while changing lanes. The lane it comes from still counts it.</summary>
    public float Shift { get; private set; }
    public Lane? Came { get; private set; }
    /// <summary>Metres to the right to get past something that stands in the way.</summary>
    public float Dodge { get; set; }
    public float DodgeNow { get; private set; }
    /// <summary>-1 left, 1 right, 2 both.</summary>
    public int Blink { get; set; }
    public float Accel { get; private set; }
    /// <summary>What holds it up right now, for tests, and for how many seconds it has been standing.</summary>
    public string Why { get; set; } = "";
    public float Stood { get; set; }
    /// <summary>Something that is not a car of the town stands in its way.</summary>
    public bool Blocked { get; set; }
    /// <summary>Metres from the nose to that thing, and seconds of backing away from it.</summary>
    public float Gap { get; set; }
    public float Backing { get; set; }
    /// <summary>It has come to a stop at the line in front of it.</summary>
    public bool Halted { get; set; }
    public float Away { get; private set; }
    /// <summary>Seconds until it may change lanes again.</summary>
    public float Calm { get; set; }
    private float m_Think;

    public float Half => Body.Data?.Half ?? 2.45f;
    /// <summary>Metres left on this lane.</summary>
    public float Exit => End(Lane, Route.Count > 0 ? Route[0] : null) - S;
    /// <summary>Where a lane ends for this car: at its end, or where the way into the parking place begins.</summary>
    public float End(Lane lane, Lane? next) => next != null && Goal != null && next == Goal.Enter ? Goal.Row.S : lane.Length;
    public Vector3 Position => Shown ? Body.Position : Lane.Point(S) + Right(Lane.Direction(S)) * Shift;
    public static Vector3 Right(Vector3 d) => new(-d.Z, 0f, d.X);

    public void Put(Lane lane, float s, float speed = 0f)
    {
        Leave(); Lane = lane; S = s; Speed = speed; lane.Cars.Add(this); Shift = DodgeNow = Dodge = 0f; Came = null; Halted = false; Stood = Backing = 0f;
    }
    /// <summary>Takes it off the roads: nobody waits for it any more.</summary>
    public void Leave() { if (Lane == null) return; Lane.Cars.Remove(this); foreach (Lane l in Lane.Next) l.Booked.Remove(this); }

    public void Drive(float dt)
    {
        if ((m_Think -= dt) <= 0f) { m_Think = 0.1f; Accel = CarRules.Think(this); }
        Rush -= dt; if (Pause > 0f) { Pause -= dt; Accel = -6f; }
        if (Shown) DriverMood.Wait(this, dt);
        if (Shown)
        {
            S = Lane.Near(Body.Position, S, 7f, out _); Away = CarEyes.Flat(Body.Position, Ahead(0f)); Speed = MathF.Max(0f, Body.ForwardSpeed * (Lane.Row.Reverse ? -1f : 1f));
            CarHands.Drive(this, dt);
        }
        else { Speed = MathF.Max(0f, Speed + Accel * dt); S += Speed * dt; }
        Stood = Speed < 0.4f ? Stood + dt : 0f; Calm -= dt;
        float side = MathF.Min(Speed * 0.3f, 2.7f) * dt; Shift = Mathf.MoveTowards(Shift, 0f, Why is "player" or "thing" ? MathF.Max(side, 2.2f * dt) : side); DodgeNow = Mathf.MoveTowards(DodgeNow, Dodge, MathF.Max(side * 1.3f, 2.2f * dt)); if (Shift == 0f) Came = null;
        if (Route.Count == 0) return;
        Lane next = Route[0]; float over = S - End(Lane, next); bool turns = next.Row.Reverse != Lane.Row.Reverse;
        if (next == Lane.Left || next == Lane.Right || over < (turns ? -0.3f : 0f)) return;
        if (Goal != null && next == Goal.Enter && over > 4f) { Traffic.Current!.Miss(this); return; }
        Route.RemoveAt(0); bool joins = At != null && next == At.Joins && (Lane == At.Back || Lane == At.Out);
        float before = Shift, dodge = DodgeNow, aim = Dodge; Lane? came = Came; Put(next, joins ? At!.Row.At + MathF.Max(0f, over) : turns ? 0f : over, turns || joins && Lane.Row.Reverse ? 0f : Speed); if (next.Kind != LaneKind.Park) { Shift = before; DodgeNow = dodge; Dodge = aim; Came = came; }
        next.Booked.Remove(this); if (joins) Traffic.Current!.Joined(this);
    }

    /// <summary>It stands on its lane, wherever it was pushed to.</summary>
    public void Rest() { S = Lane.Near(Body.Position, S, 7f, out _); Speed = 0f; Accel = 0f; }
    /// <summary>Moves over into a neighbouring lane. The picture follows smoothly.</summary>
    public void Change(Lane to)
    {
        Vector3 p = Position; float s = to.Near(p, S * to.Length / Lane.Length, 25f, out _), speed = Speed; Lane from = Lane; Vector3 side = Right(to.Direction(s));
        Put(to, s, speed); Shift = Vector3.Dot(p - to.Point(s), side); Came = from; Calm = 7f;
    }

    /// <summary>A point on the way, this many metres ahead.</summary>
    public Vector3 Ahead(float metres, float aside = 0f)
    {
        Lane lane = Lane; float s = S + metres; int i = 0;
        while (i < Route.Count && s > End(lane, Route[i]))
        {
            Lane next = Route[i]; if (next == lane.Left || next == lane.Right || next.Row.Reverse != Lane.Row.Reverse) break;
            s = s - End(lane, next) + (At != null && next == At.Joins && (lane == At.Back || lane == At.Out) ? At.Row.At : 0f); lane = next; i++;
        }
        float over = MathF.Max(0f, s - lane.Length); Vector3 d = lane.Direction(MathF.Min(s, lane.Length));
        return lane.Point(MathF.Min(s, lane.Length)) + d * over + Right(d) * (Shift + DodgeNow + aside);
    }
}
