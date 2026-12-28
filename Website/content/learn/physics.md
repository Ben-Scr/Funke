---
title: Physics
group: Building a game
order: 20
summary: Bodies and colliders, collisions and triggers, raycasts, layers and characters in 2D and 3D.
---
A **rigidbody** makes an entity move by physics. A **collider** gives it a shape. A collider without a rigidbody is a wall that never moves.

The 2D and 3D project templates include physics. In other projects, switch it on once:

```powershell
funke package add Funke.Physics2D
funke package add Funke.Physics3D
```

Without the module, `GetComponent<Rigidbody2D>()` returns null and nothing falls.

## Moving a body

Set velocities or apply forces in `OnFixedUpdate`. Writing to the transform of a dynamic body teleports it past whatever is in the way.

```csharp Runner.cs
using Funke;
using Funke.Physics;

public class Runner : EntityScript
{
    public float MaxSpeed = 6f;
    public float Acceleration = 40f;
    public float JumpImpulse = 8f;
    public PhysicsLayer Ground;

    private Rigidbody2D? body;
    private bool jump;

    public override void OnStart() => body = GetComponent<Rigidbody2D>();

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Space)) jump = true;   // remember it for the physics step
    }

    public override void OnFixedUpdate()
    {
        if (body == null || Transform2D == null) return;

        Vector2 velocity = body.LinearVelocity;
        float target = Input.GetAxis().X * MaxSpeed;
        velocity.X = Mathf.MoveTowards(velocity.X, target, Acceleration * Time.FixedDeltaTime);
        body.LinearVelocity = velocity;

        bool grounded = Physics2D.RaycastCheck(Transform2D.Position, Vector2.Down, Ground, 0.6f);
        if (jump && grounded) body.ApplyImpulse(Vector2.Up * JumpImpulse);
        jump = false;
    }
}
```

| Body type | Moves by | For |
|---|---|---|
| Dynamic | gravity, forces, collisions | crates, balls, a player |
| Kinematic | the velocity or position you set | lifts, moving platforms |
| Static | nothing | the ground |

## Being told about a touch

```csharp Spikes.cs
using Funke;

public class Spikes : EntityScript
{
    public override void OnCollisionEnter2D(Collision2D collision)
        => Print($"{collision.Other.Name} hit the spikes at {collision.ContactPoint}");

    public override void OnTriggerEnter2D(Collision2D other)
        => Print($"{other.Other.Name} is inside");
}
```

- For `OnCollisionEnter2D`, turn on **Contact Events** on at least one of the two 2D colliders. It is off by default because it costs time.
- For `OnTriggerEnter2D`, turn on **Sensor** on the collider. Bodies pass through a sensor. Contact Events is not needed.
- In 3D the callbacks end in `3D` and the setting is called **Is Trigger**.

The callback runs after the physics step, so the bodies already have their new speed. In 3D, `collision.RelativeVelocity` tells you how hard the hit was.

## Asking the world

```csharp Sight.cs
using Funke;
using Funke.Physics;

public class Sight : EntityScript
{
    public float Range = 10f;
    public PhysicsLayer Walls;

    public bool CanSee(Vector2 target)
    {
        if (Transform2D == null) return false;
        Vector2 from = Transform2D.Position;
        Vector2 toTarget = target - from;
        float distance = toTarget.Length();
        return distance <= Range && !Physics2D.Raycast(from, toTarget.Normalized(), Walls, distance).Hit;
    }
}
```

`Raycast` finds the first thing along a line. `OverlapCircle` and `OverlapBox` find what is inside an area. The versions ending in `Check` only answer yes or no and are the cheapest. `Physics3D` has the same questions plus casts of spheres, boxes and capsules.

## Layers

Layers decide what collides and what a raycast sees. Name them under **Project Settings › Physics**, then pick them in the Inspector through a `PhysicsLayer` field like the ones above. In code, `PhysicsLayer.FromName("Ground")` does the same.

## A character in 3D

Use a `CharacterController3D` for a person. It walks up steps and slopes, stops at walls and has gravity built in.

```csharp Walker.cs
using Funke;

public class Walker : EntityScript
{
    public float Speed = 5f;
    public float JumpSpeed = 6f;

    private CharacterController3D? controller;

    public override void OnStart() => controller = GetComponent<CharacterController3D>();

    public override void OnUpdate()
    {
        if (controller == null || Transform3D == null) return;

        Vector2 input = Input.GetAxis();
        Vector3 direction = Transform3D.Right * input.X + Transform3D.Forward * input.Y;
        controller.Move(direction * Speed);

        if (Input.GetKeyDown(KeyCode.Space) && controller.IsGrounded)
            controller.Jump(JumpSpeed);
    }
}
```

## Joints

Joints hold two bodies together: hinges, sliders, ropes, springs and wheels. In 2D there are `RevoluteJoint2D`, `PrismaticJoint2D`, `DistanceJoint2D`, `WeldJoint2D` and `WheelJoint2D`. In 3D there are `HingeJoint3D`, `DistanceJoint3D` and `FixedJoint3D`.

The manual goes deeper: [2D physics](../../../Github-Docs/Documentation/Engine-Core/Physics-2D.md), [3D physics](../../../Github-Docs/Documentation/Engine-Core/Physics-3D.md), [layers](../../../Github-Docs/Documentation/Engine-Core/Physics-Layers.md).
