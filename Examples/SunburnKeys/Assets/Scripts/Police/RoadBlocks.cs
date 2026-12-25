using System;
using Funke;

/// <summary>From the third star on: two cars across the road in front of a fleeing car, with officers behind them and spikes in front. Always outside of the picture, so one sees it coming.</summary>
public class RoadBlocks : EntityScript
{
    [ToolTip("The prefab of the spikes.")] public Entity? Spikes;
    [ToolTip("Metres ahead of the player.")] public float From = 105f, To = 150f;
    [ToolTip("Seconds between two of them, and how fast the player has to be.")] public float Every = 20f, Speed = 10f;
    public static RoadBlocks? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    /// <summary>For tests: how many there have been.</summary>
    public int Built { get; private set; }
    public Vector3? At { get; private set; }
    private SpikeStrip? m_Strip;
    private float m_Wait = 4f;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }

    public override void OnUpdate()
    {
        if (Wanted.Current is not { } w || CameraFollow.Current is not { } view) return; if (At is { } old && CarEyes.Flat(old, view.At) > To + 25f) Clear();
        if (w.Stars == 0) { m_Wait = 4f; return; } if (w.Row is not { Blocks: true } row || w.State != Alert.Seen || Player.Current?.Car is not { Kind: VehicleKind.Car or VehicleKind.Bike } car || car.Velocity.Length() < Speed || (m_Wait -= Time.DeltaTime) > 0f) return;
        m_Wait = 1.2f; if (Build(car, row.Spikes)) m_Wait = Every;
    }
    private void Clear() { At = null; if (m_Strip != null) m_Strip.Entity.IsEnabled = false; }

    /// <summary>Follows the road on which the car is, straight on at crossings.</summary>
    public bool Build(CarBody car, bool spikes)
    {
        if (Dispatch.Current is not { Units.Count: > 0 } dispatch || CameraFollow.Current is not { } view || PoliceRoute.Nearest(car.Position, car.Forward, out float s, out float away) is not { } lane || away > 6f) return false;
        float left = From + Dice.Roll() * (To - From);
        for (int i = 0; i < 14 && s + left > lane.Length - 9f; i++)
        {
            Lane? next = null; float best = 0.3f; Vector3 way = lane.Direction(lane.Length); foreach (Lane n in lane.Next) if (n.Kind != LaneKind.Park && Vector3.Dot(n.Direction(n.Length), way) is var d && d > best) { best = d; next = n; }
            if (next == null) return false; left -= lane.Length - s; s = 0f; lane = next; if (left < 10f) left = 10f;
        }
        s += left; if (lane.Kind != LaneKind.Road || s > lane.Length - 8f || CarEyes.Flat(lane.Point(s), view.At) < 80f) return false;
        Vector3 at = lane.Point(s), along = lane.Direction(s), middle = at; Lane? beside = lane.Left ?? lane.Right ?? lane.Against; Vector3? other = null; if (beside != null) { Vector3 q = beside.Point(beside.Near(at, out float gap)); if (gap < 9f) { other = q; middle = (at + q) * 0.5f; } }
        float yaw = MathF.Atan2(-along.X, -along.Z) * Mathf.Rad2Deg; if (dispatch.Borrow(dispatch.Units[0]) is not { } first) return false; first.Block(at, yaw + 72f); if (other is { } o && dispatch.Borrow(dispatch.Units[0]) is { } second) second.Block(o + along * 1.2f, yaw - 72f);
        Clear(); At = middle; Built++; if (!spikes) return true;
        m_Strip ??= Spikes != null ? Entity.Instantiate3D(Spikes, middle).GetComponent<SpikeStrip>() : null; if (m_Strip != null) { m_Strip.Entity.IsEnabled = true; m_Strip.Lay(middle - along * 13f, along); } return true;
    }
}
