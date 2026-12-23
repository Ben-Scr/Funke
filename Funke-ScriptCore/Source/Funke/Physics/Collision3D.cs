namespace Funke;

public readonly struct Collision3D
{
    internal Collision3D(ulong selfEntityId, ulong otherEntityId, Vector3 contactPoint, Vector3 normal, Vector3 relativeVelocity, bool isTrigger)
    {
        Self = new Entity(selfEntityId);
        Other = new Entity(otherEntityId);
        ContactPoint = contactPoint;
        Normal = normal;
        RelativeVelocity = relativeVelocity;
        IsTrigger = isTrigger;
    }

    /// <summary>The entity owning this script's body (the Rigidbody3D entity, or the static collider's entity).</summary>
    public Entity Self { get; }
    public Entity Other { get; }
    /// <summary>World-space contact point when the contact began, refreshed while it persists.</summary>
    public Vector3 ContactPoint { get; }
    /// <summary>Contact normal pointing from <see cref="Other"/> toward <see cref="Self"/> (e.g. Y > 0.7 means standing on top).</summary>
    public Vector3 Normal { get; }
    /// <summary>
    /// Linear velocity of <see cref="Other"/> minus that of <see cref="Self"/> when the contact began, before the impact changed either.
    /// Its length is the speed between the two; <c>Vector3.Dot(RelativeVelocity, Normal)</c> is the part straight into the surface.
    /// Stay and Exit repeat the value of Enter.
    /// </summary>
    public Vector3 RelativeVelocity { get; }
    public bool IsTrigger { get; }
}
