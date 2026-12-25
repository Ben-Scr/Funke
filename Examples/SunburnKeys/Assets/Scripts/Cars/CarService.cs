using System;
using Funke;
using Funke.Physics;

/// <summary>Has the last car brought to where the player is.</summary>
public static class CarService
{
    public const int Price = 50;
    /// <summary>What the phone answers.</summary>
    public static string Bring()
    {
        if (Player.Current is not { OnFoot: true } p) return "YOU SIT IN IT"; if (p.Last is not { } car || !car.Entity.IsEnabled) return "YOU HAVE NONE"; if (car.Guided) return "A FRIEND HAS IT"; if (car.Damage is { Wrecked: true }) return "IT IS A WRECK";
        if (CarEyes.Flat(car.Position, p.Position) < 25f) return "IT IS HERE"; if (Room.Current != null) return "GO OUTSIDE"; if (Place(p.Position) is not { } at) return "NO ROAD NEAR";
        if (Wallet.Current?.Pay(Price) != true) return "COSTS $50"; car.Place(at.At, at.Yaw); return "HERE IT IS";
    }
    /// <summary>The nearest free spot at the edge of a street.</summary>
    private static (Vector3 At, float Yaw)? Place(Vector3 near)
    {
        if (RoadMap.Current is not { } map) return null; (Vector3, float)? best = null; float least = 45f; PhysicsLayer solid = PhysicsLayer.FromName("World") | PhysicsLayer.FromName("Car") | PhysicsLayer.FromName("Prop") | PhysicsLayer.FromName("Person");
        foreach (Lane l in map.Lanes)
        {
            if (l.Kind != LaneKind.Road) continue; float s = l.Near(near, out float away); if (away >= least) continue; Vector3 d = l.Direction(s), at = l.Point(s) + new Vector3(-d.Z, 0f, d.X) * 1f; at.Y = 0.1f; Vector3 up = new(0f, 1f, 0f);
            if (away < 3f || Physics3D.CheckCapsule(at + up + d * 1.6f, at + up - d * 1.6f, 0.9f, solid)) continue; least = away; best = (at, MathF.Atan2(-d.X, -d.Z) * Mathf.Rad2Deg);
        }
        return best;
    }
}
