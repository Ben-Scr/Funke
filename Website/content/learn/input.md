---
title: Input
group: Scripting
order: 13
summary: Read the keyboard, mouse, touch and gamepads, and turn a click into a place in the world.
---
Ask `Input` for the state you need, usually in `OnUpdate`.

```csharp PlayerInput.cs
using Funke;

public class PlayerInput : EntityScript
{
    public float Speed = 5f;

    public override void OnUpdate()
    {
        Vector2 move = Input.GetAxis();         // WASD, arrows, or the first gamepad
        if (Transform2D != null)
            Transform2D.Position += move * Speed * Time.DeltaTime;

        if (Input.GetKeyDown(KeyCode.Space)) Print("pressed this frame");
        if (Input.GetKey(KeyCode.LeftShift)) Print("held down");
        if (Input.GetMouseButtonDown(MouseButton.Left)) Print(Input.MousePosition);
    }
}
```

`GetKey` is true while a key is held. `GetKeyDown` and `GetKeyUp` are true for one frame. `GetAxis()` gives −1 to 1 on both axes, with up as positive Y.

> [!WARNING]
> Read `GetKeyDown` and `GetKeyUp` in `OnUpdate`. `OnFixedUpdate` can miss a press or see it twice. Set a flag in `OnUpdate` and use it in the physics step.

## Where did the player click?

`Input.MousePosition` is in pixels, counted from the top left of the game view. `CameraUtility` turns it into a place in the world.

```csharp ClickToSelect.cs
using Funke;
using Funke.Physics;

public class ClickToSelect : EntityScript
{
    public override void OnUpdate()
    {
        if (!Input.GetMouseButtonDown(MouseButton.Left)) return;

        // 2D: the point under the cursor, and the collider there
        Vector2 point = CameraUtility.GetWorldMousePosition2D();
        Entity? clicked = Physics2D.ContainsPoint(point);
        if (clicked != null) Print(clicked.Name);

        // 3D: a ray from the camera into the scene
        if (CameraUtility.TryPickMouse3D(out RaycastHit3D hit))
            Print(hit.Entity.Name);
    }
}
```

Buttons and other widgets handle their own clicks. Check `UIPointer.HoveredEntity` to ignore clicks that landed on the UI.

## Looking around with the mouse

```csharp MouseLook.cs
using Funke;

public class MouseLook : EntityScript
{
    public float DegreesPerPixel = 0.15f;

    private float yaw, pitch;

    public override void OnEnable()
    {
        Cursor.Mode = CursorMode.Locked;
        Cursor.Visible = false;
    }

    public override void OnDisable()
    {
        Cursor.Mode = CursorMode.Default;
        Cursor.Visible = true;
    }

    public override void OnUpdate()
    {
        if (Transform3D == null) return;
        Vector2 delta = Input.GetMouseDelta();
        yaw -= delta.X * DegreesPerPixel;
        pitch = Mathf.Clamp(pitch - delta.Y * DegreesPerPixel, -85f, 85f);
        Transform3D.Rotation = new Vector3(pitch, yaw, 0f);
    }
}
```

## Touch

The first finger also moves the mouse, so a game played with one finger works with the mouse code above. For more fingers, read the touches:

```csharp TouchReader.cs
using Funke;

public class TouchReader : EntityScript
{
    public override void OnUpdate()
    {
        for (int i = 0; i < Input.TouchCount; i++)
        {
            Touch touch = Input.GetTouch(i);
            if (touch.Phase == TouchPhase.Began)
                Print($"finger {touch.Id} at {touch.Position}");
        }
    }
}
```

Follow a finger by its `Id`. Its place in the list can change.

## Gamepads

Up to four gamepads work at once, counted from 0. `GetGamepadButtonDown(GamepadButton.A)` reads the first one, `GetLeftStick(1)` the second one's left stick. The events `Input.GamepadConnected` and `Input.GamepadDisconnected` tell you when players come and go.

## Rebinding keys

The engine reads keys and buttons directly. Named actions, several bindings per action and a rebinding menu come from the [Funke.Input package](/packages/index.html#funkeinput).
