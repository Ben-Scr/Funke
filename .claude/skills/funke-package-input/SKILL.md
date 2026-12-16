---
name: funke-package-input
description: "Use the Funke.Input package (namespace Funke.InputActions) from C#: named button, axis and vector actions in action maps, keyboard, mouse and gamepad bindings, gameplay and menu contexts, per-player controller slots, interactive rebinding and saved binding overrides. Use when a game needs remappable controls, the same action from keyboard and gamepad, or local multiplayer input, and when an action never fires or a rebind is not kept."
---

# Funke.Input

## Install and state

- Package name `Funke.Input`, namespace `Funke.InputActions`. In code, `Funke.Input` is the engine's own static input class (`funke-script-input`), which the package reads.
- Published 0.1.0: maps and actions defined in code, bindings, rebinding, saved overrides. This is the part documented in the tables below and it is the same in both versions.
- Source 0.2.0 is not published and needs a current engine build. Its additions are in the last section. Check `version` in `Packages/Funke.Input/funke-package.lua` (`funke-packages-guide`).
- C# only, no module needed.

## Maps and actions

| Member | Meaning |
|---|---|
| `new InputActionMap(string name, IInputSource? source = null)` | a context such as "Gameplay" or "UI"; starts disabled |
| `map.AddButton(name)`, `AddAxis(name)`, `AddVector2(name)` | return `InputAction` |
| `map[name]`, `map.FindAction(name)`, `map.Actions` | lookup |
| `map.Enable(bool suppressHeldButtons = true)`, `map.Disable()`, `map.Enabled` | |
| `map.Update()` | samples once per input frame; reading any action does this too |
| `map.Gamepad` | controller slot 0 to 3, default 0 |
| `map.KeyboardMouseEnabled` | false makes the map read the controller only |
| `map.ResetBindings()`, `map.Dispose()` | |
| `map.SaveBindingOverrides(profile = "default")`, `LoadBindingOverrides(profile)`, `DeleteSavedBindingOverrides(profile)` | player rebinding storage |
| `SaveBindingOverridesToJson()`, `TryLoadBindingOverridesFromJson(json, out error)` | own storage |

`InputAction`:

| Member | Meaning |
|---|---|
| `IsPressed`, `WasPressed`, `WasReleased` | button state and edges of the current frame |
| `ReadValue()` | `float`: buttons 0 or 1, axes signed |
| `ReadVector2()` | for `AddVector2` actions |
| `Name`, `Type`, `Map`, `Bindings`, `BindingCount` | |
| `Bind(KeyCode)`, `Bind(MouseButton)`, `Bind(GamepadButton)`, `Bind(InputBinding)` | chainable |
| `BindKeys(negative, positive)` | axis from two keys |
| `Bind2D(up, down, left, right)`, `BindWASD()`, `BindArrows()`, `BindDPad()` | vector from keys or D-pad, diagonals normalized |
| `BindLeftStick(deadzone = 0.2f)`, `BindRightStick(deadzone = 0.2f)` | radial deadzone, Y up |
| `BindMouseDelta(sensitivity = 1f, invertY = false)`, `BindMouseWheel(scale = 1f)` | pixel delta, not normalized |
| `OverrideBinding(index, binding)`, `ResetBinding(index)`, `ResetBindings()`, `HasBindingOverride(index)` | |
| `Rebind(bindingIndex = 0, part = InputBindingPart.Whole, options = null)` | returns `RebindOperation` |

`InputBinding` is an immutable record with factories such as `InputBinding.Key`, `Button`, `Axis(GamepadAxis, deadzone = 0.2f, scale = 1f)`, `Keys2D`, and the property `DisplayName` for button prompts.

## Example

