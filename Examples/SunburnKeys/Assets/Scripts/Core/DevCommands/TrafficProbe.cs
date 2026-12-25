using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Funke;
using Funke.Physics;

/// <summary>Tests: watches the traffic and says what went wrong.</summary>
public class TrafficProbe : EntityScript
{
    private int m_Hits, m_Red, m_Off; private float m_Longest; private string m_Where = ""; private readonly Dictionary<TownCar, Lane> m_Last = new(); private readonly Dictionary<string, float> m_Why = new(); private readonly HashSet<TownCar> m_Watched = new(); private float m_Driving, m_Time, m_Speed;

    public override void OnUpdate()
    {
        if (Traffic.Current is not { Ready: true } town) return;
        float dt = Time.DeltaTime; m_Time += dt;
        foreach (TownCar c in town.Cars)
        {
            if (m_Watched.Add(c)) c.Body.Hit += Crash;
            if (c.State != CarState.Driving) continue;
            m_Driving += dt; m_Speed += c.Speed * dt; if (c.Speed < 0.4f) m_Why[c.Why] = m_Why.GetValueOrDefault(c.Why) + dt;
            if (c.Stood > m_Longest) { m_Longest = c.Stood; m_Where = $"{c.Lane.Row.Name} {c.Why} {(c.Shown ? "seen" : "far")}"; }
            if (c.Stood > 18f && c.Stood - dt <= 18f && c.Why is "person" or "thing" && c.Shown) Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] {c.Id} waits at {c.Position.X:0.0},{c.Position.Z:0.0} on {c.Lane.Row.Name} for: {string.Join("; ", (TownPeople.Current?.All ?? new()).Where(p => p.Body != null && CarEyes.Flat(p.Position, c.Position) < 9f).Select(p => $"{p.Doing} {p.Act} {p.Position.X:0.0},{p.Position.Z:0.0}"))}"));
            if (c.Shown && c.Away > 3.2f) { m_Off++; if (m_Off < 6) Log.Info($"[Test] {c.Id} is {c.Away:0.0} m off {c.Lane.Row.Name} at {c.S:0.0} of {c.Lane.Length:0.0}, {c.Speed:0.0} m/s"); }
            if (m_Last.TryGetValue(c, out Lane? was) && was != c.Lane && c.Lane.Row.Rule == LaneRule.Light && Signals.Current!.State(c.Lane.Row.Junction, c.Lane.Row.Group) == Lamp.Red) m_Red++;
            m_Last[c] = c.Lane;
        }
    }
    private void Crash(CarBody car, Collision3D hit, float power) { m_Hits++; if (m_Hits < 12) Log.Info($"[Test] {car.Entity.Name} {Traffic.Current?.Of(car)?.Id} on {Traffic.Current?.Of(car)?.Lane.Row.Name} hit {hit.Other.Name} {(hit.Other.GetComponent<CarBody>() is { } o ? Traffic.Current?.Of(o)?.Id + " on " + Traffic.Current?.Of(o)?.Lane.Row.Name + " " + Traffic.Current?.Of(o)?.State : "")} with {power:0.0} at {car.Position.X:0},{car.Position.Z:0}"); }

    [DevCommand("traffic.probe")] public static void Watch() => Entity.Create("Traffic probe").AddComponent<TrafficProbe>();
    [DevCommand("traffic.tell")] public static void Tell()
    {
        if (Traffic.Current is not { } t) return;
        if (Entity.FindByName("Traffic probe")?.GetComponent<TrafficProbe>() is not { } p) return;
        Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] {p.m_Time:0} s: {t.Trips} trips, {p.m_Driving / p.m_Time:0.0} of {t.Cars.Count} on the way at {p.m_Speed / p.m_Driving:0.0} m/s, {t.Cars.Count(c => c.Shown)} seen, {t.Rescued} rescued, {p.m_Hits} hits, {p.m_Red} over red, {p.m_Off} frames off the lane, longest stop {p.m_Longest:0} s ({p.m_Where}); standing for {string.Join(", ", p.m_Why.OrderByDescending(w => w.Value).Take(8).Select(w => $"{(w.Key == "" ? "nothing" : w.Key)} {w.Value / p.m_Driving * 100f:0}%"))}"));
    }
    [DevCommand("traffic.list")] public static void List() { foreach (TownCar c in Traffic.Current?.Cars ?? new()) Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] {c.Id} {c.State} {(c.Shown ? "seen" : "far")} {c.Lane.Row.Name} {c.S:0}/{c.Lane.Length:0} v={c.Speed:0.0} a={c.Accel:0.0} {c.Why} for {c.Stood:0} s, then {(c.Route.Count > 0 ? $"{c.Route[0].Row.Name} {(c.Route[0].Row.Rule == LaneRule.Light ? Signals.Current?.State(c.Route[0].Row.Junction, c.Route[0].Row.Group) : null)} room {CarTraffic.Room(c, c.Route[0])} clear {CarTraffic.Clear(c, c.Route[0], 1f)}" : "")} -> {c.Goal?.Row.Place}")); }
    /// <summary>For the car that has been waiting longest at a light: its lamp, and who is in its way.</summary>
    [DevCommand("traffic.why")] public static void Why()
    {
        if (Traffic.Current?.Cars.Where(c => c.State == CarState.Driving && c.Route.Count > 0 && c.Route[0].Row.Rule == LaneRule.Light && c.Exit < 6f).MaxBy(c => c.Stood) is not { } c) return; Lane t = c.Route[0];
        Log.Info(string.Create(CultureInfo.InvariantCulture, $"[Test] {c.Id} {c.Stood:0} s on {c.Lane.Row.Name}, turn {t.Row.Name} group {t.Row.Group} {Signals.Current?.State(t.Row.Junction, t.Row.Group)} exit {c.Exit:0.0} booked {t.Booked.Contains(c)} room {CarTraffic.Room(c, t)}: {string.Join("; ", t.Crossings.Where(x => x.How != Clash.SameStart && (x.Other.Booked.Count > 0 || x.Other.Cars.Count > 0)).Select(x => $"{x.Other.Row.Name} g{x.Other.Row.Group} booked {string.Join(",", x.Other.Booked.Select(o => $"{o.Id}({o.Lane.Row.Name} {o.Exit:0} {o.Speed:0.0} {o.Why})"))} on {string.Join(",", x.Other.Cars.Select(o => $"{o.Id}({o.S:0} {o.Speed:0.0} {o.Why})"))}"))}"));
    }
}
