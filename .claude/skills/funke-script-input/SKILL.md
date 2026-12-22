---
name: funke-script-input
description: "Read player input in Funke C#: keyboard, mouse, touch, gamepad, device sensors, mouse-to-world conversion in 2D and 3D, and input events. Use when a script reacts to keys, clicks, taps, sticks or tilt, when pointer positions are off, or when adding controller or touch support."
---

# Input

`Funke.Input` is a static class that is polled. The core has no action maps and no rebinding. Named actions, bindings for keyboard, mouse and gamepad, rebinding and per-player slots come from the `Funke.Input` package (`funke-package-input`); use it for any game with remappable controls or local multiplayer.

```csharp
using Funke;

public class PlayerInput : EntityScript
{
    public float Speed = 5f;

    public override void OnUpdate()
    {
        Vector2 move = Input.GetAxis();              // WASD or arrows; else first gamepad's stick or D-pad
        if (Transform2D != null)
            Transform2D.WorldPosition += move * Speed * Time.DeltaTime;

        if (Input.GetKeyDown(KeyCode.Space)) Print("jump");        // this frame only
        if (Input.GetKey(KeyCode.LeftShift)) Print("sprinting");   // while held
        if (Input.GetMouseButtonDown(MouseButton.Left)) Print(Input.MousePosition);
    }
}
```

## Keyboard and mouse

- `GetKey`, `GetKeyDown`, `GetKeyUp`, `GetAnyKey`. `KeyCode` names: `A`…`Z`, `D0`…`D9`, `F1`…, `Space`, `Enter`, `Escape`, `Tab`, `Backspace`, `Left`, `Right`, `Up`, `Down`, `LeftShift`, `LeftControl`, `LeftAlt`, `KP0`…`KP9`.
- `GetMouseButton`, `GetMouseButtonDown`, `GetMouseButtonUp` with `MouseButton.Left`, `Right`, `Middle`, `Button4`…`Button8`.
- `MousePosition` is in pixels of the game view with the origin at the **top left**. `GetMouseDelta()`, `GetScrollWheelDelta()`.
- `GetAxis()` returns −1..1 per axis with Y up positive; `GetAxisRaw()` snaps to −1, 0, 1. It takes no axis name.
- Mouse look: `Cursor.Mode = CursorMode.Locked` and `Cursor.Visible = false`, then read `GetMouseDelta()`.

`OnUpdate` is where `…Down` and `…Up` are reliable. In `OnFixedUpdate` a press can be missed or seen twice; latch it in `OnUpdate` and consume it in the fixed step.

## Pointer to world

```csharp
using Funke;
using Funke.Physics;

public class Picking : EntityScript
{
    public override void OnUpdate()
    {
        if (!Input.GetMouseButtonDown(MouseButton.Left)) return;

        Vector2 world2D = CameraUtility.GetWorldMousePosition2D();          // main Camera2D
        Entity? under = Physics2D.ContainsPoint(world2D);                    // collider at that point

        if (CameraUtility.TryPickMouse3D(out RaycastHit3D hit))              // main Camera3D, colliders
            Print(hit.Entity.Name);

        var ground = new Plane(Vector3.Up, Vector3.Zero);
        if (CameraUtility.TryGetMouseWorldPosition3D(ground, out Vector3 point))
            Print(point);
    }
}
```

For a specific camera use `camera.ScreenToWorld(pos)` (2D) or `camera.TryScreenPointToRay(pos, out ray)` (3D). Prefer the `Try…` variants where a miss is expected. Clicks on UI are handled by the UI itself (`funke-script-ui`); check `UIPointer.HoveredEntity` to ignore world clicks that land on UI.

## Touch

```csharp
using Funke;

public class TouchReader : EntityScript
{
    public override void OnUpdate()
    {
        for (int i = 0; i < Input.TouchCount; i++)
        {
            Touch touch = Input.GetTouch(i);
            if (touch.Phase == TouchPhase.Began) Print($"finger {touch.Id} at {touch.Position}");
        }
    }
}
```

`TouchPhase` is `Began`, `Moved`, `Stationary`, `Ended`. Track a finger by `Touch.Id`, not by index. The first finger also drives the mouse, so single-touch games and UI work with mouse code alone; read touches when two fingers matter at once. `Input.Acceleration` (in g) and `Input.Gyroscope` (rad/s) return zero where the sensor is missing; check `IsAccelerometerAvailable` and `IsGyroscopeAvailable`.

## Gamepad

Up to four pads, index 0 by default: `IsGamepadConnected(i)`, `GetGamepadButton`, `GetGamepadButtonDown`, `GetGamepadButtonUp`, `GetLeftStick(i)`, `GetRightStick(i)`, `GetGamepadTrigger(GamepadAxis.LeftTrigger, i)`, `GetGamepadAxis(axis, i)`. Buttons: `A`, `B`, `X`, `Y`, `LeftBumper`, `RightBumper`, `Back`, `Start`, `Guide`, `LeftThumb`, `RightThumb`, `DPadUp`, `DPadRight`, `DPadDown`, `DPadLeft`. `Input.GamepadDeadzone` sets the stick dead zone. Events `GamepadConnected` and `GamepadDisconnected` carry a `GamepadDevice`.

## Keys the UI also uses

Enter, Space, arrows and gamepad A also drive the focused UI control. After acting on such a press in `OnUpdate`, call `Input.ConsumeKey(key)` or `Input.ConsumeGamepadButton(button, pad)`: the UI ignores it this frame, other scripts still see it. Example in `funke-script-ui`.

## Events

`Input.KeyDown`, `KeyUp`, `CharEntered` (text), `MouseDown`, `MouseUp`, `MouseScroll`, `MouseMove`. They are static: subscribe in `OnEnable` and unsubscribe in `OnDisable`, or handlers pile up across scene loads and Play sessions.

## Limits

- No action maps or rebinding in the core (package `Funke.Input`), and no input recording API. Scripted input for tests comes from input scripts (`funke-cli-testing`).
- No per-key repeat rate; use `CharEntered` for typed text or an `InputField`.
- While the developer console is open, game input is blocked.
- Vibration is `Haptics.Play(...)` and works on Android only (`funke-script-platform`).

Reference: `Funke-ScriptCore/Source/Funke/Core/Input.cs`, `Core/KeyCodes.cs`, `Utility/CameraUtility.cs`.
