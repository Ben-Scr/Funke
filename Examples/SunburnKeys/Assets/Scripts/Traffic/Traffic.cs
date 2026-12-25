using System;
using System.Collections.Generic;
using Funke;
using Random = Funke.Random;

/// <summary>All cars of the town that somebody drives. Each has a home and errands; near the player they are real cars, elsewhere points on the lanes.</summary>
public class Traffic : EntityScript
{
    [ToolTip("Prefabs to choose from.")] public List<Entity> Kinds = new();
    public List<Color> Paints = new();
    [ToolTip("The last cars of Count are patrol cars on their rounds.")] public Entity? Patrol;
    public int Patrols = 4;
    [ToolTip("How many cars there are, and how many of them begin parked. More than there are places to park just drive around.")] public int Count = 56, Parked = 18;
    [ToolTip("Metres. The picture reaches about 60 m from the player.")] public float ShowWithin = 88f, Picture = 62f, HideBeyond = 108f;
    [ToolTip("Half of the length of the longest car that fits into a parking place. Buses and lorries drive on.")] public float Longest = 3.05f;
    [ToolTip("Seconds that a car stays parked.")] public float ShortStay = 5f, LongStay = 24f;
    [ToolTip("Metres. A car that nobody sees any more and is further away than this goes on somewhere nearer, between the edge of the picture and Around.")] public float LeftBehind = 260f, Around = 215f;

    public static Traffic? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public readonly List<TownCar> Cars = new();
    /// <summary>For tests.</summary>
    public int Trips, Rescued;
    public bool Ready => Cars.Count >= Count || RoadMap.Current == null;
    /// <summary>Before the game begins, cars may also appear in the picture.</summary>
    public bool Began { get; set; }
    private readonly Dictionary<CarBody, TownCar> m_Of = new();
    private readonly Dictionary<TownCar, (float Left, Spot? Home)> m_Stay = new();
    private readonly Random m_Random = new(4711u);

    public override void OnAwake() { Current = this; if (Pad.Phone) { Count = 34; Parked = 12; Patrols = 3; } Alarm.Raised += Hear; }
    public override void OnDestroy() { Alarm.Raised -= Hear; if (Current == this) Current = null; }
    /// <summary>Drivers who hear shots get away from there.</summary>
    private void Hear(Fright what, Vector3 at, float within) { if (what == Fright.Shot) foreach (TownCar c in Cars) if (c.Shown && c.State == CarState.Driving && CarEyes.Flat(c.Position, at) < within * 0.7f) { c.Rush = 8f; c.Pause = 0f; } }
    public TownCar? Of(CarBody b) => m_Of.TryGetValue(b, out TownCar? c) ? c : null;

    public override void OnUpdate()
    {
        if (RoadMap.Current is not { } map || CameraFollow.Current is not { } view) return;
        if (!Ready) { Make(map); return; }
        float dt = MathF.Min(Time.DeltaTime, 0.1f); if (dt <= 0f) return;
        foreach (TownCar c in Cars) { Step(c, map, dt); Appear(c, view.At); }
    }
    private void Make(RoadMap map)
    {
        int i = Cars.Count; bool police = Patrol != null && i >= Count - Patrols; Entity e = Entity.Instantiate3D(police ? Patrol! : Kinds[i % Kinds.Count], new Vector3(0f, -60f - i * 4f, 0f)); if (e.GetComponent<CarBody>() is not { } body) { Count = 0; return; }
        if (!police && body.Data is not { OwnColor: true } && e.GetComponent<CarLook>() is { Body: { } paint } && Paints.Count > 0) paint.Color = Paints[m_Random.NextInt(0, Paints.Count)];
        TownCar c = new(i, body, 0.86f + m_Random.NextFloat() * 0.26f) { Police = police }; if (police) Dispatch.Current?.Enlist(c); body.Hit += (_, hit, power) => DriverMood.Crash(c, hit, power); if (body.Damage is { } damage) { damage.Shot += h => DriverMood.Shot(c, h); damage.BurningBegan += () => Drivers.Bail(c); } Cars.Add(c); m_Of[body] = c; e.IsEnabled = false;
        Spot? home = police || c.Half > Longest ? null : Array.Find(map.Spots, s => s.Taken == null && s.Row.Place.StartsWith("Home")); m_Stay[c] = (0f, home);
        if (i < Parked && c.Half <= Longest && (home ?? Free(map, null)) is { } spot) { Park(c, spot); m_Stay[c] = (m_Random.NextFloat() * 30f, home); return; }
        Bring(c, map, 0f);
    }
    /// <summary>Sets a car down on some road around the player, not nearer than this. False when there was no room.</summary>
    private bool Bring(TownCar c, RoadMap map, float least)
    {
        Vector3 view = CameraFollow.Current?.At ?? Vector3.Zero;
        for (int k = 0; k < 240; k++)
        {
            if (map.Lanes[m_Random.NextInt(0, map.Lanes.Length)] is not { Kind: LaneKind.Road, Length: > 36f } l) continue;
            float at = m_Random.NextFloat() * (l.Length - 30f) + 5f, d = CarEyes.Flat(l.Point(at), view); if (d < least || d > Around && k < 200 || !l.Cars.TrueForAll(o => MathF.Abs(o.S - at) > (k < 160 ? 34f : 16f))) continue;
            LeaveRoad(c); c.Put(l, at, l.Row.Limit * 0.6f); c.State = CarState.Driving; c.Aboard = true; c.Called = false; c.Blink = 0; c.Driver?.Vanish(); return true;
        }
        return false;
    }
    private Spot? Free(RoadMap map, Spot? not, Vector3? near = null)
    {
        int n = 0; Spot? best = null; foreach (Spot s in map.Spots) if (s.Taken == null && (not == null || s.Row.Place != not.Row.Place) && !s.Row.Place.StartsWith("Home") && (near == null || CarEyes.Flat(s.Lane.Point(s.Row.S), near.Value) < 330f) && m_Random.NextInt(0, ++n) == 0) best = s;
        return best;
    }

