---
title: First-person walker
group: Movement
order: 30
summary: Walk, sprint, jump and look around with the mouse in 3D.
---
A first-person controller built on `CharacterController3D`, which handles slopes, steps and walls for you. Use it for walking simulators, shooters and level previews.

## Set it up

1. If the project was created without 3D physics, run `funke package add Funke.Physics3D`.
2. Create an Empty 3D entity named Player and add a Character Controller 3D. Its origin is at the feet. Do not add a Rigidbody 3D or a collider to it.
3. Create a Camera 3D as a child of Player at local position (0, 1.6, 0).
4. Build a floor from cubes with a Box Collider 3D, and place Player just above it.
5. Add the script below to Player and drag the camera into its Camera field.

```csharp FirstPersonWalker.cs
using Funke;

public class FirstPersonWalker : EntityScript
{
    public float WalkSpeed = 4f;
    public float SprintSpeed = 7f;
    public float JumpSpeed = 5f;
    public float MouseSensitivity = 0.12f;      // degrees per pixel
    public float MaxPitch = 85f;
    public Entity? Camera;

    private CharacterController3D? m_Controller;
    private float m_Yaw;
    private float m_Pitch;
    private bool m_SkipLook;

    public override void OnStart()
    {
        m_Controller = GetComponent<CharacterController3D>();
        if (m_Controller == null) Log.Warn("FirstPersonWalker needs a Character Controller 3D.");
        if (Transform3D != null) m_Yaw = Transform3D.Rotation.Y;
        SetCursorLocked(true);
    }

    public override void OnUpdate()
    {
        if (Time.TimeScale <= 0f) return;       // paused: leave the mouse to the menu

        if (Input.GetKeyDown(KeyCode.Escape)) SetCursorLocked(false);
        else if (Input.GetMouseButtonDown(MouseButton.Left)) SetCursorLocked(true);

        Look();
        Walk();
    }

    public override void OnDestroy() => SetCursorLocked(false);

    private void Look()
    {
        if (Cursor.Mode == CursorMode.Default) return;
        if (m_SkipLook)
        {
            m_SkipLook = false;                 // locking moves the cursor to the centre
            return;
        }

        // Pixels already measure the movement since the last frame: no DeltaTime here.
        Vector2 mouse = Input.GetMouseDelta();
        m_Yaw -= mouse.X * MouseSensitivity;
        m_Pitch = Mathf.Clamp(m_Pitch - mouse.Y * MouseSensitivity, -MaxPitch, MaxPitch);

        if (Transform3D != null) Transform3D.Rotation = new Vector3(0f, m_Yaw, 0f);
        if (Camera != null && Camera.Transform3D is { } eye) eye.Rotation = new Vector3(m_Pitch, 0f, 0f);
    }

    private void Walk()
    {
        if (m_Controller == null || Transform3D == null) return;

        Vector2 input = Input.GetAxis();
        if (input.Length() > 1f) input = input.Normalized();

        float speed = Input.GetKey(KeyCode.LeftShift) ? SprintSpeed : WalkSpeed;
        Vector3 wish = Transform3D.Right * input.X + Transform3D.Forward * input.Y;
        m_Controller.Move(wish * speed);

        if (Input.GetKeyDown(KeyCode.Space)) m_Controller.Jump(JumpSpeed);
    }

    private void SetCursorLocked(bool locked)
    {
        if (locked == (Cursor.Mode != CursorMode.Default)) return;
        Cursor.Mode = locked ? CursorMode.Locked : CursorMode.Default;
        m_SkipLook = locked;
    }
}
```

## How it works

- The body turns left and right and only the camera tilts. Movement uses the body's `Right` and `Forward`, so looking down does not slow you.
- `CharacterController3D.Move` takes a velocity in metres per second and keeps it until you change it. The controller applies it in the physics step and adds gravity itself.
- `CharacterController3D.Jump` does nothing in the air, so you do not need your own ground check.
- Escape frees the mouse, and a click takes it back.

## Make it yours

- Lower the camera to 1.0 and `WalkSpeed` to 2 while Left Control is held for a crouched walk.
- Raise `Camera3D.FieldOfView` by a few degrees while sprinting.
- Set the controller's Push Strength to 200 so the player can shove crates.
