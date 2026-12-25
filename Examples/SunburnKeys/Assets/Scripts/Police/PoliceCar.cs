using System;
using System.Collections.Generic;
using Funke;

/// <summary>Round: drives about like everybody else. Go: on the way there. Chase: right behind the player. Look: drives around in the search area. Stand: the crew is out. Block: across the road. Leave: back to the round, or home.</summary>
public enum Job { Round, Go, Chase, Look, Stand, Block, Leave }

/// <summary>One car of the police or the army with its crew. Near the player it is a real car, elsewhere a point on the roads, so nobody comes out of nowhere. PoliceWheel drives it.</summary>
public sealed class PoliceCar
{
    public readonly UnitData Unit;
    public readonly CarBody Body;
    /// <summary>On its rounds it is a car of the traffic. Nothing: it comes from the station or the base.</summary>
    public readonly TownCar? Town;
    public readonly List<Officer> Crew = new();
    public readonly Eyes Eyes = new();
    public readonly PoliceWheel Wheel;
    public Job Job { get; private set; }
    /// <summary>Is the real car there?</summary>
    public bool Shown { get; set; }
    /// <summary>Seconds in this job.</summary>
    public float Age { get; private set; }
    /// <summary>Where it stands across the road, and in which direction.</summary>
    public (Vector3 At, float Yaw)? Across { get; private set; }
    /// <summary>Lights, and lights with the sound.</summary>
    public bool Lights => Job is not (Job.Round or Job.Leave) && Wanted.Current is { Stars: > 0 };
    public bool Loud => Job is Job.Go or Job.Chase && Wanted.Current is { Stars: > 0 };
    public int Aboard { get { int n = 0; foreach (Officer o in Crew) if (o.Aboard) n++; return n; } }
    public Vector3 Position => Job == Job.Round && Town != null ? Town.Position : Shown ? Body.Position : Across?.At ?? Wheel.Route.Point;
    public Vector3 Forward => Shown ? Body.Forward : Wheel.Route.Way;
    private float m_Shot;

    public PoliceCar(UnitData unit, CarBody body, TownCar? town) { Unit = unit; Body = body; Town = town; Wheel = new PoliceWheel(this); Job = town != null ? Job.Round : Job.Go; Refill(); }
    public void Refill() { foreach (Officer o in Crew) if (!o.Aboard) o.LoseCar(); Crew.RemoveAll(o => !o.Aboard); while (Crew.Count < Unit.Crew) Crew.Add(new Officer(Unit, this)); }
    public void Take(Job job) { if (Job == job) return; Job = job; Age = 0f; Wheel.Fresh(); }
    public void Block(Vector3 at, float yaw) { Across = (at, yaw); Take(Job.Block); }

    // ---- between the traffic and the police
    /// <summary>Leaves the traffic: from now on no lights and no lanes.</summary>
    public void Join()
    {
        if (Job != Job.Round || Town == null || Traffic.Current is not { } traffic) return;
        Shown = Town.Shown; Wheel.Route.Put(Town.Lane, Town.S); traffic.LeaveRoad(Town); Town.State = CarState.Police; Body.SpeedLimit = float.MaxValue; Body.Blink = 0; Take(Job.Go);
    }
    /// <summary>Back among the others, once it is on a lane in the right direction.</summary>
    private void Rejoin()
    {
        if (Town == null) return; Lane? l = Wheel.Route.Lane; float at = Wheel.Route.S;
        if (Shown && (l is not { Kind: LaneKind.Road } || l.Near(Body.Position, out float away) is var s && (away > 1.3f || s > l.Length - 14f) || Vector3.Dot(l.Direction(at), Body.Forward) < 0.9f)) return;
        if (l is not { Kind: LaneKind.Road } || at > l.Length - 14f) { if (PoliceRoute.Nearest(Position, null, out at, out _) is not { } any) return; l = any; at = MathF.Min(at, l.Length - 14f); }
        Refill(); Town.Put(l, at, MathF.Max(0f, Body.ForwardSpeed)); Town.Shown = Shown; Town.Aboard = true; Town.State = CarState.Driving; Body.Driven = true; Take(Job.Round);
    }

    public void Step(float dt)
    {
        if (Wanted.Current is not { Rules: { } rules } w || Player.Current is not { } p || Dispatch.Current is not { } dispatch) return;
        Age += dt; m_Shot -= dt; if (p.Car == Body || Town is { State: CarState.Lost }) { dispatch.Abandon(this); return; }
        if (Job == Job.Round) { if (Town is not { State: CarState.Driving } t) { Eyes.Close(); return; } Shown = t.Shown; }
        if (Shown && Aboard > 0) Eyes.Step(dt, Position, Forward, rules.CarSees, Job is Job.Stand or Job.Block); else Eyes.Close();
        if (Job == Job.Round) { if (w.State == Alert.Seen && (Eyes.Sees || CarEyes.Flat(Position, w.Last) < 40f)) Join(); return; }
        if (Shown && Body.Damage is { Wrecked: true } or { Burns: true }) { Bail(); return; }
        if (Shown) Body.Driven = Aboard > 0; Body.Siren = Shown && Lights;
        if (Shown && Aboard == 0 && Job is not (Job.Stand or Job.Block)) Take(Job.Stand);
        if (w.Stars == 0 && Job is not (Job.Leave or Job.Stand)) Take(Shown && Aboard < Crew.Count ? Job.Stand : Job.Leave);
        switch (Job)
        {
            case Job.Stand: Stand(w, p); break;
            case Job.Block: Hold(); if (Shown && Aboard > 0 && Age > 0.3f) Posts(); if (w.State != Alert.Seen && Age > 25f || Past(p)) Take(Job.Stand); break;
            case Job.Leave: if (w.Stars > 0) { Take(Job.Go); break; } Wheel.Follow(dispatch.Home(this), Unit.Calm + 4f, dt); Rejoin(); break;
            case Job.Look: if (w.State == Alert.Seen) Take(Job.Go); else Wheel.Look(w, dt); break;
            default: if (w.State != Alert.Seen && CarEyes.Flat(Position, w.Last) < MathF.Max(w.Radius * 0.7f, 18f)) { Take(Job.Look); break; } Wheel.After(w, p, dt); break;
        }
        Mounted(w, p);
    }
    public void Hold() { CarHands.Hold(Body); Body.SpeedLimit = float.MaxValue; }

