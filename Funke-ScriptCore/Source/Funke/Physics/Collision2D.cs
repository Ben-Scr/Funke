namespace Funke;

public readonly struct Collision2D
{
    internal Collision2D(ulong selfEntityId, ulong otherEntityId, ulong entityAId, ulong entityBId, Vector2 contactPoint, bool isTrigger = false,
        ulong selfColliderId = 0, ulong otherColliderId = 0)
    {
        IsTrigger = isTrigger;
        Self = new Entity(selfEntityId);
        Other = new Entity(otherEntityId);
        Collider = new Entity(selfColliderId != 0 ? selfColliderId : selfEntityId);
        OtherCollider = new Entity(otherColliderId != 0 ? otherColliderId : otherEntityId);
        EntityA = new Entity(entityAId);
        EntityB = new Entity(entityBId);
        ContactPoint = contactPoint;
    }

    public Entity Self { get; }
    public Entity Other { get; }
    /// <summary>The entity whose collider touched on <see cref="Self"/>'s side: Self itself, or a child collider of a
    /// body with <see cref="Rigidbody2D.CompoundChildren"/>.</summary>
    public Entity Collider { get; }
    /// <summary>The entity whose collider touched on <see cref="Other"/>'s side.</summary>
    public Entity OtherCollider { get; }
    public Entity EntityA { get; }
    public Entity EntityB { get; }
    public Vector2 ContactPoint { get; }
    /// <summary>True when this event comes from a sensor overlap; <see cref="ContactPoint"/> is zero then.</summary>
    public bool IsTrigger { get; }
}