    private void Step(TownCar c, RoadMap map, float dt)
    {
        if (!c.Shown && c.State is CarState.Driving or CarState.Parked && c.Id % 8 == Time.FrameCount % 8 && !c.Shown && CameraFollow.Current is { } from && CarEyes.Flat(c.Position, from.At) > (from.Fresh ? Around : LeftBehind) && Bring(c, map, from.Fresh ? 0f : HideBeyond * CameraFollow.Wide)) return;
        if (c.State == CarState.Parked)
        {
            (float left, Spot? home) = m_Stay[c]; m_Stay[c] = (left - dt, home); if (left > 0f || c.At == null || !Drivers.Fetch(c)) return;
            if (!map.Claim(c.At.Row.Lot, c)) { m_Stay[c] = (2f, home); return; }
            Lane first = c.At.Joins; if (!Plan(c, map, first, c.At.Row.At)) { map.Release(c.At.Row.Lot, c); m_Stay[c] = (5f, home); return; }
            c.Route.Insert(0, first); if (c.At.Out != null) c.Route.Insert(0, c.At.Out);
            c.State = CarState.Driving; c.Put(c.At.Back, 0f); if (c.Shown) Wake(c, true); return;
        }
        if (c.State == CarState.Upset && c.Shown) { DriverMood.Upset(c, dt); return; }
        if (c.State == CarState.Upset) { c.Driver?.Vanish(); c.Aboard = true; c.State = CarState.Driving; }
        if (c.State == CarState.Chase) { if (c.Shown) CarChase.Step(c, dt); return; }
        if (c.State != CarState.Driving) return;
        if (c.Why == "change" && c.Stood > 5f) { c.Stood = 0f; Miss(c); c.Route.Clear(); }        // nobody lets it in: straight on, and another way
        if (c.Route.Count == 0 && c.Goal == null) Plan(c, map, c.Lane, c.S);
        c.Drive(dt);
        if (c.Goal != null && c.Lane == c.Goal.Enter && c.S > c.Lane.Length - 0.3f && c.Speed < 0.5f) { Trips++; Park(c, c.Goal); }
        else if (!c.Shown && c.Stood > 45f && c.Why != "light") { Rescued++; Log.Info($"[Traffic] {c.Id} was stuck on {c.Lane.Row.Name} because of {c.Why}"); Home(c, map); }
    }
    /// <summary>Home, or some other place that is free. When there is none, the car goes for a drive and asks again on the last road of its way.</summary>
    private bool Plan(TownCar c, RoadMap map, Lane from, float at)
    {
        Spot? home = m_Stay[c].Home, to = c.Police || c.Half > Longest ? null : home != null && c.At != home && home.Taken == null && CarEyes.Flat(home.Lane.Point(home.Row.S), c.Position) < 300f && m_Random.NextFloat() < 0.5f ? home : m_Random.NextFloat() < 0.7f ? Free(map, c.At, c.Position) : null;
        if (to != null && c.Go(from, at, to.Lane, to.Row.S, to)) { to.Taken = c; return true; }
        // More often than not through the streets where the player is.
        Vector3 view = CameraFollow.Current?.At ?? Vector3.Zero; Lane? best = null; float near = float.MaxValue; int looks = m_Random.NextFloat() < 0.6f ? 5 : 1;
        for (int i = 0, k = 0; i < 40 && k < looks; i++) if (map.Lanes[m_Random.NextInt(0, map.Lanes.Length)] is { Kind: LaneKind.Road, Length: > 70f } any && any != from) { k++; float d = CarEyes.Flat(any.Point(any.Length * 0.5f), view); if (d < near) { near = d; best = any; } }
        return best != null && c.Go(from, at, best, best.Length * 0.6f, null);
    }
    /// <summary>The car is on the road; the car park is free for the next one.</summary>
    public void Joined(TownCar c) { if (c.At == null) return; c.At.Taken = null; RoadMap.Current?.Release(c.At.Row.Lot, c); }

