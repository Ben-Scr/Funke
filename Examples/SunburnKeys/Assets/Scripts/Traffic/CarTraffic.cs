using System;
using Funke;

/// <summary>What the other cars of the town mean for one of them: who drives in front, who comes from the side, where a gap is. All of them are on lanes, so nothing has to be measured in the world.</summary>
public static class CarTraffic
{
    /// <summary>The nearest car in front on a lane, or on one that begins in the same place or ends in it.</summary>
    public static void Leaders(TownCar c, Lane lane, float offset, bool own, ref float gap, ref float lead)
    {
        float from = own ? c.S : float.MinValue;
        foreach (TownCar o in lane.Cars) if (o != c && (o.S > from || o.S == from && o.Id < c.Id)) Take(offset + o.S - o.Half - c.Half, o.Speed, ref gap, ref lead);
        foreach (Lane.Crossing x in lane.Crossings) if (x.How == Clash.SameStart) foreach (TownCar o in x.Other.Cars) if (o.S - o.Half < x.OtherTo && (o.S > from || o.S == from && o.Id < c.Id)) Take(offset + o.S - o.Half - c.Half, o.Speed, ref gap, ref lead);
        for (int k = 0; k < 2; k++) if ((k == 0 ? lane.Left : lane.Right) is { } beside) foreach (TownCar o in beside.Cars) if (o != c && o.Came == lane && MathF.Abs(o.Shift) > 2f && o.S > from + 1f) Take(offset + o.S - o.Half - c.Half, o.Speed, ref gap, ref lead);
        foreach (Lane.Branch b in lane.Branches) if (b.Way != c.Lane) foreach (TownCar o in b.Way.Cars)
        {
            if (b.Leaves ? o.S > b.Clear : o.S < b.Way.Hold + 0.8f) continue;
            float rear = (b.Leaves ? b.At + MathF.Min(o.S, 5f) : b.Way.Row.Reverse ? b.At : b.At - (b.Way.Length - o.S)) - o.Half; if (rear + o.Half > from) Take(offset + rear - c.Half, b.Way.Row.Reverse ? 0f : o.Speed, ref gap, ref lead);
        }
    }
    /// <summary>While it moves over, the cars on the lane it comes from are still in front of it.</summary>
    public static void Behind(TownCar c, ref float gap, ref float lead)
    {
        if (c.Came is not { } from || MathF.Abs(c.Shift) < 1.7f) return;
        float s = from.Near(c.Position, c.S * from.Length / c.Lane.Length, 25f, out _); foreach (TownCar o in from.Cars) if (o.S > s) Take(o.S - s - o.Half - c.Half, o.Speed, ref gap, ref lead);
    }
    private static void Take(float d, float speed, ref float gap, ref float lead) { if (d < gap) { gap = d; lead = speed; } }

    /// <summary>Is there room for this car behind the turn? Otherwise it would stand in the middle of the junction.</summary>
    public static bool Room(TownCar c, Lane t)
    {
        if (t.Next.Length == 0) return true;
        float need = 2f * c.Half + 2.5f + (t.Cars.Count + t.Booked.Count) * 7f;
        foreach (TownCar o in t.Next[0].Cars) if (o.S - o.Half < need && o.Speed < 3f) return false;
        return true;
    }
    /// <summary>At the same green light somebody has been waiting much longer to cross this way, and could go.</summary>
    private static bool Longer(TownCar c, Lane mine, Lane other)
    {
        if (mine.Row.Rule != LaneRule.Light || other.Row.Rule != LaneRule.Light || other.Row.Junction != mine.Row.Junction || other.Row.Group != mine.Row.Group || other.Origin is not { } from) return false;
        foreach (TownCar o in from.Cars) if (o.Stood > 14f && o.Stood > c.Stood + 5f && o.Exit < 6f && o.Route.Count > 0 && o.Route[0] == other && Room(o, other)) return true;
        return false;
    }
    /// <summary>Is the way through the junction free, and does nobody come who goes first?</summary>
    public static bool Clear(TownCar c, Lane t, float d)
    {
        bool tired = c.Stood > 14f;
        foreach (Lane.Crossing x in t.Crossings)
        {
            if (x.How == Clash.SameStart) continue;
            foreach (TownCar o in x.Other.Cars) if (o.S - o.Half < x.OtherTo + 0.4f) return false;
            if (x.Other.Booked.Count > 0 || Longer(c, t, x.Other)) return false;
            if (x.How != Clash.Yields || x.Other.Origin is not { } from || x.Other.Row.Rule == LaneRule.Light && Signals.Current?.State(x.Other.Row.Junction, x.Other.Row.Group) == Lamp.Red) continue;
            float mine = (d + x.To + c.Half) / MathF.Max(c.Speed, 5f) + (c.Speed < 2f ? 1.2f : 0.5f);
            foreach (TownCar o in from.Cars)
            {
                if (o.Route.Count == 0 || o.Route[0] != x.Other) continue;
                float far = o.Exit + x.OtherFrom - o.Half; if (o.Speed < 1f ? far < 9f && !tired && o.Why is "" or "sign" : far / o.Speed < mine + (tired ? 0.2f : 0.9f)) return false;
            }
        }
        return true;
    }
    /// <summary>Can a car come onto a lane here, out of a driveway?</summary>
    public static bool GapAt(Lane lane, float at, TownCar me)
    {
        foreach (TownCar o in lane.Cars) if (o != me && at - o.S is var d && d > -8f && d < 9f + o.Speed * 3.4f) return false;
        return true;
    }
    /// <summary>Is there room beside for changing lanes?</summary>
    public static bool Beside(TownCar c, Lane to)
    {
        float s = to.Near(c.Position, c.S * to.Length / c.Lane.Length, 25f, out _); if (s < 3f || s > to.Length - 12f) return false;
        foreach (TownCar o in to.Cars) if (o.S - s is var d && d > -(6.4f + MathF.Max(0f, o.Speed - c.Speed) * 1.8f + o.Speed * 0.25f) && d < 6.4f + MathF.Max(0f, c.Speed - o.Speed) * 1.8f + c.Speed * 0.2f) return false;
        foreach (TownCar o in to.Cars) if (o.Shift != 0f && MathF.Abs(o.S - s) < 14f) return false;                     // somebody else is moving over there
        return !c.Shown || CarEyes.Look(c, 14f, to == c.Lane.Left ? -4.5f : 4.5f, out _, out _, -7f) == "";
    }
    /// <summary>Changes lanes because the way asks for it, or to get past somebody slow.</summary>
    public static void Overtake(TownCar c, float gap, float lead, bool blocked)
    {
        Lane lane = c.Lane; if (lane.Kind != LaneKind.Road || c.Shift != 0f || c.Calm > 0f || gap < 3.2f && c.Speed < 1f) return;      // needs room to swing out
        if (c.Route.Count > 0 && (c.Route[0] == lane.Left || c.Route[0] == lane.Right)) { Lane to = c.Route[0]; if (Beside(c, to)) { c.Route.RemoveAt(0); c.Change(to); } return; }
        if (gap > 26f || lead > lane.Row.Limit * c.Haste - 2.2f || c.Exit < 75f && !blocked) return;
        for (int k = 0; k < 2; k++) if ((k == 0 ? lane.Left : lane.Right) is { } to && Beside(c, to) && c.GoFrom(to)) { c.Change(to); return; }
    }
}
