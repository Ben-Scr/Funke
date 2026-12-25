using System;
using System.Collections.Generic;
using Funke;

/// <summary>Sends the cars: patrols from the traffic near by first, then cars from the station and the base. Keeps them ready, puts them on the road out of sight and takes them back.</summary>
public class Dispatch : EntityScript
{
    [ToolTip("In the order of the columns in a star: patrol cars, SWAT vans, army trucks, armoured vehicles.")] public List<UnitData> Units = new();
    [ToolTip("Metres. The picture reaches about 60 m from the player.")] public float ShowWithin = 88f, Picture = 64f, HideBeyond = 112f;
    [ToolTip("Metres from the player at which a car is set on the road.")] public float SendFrom = 98f, SendTo = 185f;
    [ToolTip("Patrols further away than this on their rounds are not called.")] public float CallsWithin = 125f;
    [ToolTip("A car out of sight that is further from the last known place than this comes along a shorter way.")] public float Detour = 190f;
    [ToolTip("Names of the places in TownData that they come from.")] public string Station = "POLICE", Base = "BASE";
    public static Dispatch? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    /// <summary>All cars on duty, also those on their rounds.</summary>
    public readonly List<PoliceCar> Cars = new();
    private readonly Dictionary<CarBody, PoliceCar> m_Of = new();
    private readonly List<(UnitData Unit, CarBody Body)> m_Ready = new(), m_Left = new();
    private int m_Made;
    private float m_Wait, m_Room, m_Shorter;
    private int Total { get { int n = 0; foreach (UnitData u in Units) n += u.Ready; return n; } }
    public bool Ready => m_Made >= Total;
    public PoliceCar? Of(CarBody car) => m_Of.TryGetValue(car, out PoliceCar? c) ? c : null;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }

    // ---- what they notice
    private static bool Sees(Eyes _, Vector3 from, Vector3 facing, Vector3 at, float range) { Vector3 to = at - from; to.Y = 0f; float d = to.Length(); return d < range && (d < 6f || Vector3.Dot(to / d, facing) > 0.42f) && !Steer.Blocked(from, at); }
    /// <summary>Does any of them look at this place right now?</summary>
    public bool Sees(Vector3 at)
    {
        if (Wanted.Current is not { Rules: { } rules }) return false;
        foreach (PoliceCar c in Cars) if (c.Shown && c.Aboard > 0 && Sees(c.Eyes, c.Position, c.Forward, at, rules.CarSees)) return true;
        foreach (Citizen o in TownPeople.Current?.All ?? new()) if (o is { Officer: not null, Body: not null } && o.Doing is not (Doing.Dead or Doing.Down) && Sees(o.Officer.Eyes, o.Position, o.Facing, at, rules.FootSees)) return true;
        return false;
    }
    /// <summary>Is any of them so near that they hear a shot?</summary>
    public bool Near(Vector3 at, float within)
    {
        foreach (PoliceCar c in Cars) if (c.Shown && c.Aboard > 0 && CarEyes.Flat(c.Position, at) < within) return true;
        foreach (Citizen o in TownPeople.Current?.All ?? new()) if (o is { Officer: not null, Body: not null } && o.Doing != Doing.Dead && CarEyes.Flat(o.Position, at) < within) return true;
        return false;
    }

    // ---- the cars
    /// <summary>A patrol car that drives its rounds among the traffic.</summary>
    public void Enlist(TownCar town) { if (Units.Count == 0) return; PoliceCar c = new(Units[0], town.Body, town); Cars.Add(c); m_Of[town.Body] = c; }
    private void Prepare()
    {
        int n = m_Made++; foreach (UnitData u in Units) { if (n >= u.Ready) { n -= u.Ready; continue; } if (u.Car != null && Entity.Instantiate3D(u.Car, new Vector3(40f, -60f - m_Made * 5f, 0f)).GetComponent<CarBody>() is { } body) { body.Hit += (b, hit, power) => { if (Player.Current?.Car is { } his && hit.Other.GetComponent<CarBody>() == his) Of(b)?.Crash(power); }; if (body.Damage is { } damage) damage.Shot += h => Of(body)?.Shot(h); body.Entity.IsEnabled = false; m_Ready.Add((u, body)); } return; }
    }
    /// <summary>A car from the station or the base, not on the road yet.</summary>
    public PoliceCar? Borrow(UnitData unit) { int i = m_Ready.FindIndex(r => r.Unit == unit); if (i < 0) return null; PoliceCar c = new(unit, m_Ready[i].Body, null); m_Ready.RemoveAt(i); Cars.Add(c); m_Of[c.Body] = c; return c; }
    /// <summary>The crew is gone or the car is done for: it stays where it is until nobody sees it.</summary>
    public void Abandon(PoliceCar c)
    {
        foreach (Officer o in c.Crew.ToArray()) o.LoseCar(); c.Crew.Clear(); c.Eyes.Close(); c.Body.Siren = false; if (Player.Current?.Car != c.Body) { CarHands.Hold(c.Body); c.Body.Driven = false; }
        if (c.Town is { } town) { if (town.State != CarState.Lost) Traffic.Current?.Leave(town); c.Refill(); c.Shown = false; c.Take(Job.Round); return; }
        Cars.Remove(c); m_Of.Remove(c.Body); m_Left.Add((c.Unit, c.Body));
    }
    private void Release(PoliceCar c) { foreach (Officer o in c.Crew.ToArray()) if (!o.Aboard) o.GetIn(); Cars.Remove(c); m_Of.Remove(c.Body); Rest(c.Unit, c.Body); }
    private void Rest(UnitData unit, CarBody body) { body.Siren = false; body.Driven = false; body.Damage?.Repair(); body.Entity.IsEnabled = false; m_Ready.Add((unit, body)); }
    public Vector3 Home(PoliceCar c) { string name = Units.IndexOf(c.Unit) > 1 ? Base : Station; return TownLoader.Current?.Town?.Landmarks.Find(l => l.Name == name) is { } at ? new Vector3(at.X, 0f, at.Z) : c.Position; }

    public override void OnUpdate()
    {
        if (!Ready) { Prepare(); return; }
        float dt = MathF.Min(Time.DeltaTime, 0.1f); if (dt <= 0f || Wanted.Current is not { } w || CameraFollow.Current is not { } view) return;
        for (int i = Cars.Count - 1; i >= 0; i--) { PoliceCar c = Cars[i]; c.Step(dt); if (c.Job != Job.Round && i < Cars.Count && Cars[i] == c) Appear(c, view, w); }
        for (int i = m_Left.Count - 1; i >= 0; i--) { (UnitData unit, CarBody body) = m_Left[i]; if (CarEyes.Flat(body.Position, view.At) < HideBeyond * CameraFollow.Wide + 20f || Player.Current is { } p && (p.Car == body || p.Last == body && CarEyes.Flat(body.Position, view.At) < 400f)) continue; m_Left.RemoveAt(i); Rest(unit, body); }
        if ((m_Room -= dt) <= 0f) { m_Room = 0.25f; MakeRoom(); }
        if (w.Stars == 0) m_Wait = 0f; else if ((m_Wait -= dt) <= 0f) { m_Wait = 0.5f; Send(w); }
        if ((m_Shorter -= dt) <= 0f) { m_Shorter = 0.7f; foreach (PoliceCar c in Cars) if (!c.Shown && c.Job is (Job.Go or Job.Look) && c.Age > 1.5f && (CarEyes.Flat(c.Position, w.Last) > MathF.Max(Detour, w.Radius * 2f) || c.Job == Job.Go && c.Wheel.Route.Left > Detour * 1.3f)) { Set(c, w); break; } }
    }

    /// <summary>As many of each kind as the stars ask for, one after the other.</summary>
    private void Send(Wanted w)
    {
        if (w.Row is not { } row) return; int[] want = { row.Patrols, row.Vans, row.Trucks, row.Armour };
        for (int k = 0; k < Units.Count && k < want.Length; k++)
        {
            int have = 0; foreach (PoliceCar c in Cars) if (c.Unit == Units[k] && c.Job is not (Job.Round or Job.Block) && c.Crew.Count > 0) have++; if (have >= want[k]) continue;
            PoliceCar? near = null; float best = CallsWithin; foreach (PoliceCar c in Cars) if (c.Unit == Units[k] && c.Job == Job.Round && c.Town is { State: CarState.Driving } && CarEyes.Flat(c.Position, w.Last) is var d && d < best) { best = d; near = c; }
            if (near != null) near.Join(); else if (Borrow(Units[k]) is { } fresh) { if (!Set(fresh, w)) { Release(fresh); continue; } } else continue;
            if (have == 0 && k > 0) Radio.Help(Units[k].Title.ToUpperInvariant()); m_Wait = row.Every; return;
        }
    }
    /// <summary>Puts a car on a road outside of the picture, better in front of the player than behind them.</summary>
    private bool Set(PoliceCar c, Wanted w)
    {
        if (RoadMap.Current is not { } map || CameraFollow.Current is not { } view) return false; Lane? best = null; float at = 0f, good = float.MaxValue; Vector3 going = w.Going.Length() > 5f ? w.Going.Normalized() : Vector3.Zero;
        for (int k = 0; k < 400; k++)
        {
            Lane l = map.Lanes[(int)(Dice.Roll() * (map.Lanes.Length - 1))]; if (l is not { Kind: LaneKind.Road, Length: > 30f }) continue; float s = 8f + Dice.Roll() * (l.Length - 22f); Vector3 p = l.Point(s), to = p - view.At; to.Y = 0f; float d = to.Length(); if (d < SendFrom * CameraFollow.Wide) continue;
            float cost = MathF.Max(0f, d - SendTo) * 2f + d * 0.3f - Vector3.Dot(to / d, going) * 45f + Vector3.Dot(l.Direction(s), to / d) * 25f + Dice.Roll() * 30f; if (cost >= good) continue;
            bool free = true; foreach (PoliceCar o in Cars) if (o != c && CarEyes.Flat(o.Position, p) < 14f) free = false; if (free) { good = cost; best = l; at = s; }
        }
        if (best == null) return false; c.Wheel.Route.Put(best, at); c.Shown = false; c.Take(Job.Go); return true;
    }
    private void Appear(PoliceCar c, CameraFollow view, Wanted w)
    {
        float d = CarEyes.Flat(c.Position, view.At); CarBody body = c.Body;
        if (c.Shown)
        {
            if (d < HideBeyond * CameraFollow.Wide && !(c.Wheel.Lost && d > Picture * CameraFollow.Wide)) return; c.Shown = false; foreach (Officer o in c.Crew.ToArray()) if (!o.Aboard) o.GetIn(); body.Siren = false; body.Damage?.Repair(); body.Driven = false; Vector3 at = body.Position; body.Entity.IsEnabled = false;
            if (c.Job == Job.Block) { Release(c); return; } if (PoliceRoute.Nearest(at, null, out float s, out _) is { } l) c.Wheel.Route.Put(l, s); if (c.Job == Job.Stand) c.Take(w.Stars > 0 ? Job.Go : Job.Leave); return;
        }
        if (c.Job == Job.Leave && c.Town == null) { Release(c); return; }
        if (d > ShowWithin * CameraFollow.Wide || TownLoader.Current?.Covers(c.Position) != true) { c.Wheel.Waits = false; return; }
        if (d < Picture * CameraFollow.Wide && !view.Fresh) { if (c.Job == Job.Block) Release(c); else if (!Set(c, w)) c.Wheel.Waits = true; return; }
        Vector3 p = c.Position; foreach (CarBody b in CarBody.All) if (b != body && b.Entity.IsEnabled && b.Level(p) && CarEyes.Flat(b.Position, p) < (c.Job == Job.Block && Of(b)?.Job == Job.Block ? 2f : 5.6f)) { c.Wheel.Waits = d < Picture * CameraFollow.Wide + 6f; return; }
        Vector3 f = c.Forward; float yaw = c.Across?.Yaw ?? MathF.Atan2(-f.X, -f.Z) * Mathf.Rad2Deg; c.Wheel.Waits = false; body.Entity.IsEnabled = true; body.Damage?.Repair(); body.Place(p + new Vector3(0f, 0.05f, 0f), yaw, c.Job == Job.Block ? 0f : 9f); body.SpeedLimit = float.MaxValue; body.Blink = 0; body.Driven = true; if (body.Entity.GetComponent<CarDoors>() is { } doors) doors.Locked = false; c.Shown = true;
    }
    /// <summary>Cars of the town let a siren pass: to the side and slow.</summary>
    private void MakeRoom()
    {
        foreach (PoliceCar c in Cars) if (c.Shown && c.Loud) foreach (TownCar t in Traffic.Current?.Cars ?? new()) if (t.Shown && t.State == CarState.Driving && t.Body != c.Body && t.Position - c.Position is var to && Vector3.Dot(to, c.Forward) is > 3f and < 34f && MathF.Abs(Vector3.Dot(to, TownCar.Right(c.Forward))) < 5f && t.Lane.Kind == LaneKind.Road) { t.Dodge = 1.7f; if (t.Pause < 0.4f && MathF.Abs(t.DodgeNow) > 1.2f) t.Pause = 0.8f; }
    }
}