    private void Park(TownCar c, Spot at)
    {
        c.Leave(); c.Route.Clear(); c.At = at; c.Goal = null; at.Taken = c; c.State = CarState.Parked; c.Put(at.Enter, at.Enter.Length); at.Enter.Cars.Remove(c); c.Blink = 0; RoadMap.Current?.Release(at.Row.Lot, c);
        m_Stay[c] = (ShortStay + m_Random.NextFloat() * (LongStay - ShortStay) + (c.Shown ? 14f : 0f), m_Stay[c].Home); if (c.Shown) Wake(c, false); Drivers.Arrive(c);
    }
    /// <summary>Puts a car that is out of sight and stuck, or was left somewhere, back into the town.</summary>
    public void Home(TownCar c, RoadMap map)
    {
        if (c.At != null) { if (c.At.Taken == c) c.At.Taken = null; map.Release(c.At.Row.Lot, c); }
        if (c.Goal != null) { if (c.Goal.Taken == c) c.Goal.Taken = null; map.Release(c.Goal.Row.Lot, c); }
        if (!Bring(c, map, HideBeyond * CameraFollow.Wide) && c.Half <= Longest && Free(map, null) is { } s) Park(c, s);
    }

    /// <summary>The car does not belong to the traffic any more: stolen, or left by its driver. It comes back as another one when nobody sees it.</summary>
    public void Leave(TownCar c)
    {
        if (c.State == CarState.Lost || RoadMap.Current == null) return;
        CarChase.Forget(c); LeaveRoad(c); c.State = CarState.Lost; Drivers.Lose(c); c.Body.SpeedLimit = float.MaxValue; c.Body.Blink = 0;
    }

    /// <summary>It cannot get to its parking place, because it could not change lanes in time: it looks for another one.</summary>
    public void Miss(TownCar c) { if (c.Goal is not { } g) return; if (g.Taken == c) g.Taken = null; RoadMap.Current?.Release(g.Row.Lot, c); c.Goal = null; c.Route.Clear(); }
    /// <summary>Gives back its lane, its parking place and where it was going.</summary>
    public void LeaveRoad(TownCar c)
    {
        if (RoadMap.Current is not { } map) return;
        if (c.At != null) { if (c.At.Taken == c) c.At.Taken = null; map.Release(c.At.Row.Lot, c); }
        if (c.Goal != null) { if (c.Goal.Taken == c) c.Goal.Taken = null; map.Release(c.Goal.Row.Lot, c); }
        c.Leave(); c.Route.Clear(); c.At = c.Goal = null;
    }

    private void Appear(TownCar c, Vector3 view)
    {
        if (c.State == CarState.Police) return;                   // Dispatch looks after it
        if (c.State == CarState.Chase) { if (CarEyes.Flat(c.Body.Position, view) > HideBeyond * CameraFollow.Wide) Leave(c); return; }
        if (c.State == CarState.Lost)
        {
            if (c.Body.Guided || Player.Current is { } p && (p.Car == c.Body || p.Last == c.Body) || CarEyes.Flat(c.Body.Position, view) < HideBeyond * CameraFollow.Wide + 30f) return;
            c.Shown = false; c.Body.Driven = false; c.Body.Entity.IsEnabled = false; c.Body.Damage?.Repair(); c.Anger = 0f; c.DriverHealth = 60f; if (RoadMap.Current is { } roads) Home(c, roads); return;
        }
        float d = CarEyes.Flat(c.Position, view);
        if (c.Shown) { if (d > HideBeyond * CameraFollow.Wide) { c.Shown = false; c.Body.Damage?.Repair(); c.Body.Driven = false; c.Body.Entity.IsEnabled = false; } return; }
        if (d > ShowWithin * CameraFollow.Wide || TownLoader.Current?.Covers(c.Position) != true) return;
        if (Began && CameraFollow.Current is not { Fresh: true } && d < Picture * CameraFollow.Wide && c.State != CarState.Parked) { if (RoadMap.Current is { } map) Home(c, map); return; }
        foreach (CarBody b in CarBody.All) if (b != c.Body && b.Entity.IsEnabled && b.Level(c.Position) && CarEyes.Flat(b.Position, c.Position) < c.Half + (b.Data?.Half ?? 2.45f) + 0.3f) return;
        Vector3 at = c.Position, f = c.State == CarState.Parked ? c.At!.Enter.Direction(c.At.Enter.Length) : c.Lane.Direction(c.S) * (c.Lane.Row.Reverse ? -1f : 1f); float speed = c.Speed * (c.Lane.Row.Reverse ? -1f : 1f);
        c.Body.Entity.IsEnabled = true; c.Body.Place(at + new Vector3(0f, 0.05f, 0f), MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg, speed); c.Shown = true; Wake(c, c.State == CarState.Driving);
    }
    private static void Wake(TownCar c, bool drives) { CarBody b = c.Body; b.Driven = drives; b.Blink = 0; b.SpeedLimit = float.MaxValue; if (c.Doors != null) c.Doors.Locked = !drives; CarHands.Hold(b); if (drives) b.Handbrake = false; }
}