    // ---- the crew
    /// <summary>The player has got past the road block.</summary>
    private bool Past(Player p) => Age > 3f && Shown && CarEyes.Flat(Position, p.Position) is > 16f and < 95f && Vector3.Dot(p.Position - Position, p.Car?.Velocity ?? Vector3.Zero) > 60f;
    /// <summary>Behind the car, on the side where the player does not come from.</summary>
    private void Posts()
    {
        Vector3 from = Wanted.Current!.Last, side = TownCar.Right(Body.Forward); if (Vector3.Dot(from - Position, side) > 0f) side = -side; int i = 0;
        foreach (Officer o in Crew) if (o.Aboard) { Vector3 at = Position + side * 2.1f + Body.Forward * (i++ % 2 == 0 ? 1.2f : -1.2f); if (o.GetOut(at, -side)) o.Post = at; }
    }
    public void GetOut(Vector3 toward)
    {
        int i = 0; Vector3 look = toward - Position; look.Y = 0f; look = look.Normalized(); bool any = false;
        foreach (Officer o in Crew.ToArray()) { int side = i % 2 == 0 ? -1 : 1; if (o.Aboard && o.GetOut(Body.Door(side) - Body.Forward * (i / 2 * 1.1f), look)) any = true; i++; }
        if (any) Sfx.Play("DoorOpen", 0.5f, Position); Take(Job.Stand); Hold();
    }
    private void Stand(Wanted w, Player p)
    {
        Hold(); if (Crew.Count == 0) { Dispatch.Current!.Abandon(this); return; }
        float far = CarEyes.Flat(Position, w.Last); bool seen = w.State == Alert.Seen, leave = w.Stars == 0 || seen && Age > 1.5f && (p.Car != null ? far > 17f && p.Car.Velocity.Length() > 4f : far > 42f);
        foreach (Officer o in Crew) if (leave) { o.Returns = true; o.Post = null; } else if (seen) o.Returns = false;
        if (Aboard == Crew.Count && Age > 0.6f) { Across = null; Take(w.Stars == 0 ? Job.Leave : seen ? Job.Go : Job.Look); return; }
        // Whoever is slow has to walk.
        if (leave && Aboard > 0 && Age > 9f && w.Stars > 0) foreach (Officer o in Crew.ToArray()) if (!o.Aboard) { o.LoseCar(); Crew.Remove(o); }
        if (!Shown) foreach (Officer o in Crew.ToArray()) if (!o.Aboard) o.GetIn();
    }
    public void Bail() { Join(); if (Aboard > 0 && Shown) GetOut(Body.Position + new Vector3(3f, 0f, 0f)); Dispatch.Current?.Abandon(this); }
    /// <summary>Somebody opens the door from outside: they come out.</summary>
    public void Robbed(Vector3 by) { Join(); if (Aboard > 0) GetOut(by); }
    /// <summary>A bullet hit the car. Some go through the windows and into the crew.</summary>
    public void Shot(Hurt h)
    {
        if (h.ByPlayer) Crimes.Happen(Crime.ShootPolice, Position, this); if (h.How != Blow.Bullet || !Dice.Chance(0.35f)) return;
        foreach (Officer o in Crew.ToArray()) if (o.Aboard) { float worn = MathF.Min(o.Vest, h.Amount); o.Vest -= worn; o.Health -= h.Amount * 1.3f - worn; if (o.Health <= 0f) { Effects.Wound(h.At, h.Way); o.Die(); if (h.ByPlayer) Crimes.Happen(Crime.KillPolice, Position, o); } break; }
    }
    /// <summary>It ran into the player's car, or the player's car into it.</summary>
    public void Crash(float power)
    {
        if (Job is Job.Go or Job.Chase or Job.Look) { Wheel.Hit(power); return; }
        if (Town != null && Job == Job.Round) { Town.Pause = 1.2f; DriverMood.Honk(Town, true); } if (power > 3f) Crimes.Happen(Crime.Crash, Position, this);
    }
    /// <summary>The weapon on the roof: short bursts.</summary>
    private void Mounted(Wanted w, Player p)
    {
        if (Unit.Mounted is not { } gun || !Shown || Aboard == 0 || m_Shot > 0f || w.Row is not { Fire: not FireRule.Never } || w.State != Alert.Seen || !Eyes.Views || CarEyes.Flat(Position, p.Position) > Unit.Range) return;
        CarTurret? tower = Body.Entity.GetComponent<CarTurret>(); tower?.Aim(p.Position); if (Age % 2.8f > 1.1f || tower is { Ready: false }) { m_Shot = 0.1f; return; } m_Shot = Unit.MountedEvery; Vector3 from = tower?.Muzzle ?? Position + new Vector3(0f, 2.6f, 0f), at = p.Position + new Vector3(0f, 1f, 0f); Shots.Fire(from, (at - from).Normalized(), 1.8f, gun, null, Body, Unit.Unsteady);
    }
}
