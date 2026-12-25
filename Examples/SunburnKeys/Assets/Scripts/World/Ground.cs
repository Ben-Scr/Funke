using Funke;
using Funke.Physics;

/// <summary>How high one stands at a place: the ground, a floor or the deck of the pier.</summary>
public static class Ground
{
    private static readonly PhysicsLayer s_World = PhysicsLayer.FromName("World");
    public static float Height(Vector3 at, float otherwise = 0f) => Physics3D.Raycast(new Vector3(at.X, 1.9f, at.Z), new Vector3(0f, -1f, 0f), out RaycastHit3D hit, s_World, 3f) && hit.Point.Y > -0.3f ? hit.Point.Y : otherwise;
}
