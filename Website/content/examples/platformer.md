---
title: Platformer run and jump
group: Movement
order: 20
summary: Running and jumping with a ground check, coyote time, jump buffering and variable jump height.
---
A character controller for side-view platformers. The three small forgiveness rules make jumps feel fair: you can jump just after leaving a ledge, press slightly before landing, and tap for a low hop.

## Set it up

1. If the project was created without 2D physics, run `funke package add Funke.Physics2D`.
2. Create a sprite named Player with scale (1, 1). Add a Rigidbody 2D with Freeze Rotation on.
3. Add a Box Collider 2D with Friction 0, so the player does not stick to walls.
4. Create the ground as sprites with a Box Collider 2D and no Rigidbody 2D. Add a Physics Layer component to each and set it to `World`.
5. Add the script below to Player and set its Ground field to `World`. Leave the player itself off that layer.

```csharp PlatformerPlayer.cs
using Funke;
using Funke.Physics;

public class PlatformerPlayer : EntityScript
{
    public float MaxSpeed = 7f;
    public float Acceleration = 60f;
    public float AirAcceleration = 35f;
    public float JumpSpeed = 11f;
    public float JumpCut = 0.5f;            // upward speed kept when the button is released early
    public float CoyoteTime = 0.1f;
    public float JumpBuffer = 0.12f;
    public float FootOffset = 0.5f;         // from the entity's centre down to its feet
    public Vector2 FootSize = new Vector2(0.8f, 0.1f);
    public PhysicsLayer Ground;

    private Rigidbody2D? m_Body;
    private float m_Move;
    private bool m_JumpHeld;
    private float m_BufferTimer;
    private float m_CoyoteTimer;
    private bool m_Jumping;
    private bool m_CanCut;

    public override void OnStart()
    {
        m_Body = GetComponent<Rigidbody2D>();
        if (m_Body == null) Log.Warn("PlatformerPlayer needs a Rigidbody 2D and the Funke.Physics2D module.");
        if (Ground.IsEmpty) Log.Warn("PlatformerPlayer: set the Ground layer, or the player cannot jump.");
    }

    public override void OnUpdate()
    {
        m_Move = Input.GetAxis().X;
        m_JumpHeld = Input.GetKey(KeyCode.Space) || Input.GetGamepadButton(GamepadButton.A);
        if (Input.GetKeyDown(KeyCode.Space) || Input.GetGamepadButtonDown(GamepadButton.A))
            m_BufferTimer = JumpBuffer;
    }

    public override void OnFixedUpdate()
    {
        if (m_Body == null || Transform2D == null) return;

        float dt = Time.FixedDeltaTime;
        Vector2 velocity = m_Body.LinearVelocity;

        Vector2 feet = Transform2D.WorldPosition + Vector2.Down * FootOffset;
        bool grounded = Physics2D.OverlapBoxCheck(feet, FootSize, Ground);

        // The feet still touch the floor for a step or two after take-off.
        if (m_Jumping && velocity.Y <= 0.01f) m_Jumping = false;

        if (grounded && !m_Jumping) m_CoyoteTimer = CoyoteTime;
        else m_CoyoteTimer -= dt;

        float acceleration = grounded ? Acceleration : AirAcceleration;
        velocity.X = Mathf.MoveTowards(velocity.X, m_Move * MaxSpeed, acceleration * dt);

        if (m_BufferTimer > 0f && m_CoyoteTimer > 0f)
        {
            velocity.Y = JumpSpeed;
            m_Jumping = true;
            m_CanCut = true;
            m_BufferTimer = 0f;
            m_CoyoteTimer = 0f;
        }
        m_BufferTimer -= dt;

        if (m_CanCut && !m_JumpHeld && velocity.Y > 0f)
        {
            velocity.Y *= JumpCut;
            m_CanCut = false;
        }

        m_Body.LinearVelocity = velocity;
    }
}
```

## How it works

- A key press lasts one frame, and a physics step may not happen in that frame. `OnUpdate` therefore starts a timer, and `OnFixedUpdate` uses it. The same timer is the jump buffer.
- `Rigidbody2D.LinearVelocity` returns a copy. Change the copy and assign it back.
- `Physics2D.OverlapBoxCheck` looks for colliders on the Ground layer in a thin box under the feet. The size is the full width and height.
- The jump sets the vertical speed instead of adding an impulse, so every jump has the same height whatever the mass.

## Make it yours

- For a double jump, keep a counter that you reset while grounded and allow one extra jump when `m_CoyoteTimer` has run out.
- For a snappier fall, raise the body's Gravity Scale to 3 and `JumpSpeed` to about 18.
- Flip the art with `SpriteRenderer.FlipX` when `m_Move` is below zero.