```csharp
using Funke;
using Funke.InputActions;

public class PlayerControls : EntityScript
{
    public float Speed = 5f;

    private InputActionMap? m_Gameplay;
    private InputAction? m_Move, m_Jump, m_Fire;
    private RebindOperation? m_Rebind;
    private bool m_JumpQueued;

    public override void OnStart()
    {
        m_Gameplay = new InputActionMap("Gameplay");
        m_Move = m_Gameplay.AddVector2("Move").BindWASD().BindArrows().BindLeftStick();
        m_Jump = m_Gameplay.AddButton("Jump").Bind(KeyCode.Space).Bind(GamepadButton.A);
        m_Fire = m_Gameplay.AddButton("Fire").Bind(MouseButton.Left)
            .Bind(InputBinding.Axis(GamepadAxis.RightTrigger));
        m_Gameplay.LoadBindingOverrides();          // after all defaults are defined
        m_Gameplay.Enable();
    }

    public override void OnUpdate()
    {
        if (m_Gameplay == null || m_Move == null || m_Jump == null || m_Fire == null) return;
        m_Gameplay.Update();                        // also advances a running rebind

        if (m_Rebind != null)
        {
            if (!m_Rebind.IsFinished) return;
            if (m_Rebind.Status == RebindStatus.Completed) m_Gameplay.SaveBindingOverrides();
            m_Rebind = null;
            return;
        }

        if (Transform2D != null) Transform2D.Position += m_Move.ReadVector2() * (Speed * Time.DeltaTime);
        if (m_Jump.WasPressed) m_JumpQueued = true; // latch the edge for the fixed step
        if (m_Fire.IsPressed) Log.Info("firing");
    }

    public override void OnFixedUpdate()
    {
        if (!m_JumpQueued) return;
        m_JumpQueued = false;
        Log.Info("jump");
    }

    // Call from a settings button. The label afterwards: m_Jump.Bindings[0].DisplayName
    public void RebindJump() => m_Rebind = m_Jump?.Rebind(0, options: new RebindOptions { Devices = RebindDevices.KeyboardMouse });

    public override void OnDestroy() => m_Gameplay?.Dispose();
}
```

## Rebinding

- `action.Rebind(...)` waits for the next control and replaces the binding. Keep calling `map.Update()`.
- `RebindOperation`: `Status` (`RebindStatus.Waiting`, `Completed`, `Canceled`, `TimedOut`), `IsFinished`, `Result`, `Cancel()`.
- `RebindOptions`: `TimeoutSeconds` (10), `CancelKey` (`KeyCode.Escape`), `Devices` (`RebindDevices.Any`, `KeyboardMouse`, `Gamepad`), `AxisThreshold` (0.75).
- One direction of a key composite: `move.Rebind(0, InputBindingPart.Up)`; also `Down`, `Left`, `Right`, `Negative`, `Positive`.
- The whole map is suppressed during a capture. A cancelled or timed out capture keeps the old binding.

## Rules

- Maps start disabled. Nothing is read until `Enable()`.
- There are no events or callbacks. Poll in `OnUpdate` every frame. `WasPressed` and `WasReleased` are true for one rendered frame; latch them in `OnUpdate` for `OnFixedUpdate`.
- Enabled maps are independent. They do not consume keys or have priorities. Disable the gameplay map yourself while a menu is open.
- `Enable()` ignores buttons already held until they are released.
- With several active bindings the strongest magnitude wins; values are not added.
- Local players: one map per player, with `Gamepad = 1` and `KeyboardMouseEnabled = false` for the second.
- Call `LoadBindingOverrides` after all default bindings exist. Renaming a map or action orphans saved overrides.
- Rebinding does not reject conflicts. Two actions may end up on the same key.
- Dispose maps in `OnDestroy`.

## Limits

- No touch, sensor or on-screen stick as a binding kind. `InputBindingKind` has only `Key`, `MouseButton`, `GamepadButton`, `GamepadAxis`, `KeysAxis`, `Keys2D`, `GamepadStick`, `GamepadDPad`, `MouseDelta`, `MouseWheel`. Read touch with the engine `Input` class.
- In 0.1.0: no modifier keys on bindings, no priorities between maps, no tap or hold detection, no event queue.
- No input recording or replay. At most four controllers (slots 0 to 3).

## Source only (0.2.0)

Not in 0.1.0. Read the package `README.md` before use.

| Type | Purpose |
|---|---|
| `InputActionDataAsset`, `InputActionSet` | maps authored under Tools, Input, Input Actions and exported as a Data Asset; `asset.CreateInstance()`, `set.EnableMap(name, exclusive = true)`, `set.Update()` |
| `InputEventBuffer` | queues press and release events for `OnFixedUpdate`: `ConsumeOnce(out InputActionEvent)` |
| `InputInteraction` | `InputInteractionKind.Tap` or `Hold` with a duration; `WasStarted`, `WasPerformed`, `WasCanceled` |
| `InputBindingConflicts.Find(...)` | lists bindings sharing a control |
| `PlayerInputManager`, `InputPlayer` | join on press, device assignment, unplug handling |
| `InputActionRouter` | `Add(map, priority = 0, consume = true)`, `Update()`: maps with priorities that consume shared controls |
| `InputModifiers`, `TouchGestureAdapter` | modifier keys; tap, drag and pinch gestures (`Poll()`), separate from actions |

Source: Funke-PackageRegistry repository, `packages/Funke.Input/` (`README.md`, `Source/`, `Examples/`).
