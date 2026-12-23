---
name: funke-script-physics
description: "Use Funke physics from C#: Rigidbody2D and Rigidbody3D, colliders, collision and trigger callbacks, layers and masks, raycasts and overlap queries, CharacterController3D and joints. Use when scripting movement with physics, hit detection or triggers, and when bodies do not move, callbacks do not fire or queries return nothing."
---

# Physics from scripts

## Before anything else

Physics is an optional module. `funke package add Funke.Physics2D` (Box2D-style 2D) or `funke package add Funke.Physics3D` (Jolt). Without the module the components load but do nothing, `GetComponent<Rigidbody2D>()` returns null and queries find nothing. `funke validate` warns about it.

Queries are in the `Funke.Physics` namespace; the components are in `Funke`.

## 2D

```csharp
using Funke;
using Funke.Physics;

public class Runner : EntityScript
{
    public float MaxSpeed = 6f;
    public float Acceleration = 40f;
    public float JumpImpulse = 8f;
    public PhysicsLayer Ground;

    private Rigidbody2D? m_Body;
    private bool m_JumpQueued;

    public override void OnStart() => m_Body = GetComponent<Rigidbody2D>();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Space)) m_JumpQueued = true;   // latch presses outside the fixed step
    }

    public override void OnFixedUpdate()
    {
        if (m_Body == null || Transform2D == null) return;

        Vector2 velocity = m_Body.LinearVelocity;
        float target = Input.GetAxis().X * MaxSpeed;
        velocity.X = Mathf.MoveTowards(velocity.X, target, Acceleration * Time.FixedDeltaTime);
        m_Body.LinearVelocity = velocity;

        bool grounded = Physics2D.RaycastCheck(Transform2D.WorldPosition, Vector2.Down, Ground, 0.6f);
        if (m_JumpQueued && grounded) m_Body.ApplyImpulse(Vector2.Up * JumpImpulse);
        m_JumpQueued = false;
    }

    public override void OnCollisionEnter2D(Collision2D collision)
    {
        if (collision.Other.HasComponent<SpriteRenderer>()) Print(collision.ContactPoint);
    }

    public override void OnTriggerEnter2D(Collision2D other) => other.Other.Destroy();
}
```

- `Rigidbody2D`: `BodyType` (`Static`, `Kinematic`, `Dynamic`), `LinearVelocity`, `AngularVelocity` (radians per second, positive counter-clockwise; the transform rotation is in degrees), `GravityScale`, `Mass`, `LinearDamping`, `AngularDamping`, `Constraints` or `FreezePositionX/Y`, `FreezeRotation`, `IsBullet` (fast objects), `Interpolate` (smooth rendering, on by default), `ApplyForce`, `ApplyImpulse`, `ApplyForceAtPoint`, `ApplyTorque`.
- Colliders: `BoxCollider2D` (`Scale`, `Center`), `CircleCollider2D` (`Radius`, `Center`), `PolygonCollider2D` (`SetSides`, `SetPoints`, up to 8 vertices per convex piece). Shared: `IsSensor`, `ContactEvents`, `Layer`, `CollisionMask`, `Friction`, `Bounciness`, `Density`. `Enabled` on a collider is write-only.
- **Collision callbacks need contact reporting**: at least one of the two colliders must have contact events on: `collider.ContactEvents = true` in C#, `"registerContacts": true` in scene data. The default is off, and then the callbacks never fire. The collider's `layer` must also be non-zero, or it collides with nothing.
- The engine logs one `[Physics2D]` warning per script class when a script that overrides an `OnCollision…2D` callback starts on an entity with a 2D collider while no collider in the scene reports contacts. From C#, turn it on with `collider.ContactEvents = true` right after adding the collider; it applies to contacts that begin afterwards.
- A trigger is a collider with `IsSensor = true`. It raises `OnTrigger…2D` without `registerContacts`, for every overlapping collider including static level geometry.
- `Collision2D`: `Self`, `Other`, `Collider`, `OtherCollider`, `ContactPoint` (zero for triggers), `IsTrigger`.
- Move a dynamic body by velocity, force or impulse. Writing `Transform2D.WorldPosition` on it teleports and fights the solver. Kinematic bodies are moved by velocity or by transform.

### 2D queries

| Call | Returns |
|---|---|
| `Physics2D.Raycast(origin, direction, maxDistance)` | `RaycastHit2D` with `Hit`, `Entity`, `Collider`, `Point`, `Normal`, `Distance` |
| `Physics2D.Raycast(origin, direction, layer, maxDistance)` | same, filtered |
| `RaycastCheck(...)` | `bool`, cheapest |
| `OverlapCircle`, `OverlapBox`, `OverlapPolygon`, `ContainsPoint` | first `Entity?` |
| `…All` variants | `Entity[]` (allocates) |
| `…Check` variants | `bool` |

