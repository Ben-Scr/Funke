using System;
using Funke;

/// <summary>How a driver reads the road: curves, the car in front, lights, signs, zebra crossings and who goes first. Returns how much to speed up or brake, in m/s².</summary>
public static class CarRules
{
    private const float Push = 3f, Brake = 3.4f, Hard = 7.5f, Headway = 1.05f, Space = 2.2f, Swing = 3f;       // Swing: more room behind something that stands, to get around it

    public static float Think(TownCar c)
    {
        float v = c.Speed, reach = v * v / (2f * Brake) + v * 1.2f + 12f, most = 99f, gap = 999f, lead = 0f, offset = -c.S; string why = ""; Lane lane = c.Lane; int blink = 0;
        void Stop(float d, string reason) { float m = MathF.Sqrt(2f * Brake * MathF.Max(0f, d)); if (m < most) { most = m; why = reason; } }
        for (int i = 0; ; i++)
        {
            Lane? next = i < c.Route.Count ? c.Route[i] : null; float end = c.End(lane, next), start = i == 0 ? c.S : lane == c.At?.Joins && i > 0 && (c.Lane == c.At.Back || c.Lane == c.At.Out) ? c.At.Row.At : 0f;
            most = MathF.Min(most, lane.Cap(start, MathF.Min(end, reach - offset), offset + start, Brake) * (lane.Kind == LaneKind.Park ? 1f : c.Haste));
            CarTraffic.Leaders(c, lane, offset, i == 0, ref gap, ref lead);
            foreach ((Zebra z, float at) in lane.Zebras) if (offset + at - c.Half - 2f is var d && d > -0.6f && at < end && at > start && d > v * v / (2f * Hard) - 0.5f && z.Stops(lane)) Stop(d, "zebra");
            if (lane.Hold > 0f && next?.Kind == LaneKind.Road && i == 0 && c.S < lane.Hold + 0.6f && !CarTraffic.GapAt(next, c.At!.Row.At, c)) Stop(lane.Hold - c.S, "gap");
            offset += end; if (next == null || next.Row.Reverse != lane.Row.Reverse) { Stop(offset * 0.5f, "end"); if (offset < 0.25f) most = MathF.Max(most, 0.35f); break; }
            if (i == 0 || blink == 0 && offset < 34f) blink = Turns(lane, next, offset);
            if (offset > reach) break;
            if (next == lane.Left || next == lane.Right) { Stop(offset - 18f, "change"); break; }
            if (next.Kind == LaneKind.Turn && !May(c, next, offset - c.Half, i == 0)) { Stop(offset - c.Half - 0.6f, next.Row.Rule == LaneRule.Light ? "light" : "sign"); break; }
            if (next.Kind == LaneKind.Park && lane.Kind == LaneKind.Road && !RoadMap.Current!.Claim(next.Row.Lot, c)) { Stop(offset - 2f, "lot"); break; }
            if (lane.Hold > 0f && next.Kind == LaneKind.Road) offset -= c.At!.Row.At;
            lane = next;
        }
        CarTraffic.Behind(c, ref gap, ref lead);
        float thing = 999f, pace = 0f; string what = c.Shown ? CarEyes.Look(c, MathF.Min(reach, 34f), 0f, out thing, out pace) : ""; bool blocked = what is not ("" or "swerve") && thing < gap; if (what == "swerve" && thing - (pace < 0.1f ? 17f : 0f) < gap) { gap = MathF.Max(0.2f, thing - (pace < 0.1f ? 17f : 0f)); lead = pace; why = "car"; }      // leaves them the room to get back
        if (blocked) { gap = thing; lead = pace; why = what; }
        if (c.DodgeNow != 0f) most = MathF.Min(most, 7f);
        c.Blink = c.DodgeNow != c.Dodge ? c.Dodge < c.DodgeNow ? -1 : 1 : c.Shift != 0f ? c.Shift > 0f ? -1 : 1 : blink;
        CarTraffic.Overtake(c, gap, lead, blocked);
        c.Gap = gap; if (blocked && lead < 0.5f && what != "person" && c.Lane.Kind != LaneKind.Park && c.DodgeNow == 0f) gap = MathF.Max(0.2f, gap - Swing);
        float a = MathF.Min(v < most ? Push * c.Haste * (1f - MathF.Pow(v / MathF.Max(most, 0.1f), 4f)) : 0f, (most - v) / 0.2f);
        if (gap < 60f) { float room = Space + MathF.Max(0f, v * Headway + v * (v - lead) / (2f * MathF.Sqrt(Push * Brake))), b = Push * (1f - room * room / MathF.Max(gap * gap, 0.04f)); if (b < a) { a = b; if (!blocked) why = "car"; } }
        c.Blocked = blocked && a <= 0.1f; c.Why = a < 0f || v < 0.4f ? why : ""; if (v > 2f) c.Halted = false;
        return Mathf.Clamp(a, -Hard, Push * 1.2f);
    }
    private static int Turns(Lane lane, Lane next, float d) => next == lane.Left ? -1 : next == lane.Right ? 1 : d > 34f ? 0 : next.Kind == LaneKind.Turn ? next.Row.Side : next.Kind == LaneKind.Park ? lane.Against != null && Vector3.Dot(next.Point(next.Length) - lane.Point(lane.Near(next.Point(0f), out _)), TownCar.Right(next.Direction(0f))) < 0f ? -1 : 1 : lane.Kind == LaneKind.Park ? -1 : 0;

    /// <summary>May it drive into a turn that begins this many metres ahead of its nose? Once it may, the way is booked for it.</summary>
    private static bool May(TownCar c, Lane t, float d, bool first)
    {
        float v = c.Speed; Lamp lamp = t.Row.Rule == LaneRule.Light ? Signals.Current?.State(t.Row.Junction, t.Row.Group) ?? Lamp.Green : Lamp.Green;
        if (t.Booked.Contains(c)) { if (lamp == Lamp.Green || d < 1.2f || lamp == Lamp.Yellow && d < v * v / 10f || c.Rush > 0f) return true; t.Booked.Remove(c); return false; }
        if (d > v * v / (2f * Brake) + 6f) return true;                                     // still far enough to decide later
        if ((lamp == Lamp.Red || lamp == Lamp.Yellow && d > v * v / (2f * 6f)) && c.Rush <= 0f) return false;
        if (!first) return false;
        foreach (TownCar o in c.Lane.Cars) if (o.S > c.S && o.Route.Count > 0 && !o.Route[0].Booked.Contains(o)) return true;      // follows somebody who has not decided yet
        if (t.Row.Rule == LaneRule.Stop) { if (v < 0.4f && d < 3f) c.Halted = true; if (!c.Halted) return false; }
        if (!CarTraffic.Room(c, t) || !CarTraffic.Clear(c, t, d)) return false;
        t.Booked.Add(c); return true;
    }
}
