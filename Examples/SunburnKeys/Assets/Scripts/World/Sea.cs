using System;
using Funke;
using Funke.Physics;

/// <summary>The water around the town and in its ponds: how high it stands, and where it is. Outside of the map there is nothing else.</summary>
public static class Sea
{
    /// <summary>How far one can go from the middle of the map.</summary>
    public const float East = 600f, North = -470f, South = 345f;
    private static PhysicsLayer? s_World;
    [ResetOnPlay] private static void Forget() => s_World = null;

    public static float Level => TownLoader.Current?.Town?.SeaLevel ?? -0.35f;
    public static bool At(Vector3 p) => TownLoader.Current?.Town?.SoilAt(p) == Soil.Water;
    /// <summary>How high the ground is below this point: a roof, a deck, the land, or the bottom of the sea.</summary>
    public static float Floor(Vector3 p, float far = 60f, Entity? self = null) => Physics3D.Raycast(p, new Vector3(0f, -1f, 0f), out RaycastHit3D hit, far, new QueryFilter3D(s_World ??= PhysicsLayer.FromName("World"), false, self)) ? hit.Point.Y : -10f;
    /// <summary>Will the car be in the water in this many seconds, if it goes on like that?</summary>
    public static bool Ahead(CarBody car, float seconds) { Vector3 v = car.Velocity; v.Y = 0f; Vector3 way = v.Length() > 1f ? v.Normalized() : car.Forward; float far = 3.5f + v.Length() * seconds; for (float d = 2.5f; d <= far; d += 2.5f) if (At(car.Position + way * d)) return true; return false; }
    /// <summary>A push back into the map for whatever wants to leave it over the water, in metres per second.</summary>
    public static Vector3 Back(Vector3 p) => new(p.X > East ? East - p.X : p.X < -East ? -East - p.X : 0f, 0f, p.Z < North ? North - p.Z : p.Z > South ? South - p.Z : 0f);
}