Always test `hit.Hit` before using a `RaycastHit2D`. `direction` need not be normalized for the check, but distance is measured along it; pass a normalized vector.

## Layers

`PhysicsLayer` is a set of up to 64 named layers defined in the project settings. Expose `public PhysicsLayer Ground;` and pick it in the Inspector, or build one in code: `PhysicsLayer.FromName("Ground")`, `PhysicsLayer.FromNames("Ground", "Walls")`, `layer.With(other)`, `layer.Contains(other)`. A `PhysicsLayer` converts implicitly to the `ulong` mask the older overloads take. `PhysicsLayers.Mask(1, 3)` builds a mask from indices.

## 3D

```csharp
using Funke;
using Funke.Physics;

public class Walker : EntityScript
{
    public float Speed = 5f;
    public float JumpSpeed = 6f;
    private CharacterController3D? m_Controller;

    public override void OnStart() => m_Controller = GetComponent<CharacterController3D>();

    public override void OnUpdate()
    {
        if (m_Controller == null || Transform3D == null) return;

        Vector2 input = Input.GetAxis();
        Vector3 wish = Transform3D.Right * input.X + Transform3D.Forward * input.Y;
        m_Controller.Move(wish * Speed);                       // horizontal velocity; gravity is built in
        if (Input.GetKeyDown(KeyCode.Space) && m_Controller.IsGrounded) m_Controller.Jump(JumpSpeed);

        var origin = Transform3D.WorldPosition + Vector3.Up;
        if (Physics3D.Raycast(origin, Transform3D.Forward, out RaycastHit3D hit, 3f))
            Print(hit.Entity.Name);
    }

    public override void OnTriggerEnter3D(Collision3D other) => Print(other.Other.Name);
}
```

- `Rigidbody3D`: `BodyType`, `Mass`, `LinearDrag`, `AngularDrag`, `GravityScale`, `ContinuousCollision`, `Constraints`, `LinearVelocity`, `AngularVelocity`, `AddForce(force, ForceMode3D.Force | Impulse | Acceleration | VelocityChange)`, `AddForceAtPosition`, `AddTorque`, `WakeUp`, `Sleep`.
- Colliders: `BoxCollider3D` (`Size`), `SphereCollider3D`, `CapsuleCollider3D`, `MeshCollider3D` (`Convex` for dynamic bodies); shared `Center`, `IsTrigger`, `Friction`, `Bounciness`.
- `CharacterController3D`: `Move(velocity)`, `Jump(speed)`, `IsGrounded`, `IsOnSteepGround`, `Velocity`, `GroundNormal`, `MaxSlope`, `StepHeight`, `HasBody` (raycasts, triggers and other controllers meet it; ignore its entity in its own queries), `PushStrength` (newtons against dynamic bodies). Use it for characters instead of a dynamic body.
- Queries: `Raycast(origin, direction, out hit, maxDistance)` and overloads with `PhysicsLayer` or `QueryFilter3D`; `SphereCast`, `CapsuleCast`, `BoxCast`; `CheckSphere`, `CheckBox`, `CheckCapsule`; `OverlapSphere/Box/Capsule(…, Span<OverlapHit3D> results)` and the `…All` casts fill a span you supply and return a `QueryResult3D` with `Count` and `Overflowed`.
- `Collision3D`: `Self`, `Other`, `ContactPoint`, `Normal`, `RelativeVelocity` (linear velocity of `Other` minus `Self` before the impact), `IsTrigger`.

## Joints

2D: `RevoluteJoint2D`, `PrismaticJoint2D`, `WeldJoint2D`, `DistanceJoint2D`, `WheelJoint2D`. 3D: `FixedJoint3D`, `HingeJoint3D`, `DistanceJoint3D`. Each has `ConnectedBody`, `Anchor`, `ConnectedAnchor`, limits, motors and springs as properties.

## Rules

- Physics code runs in `OnFixedUpdate` with `Time.FixedDeltaTime`. Input edges are latched in `OnUpdate`.
- Gravity: `Physics2D.Gravity`, `Physics3D.Gravity`.
- Collision callbacks run after the step, so `LinearVelocity` is already the speed after the impact: a light body hit by a heavy one moves about as fast as it. For impact speed in 3D use `Vector3.Dot(collision.RelativeVelocity, collision.Normal)` (positive when they collide); in 2D store the velocity in `OnFixedUpdate` and compare the stored values.
- Do not destroy the other entity's body inside a `Stay` callback loop you still iterate; destroying in `Enter` is fine.
- There is no `OnMouseDown` on colliders. Pick with a query (`funke-script-input`).
- Thousands of bodies: use the batch calls (`funke-script-queries-and-jobs`), or a native system.
- F8 toggles the physics debug overlay in a running game.

Reference: `Github-Docs/Documentation/Engine-Core/Physics-2D.md`, `Physics-3D.md`, `Physics-Layers.md`.
