---
title: Top-down movement
group: Movement
order: 10
summary: Eight-way movement with acceleration, braking and a sprite that turns to face where you walk.
---
A player controller for twin-stick shooters, adventure games and anything seen from above. It moves a physics body, so walls stop it without extra code.

## Set it up

1. If the project was created without 2D physics, run `funke package add Funke.Physics2D`.
2. Create an empty 2D entity named Player. Add a Rigidbody 2D with Gravity Scale 0 and Freeze Rotation on.
3. Add a Circle Collider 2D to Player.
4. Create a sprite as a child of Player and name it Visual. Draw or rotate the art so it faces right.
5. Add the script below to Player and drag Visual into its Visual field.
6. Walls are entities with a collider and no Rigidbody 2D.

```csharp TopDownPlayer.cs
using Funke;

public class TopDownPlayer : EntityScript
{
    public float MaxSpeed = 6f;
    public float Acceleration = 50f;
    public float Braking = 70f;
    public float TurnSpeed = 720f;          // degrees per second
    public Entity? Visual;

    private Rigidbody2D? m_Body;
    private Vector2 m_Input;
    private float m_Facing;

    public override void OnStart()
    {
        m_Body = GetComponent<Rigidbody2D>();
        if (m_Body == null) Log.Warn("TopDownPlayer needs a Rigidbody 2D and the Funke.Physics2D module.");
        if (Visual != null && Visual.Transform2D is { } visual) m_Facing = visual.LocalRotation;
    }

    public override void OnUpdate()
    {
        m_Input = Input.GetAxis();
        // A diagonal must not be faster than a straight line.
        if (m_Input.Length() > 1f) m_Input = m_Input.Normalized();

        if (Visual == null || Visual.Transform2D is not { } visual) return;
        if (m_Input.Length() > 0.1f)
        {
            float wanted = Mathf.ToDegrees(Mathf.Atan2(m_Input.Y, m_Input.X));
            m_Facing = Mathf.MoveTowardsAngle(m_Facing, wanted, TurnSpeed * Time.DeltaTime);
        }
        visual.LocalRotation = m_Facing;
    }

    public override void OnFixedUpdate()
    {
        if (m_Body == null) return;

        float rate = m_Input == Vector2.Zero ? Braking : Acceleration;
        m_Body.LinearVelocity = Vector2.MoveTowards(
            m_Body.LinearVelocity, m_Input * MaxSpeed, rate * Time.FixedDeltaTime);
    }
}
```

## How it works

- Input is read in `OnUpdate` and the velocity is set in `OnFixedUpdate`, which runs in step with the physics.
- The script starts from the current `Rigidbody2D.LinearVelocity`, so the part of the speed that a wall removed stays removed.
- Only the Visual child turns. The body keeps its angle, and you never write the transform of a moving physics body.
- `Transform2D.LocalRotation` is in degrees. `Mathf.Atan2` returns radians, which is why the result is converted.
- `Input.GetAxis` covers WASD, the arrow keys and the first gamepad.

## Make it yours

- For ice, lower `Acceleration` and `Braking` to about 8.
- To face the mouse instead, compute the angle from the player to `CameraUtility.GetWorldMousePosition2D()`.
- For a dash, set `LinearVelocity` to a high value on a key press and skip the `MoveTowards` call for 0.15 seconds.
