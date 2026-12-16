---
name: funke-package-tween
description: "Use the Funke.Tween package from C#: move, rotate, scale, fade and color tweens on transforms, renderers, UI, cameras and audio, easing, loops, sequences, callbacks, shakes and punches. Use when something should animate over time in code (pop-ins, screen fades, hit flashes, bobbing pickups, camera shake, delayed calls) and when a tween does not start, never ends or fights another script."
---

# Funke.Tween

## Install and state

- Published 1.0.0; source 1.0.1 only changes an internal editor event. The API below is the same in both.
- C# only, namespace `Funke.Tween`. No module needed, no setup, no system to register. See `funke-packages-guide` for how to install and how to check that it is enabled.
- Types: static `Tween`, structs `TweenHandle` and `Sequence`, enums `Ease` and `LoopType`.

```csharp
using Funke;
using Funke.Tween;

public class Pickup : EntityScript
{
    public float BobHeight = 0.3f;
    private TweenHandle m_Bob;

    public override void OnStart()
    {
        if (Transform2D == null) return;
        m_Bob = Transform2D.MoveBy(new Vector2(0f, BobHeight), 0.8f)
            .SetEase(Ease.InOutSine)
            .SetLoops(-1, LoopType.Yoyo);
    }

    public void Collect()
    {
        if (Transform2D == null) return;
        m_Bob.Kill();                       // safe on a dead or default handle
        Tween.Sequence()
            .Append(Transform2D.ScaleTo(1.4f, 0.12f).SetEase(Ease.OutBack))
            .Append(Transform2D.ScaleTo(0f, 0.18f).SetEase(Ease.InQuad))
            .AppendCallback(() => Entity.Destroy());
    }
}
```

## Component shortcuts

Every shortcut is an extension method `X(this component, endValue, float duration)` returning `TweenHandle`.

| Component | Methods |
|---|---|
| `Transform2D` | `MoveTo(Vector2)` world, `MoveToX`, `MoveToY`, `MoveBy`, `LocalMoveTo`, `RotateTo(float degrees)` world, `LocalRotateTo`, `RotateBy`, `ScaleTo(Vector2)` or `ScaleTo(float)` |
| `Transform3D` | `MoveTo(Vector3)`, `MoveToX/Y/Z`, `MoveBy`, `RotateTo(Vector3 eulerDegrees)`, `RotateBy`, `ScaleTo(Vector3)` or `ScaleTo(float)` |
| `RectTransform` | `MoveTo` and `MoveBy` (anchored position, UI pixels), `SizeTo(Vector2)`, `RotateTo(float)`, `ScaleTo(Vector2)` or `ScaleTo(float)` |
| `SpriteRenderer`, `TextRenderer`, `MeshRenderer`, `Image` | `ColorTo(Color)`, `FadeTo(float alpha)`; `TextRenderer.FontSizeTo` |
| `DirectionalLight`, `PointLight`, `SpotLight` | `ColorTo`, `IntensityTo` |
| `Camera2D` | `ZoomTo`, `OrthographicSizeTo`, `ClearColorTo`, `Shake(duration, strength = 0.3f, ...)` |
| `Camera3D` | `FieldOfViewTo`, `Shake(duration, strength = 0.2f, ...)` |
| `AudioSource` | `VolumeTo`, `PitchTo` |

Shakes and punches are offsets that settle back to the untouched value:

- `PunchPosition`, `PunchRotation`, `PunchScale(punch, duration, vibrato = 10, elasticity = 1f)` on all three transform types.
- `ShakePosition`, `ShakeRotation`, `ShakeScale(duration, strength, vibrato = 10, ...)` on `Transform2D` and `Transform3D`. `RectTransform` has no `ShakeScale`, and its `PunchScale` takes a `float` only.

## Anything else

| Call | Use |
|---|---|
| `Tween.To(getter, setter, endValue, duration)` | `float`, `Vector2`, `Vector3`, `Vector4`, `Color` with `Func<T>` and `Action<T>` |
| `Tween.Value(from, to, duration, onUpdate)` | `float`, `Vector2`, `Vector3`, `Color`; value only lives in the callback |
| `Tween.Delay(seconds, callback, unscaledTime = false)` | delayed call |
| `Tween.Sequence()` | returns a `Sequence` |
| `Tween.Shake(getter, setter, duration, strength, ...)`, `Tween.Punch(...)` | `float` or `Vector3` |
| `Tween.Kill(target, complete = false)`, `Complete(target)`, `Pause(target)`, `Play(target)`, `IsTweening(target)` | by id, component or entity; the first four return the count |
| `Tween.KillAll(complete = false)`, `PauseAll()`, `PlayAll()` | everything |
| `Tween.DefaultEase`, `GlobalTimeScale`, `AutoUpdate`, `ActiveCount`, `Prewarm()`, `Update(deltaTime, unscaledDeltaTime)` | global settings |
| `component.KillTweens(complete = false)`, `entity.KillTweens(...)` | kill by target |

## Settings and control

All are extension methods on `TweenHandle` and `Sequence` and return the same handle.

| Method | Effect |
|---|---|
| `SetEase(Ease)`, `SetEase(Ease, overshoot)`, `SetEase(Ease, amplitude, period)` | `Linear` plus `In`, `Out`, `InOut` of `Sine Quad Cubic Quart Quint Expo Circ Back Elastic Bounce`. Default `Ease.OutQuad` |
| `SetEase(Func<float, float>)`, `SetEase(Graph)` | own curve from 0 to 1 |
| `SetDelay(seconds)` | start value is read when the delay ends |
| `SetLoops(loops, LoopType.Restart)` | `-1` is endless. `Restart`, `Yoyo` (each direction counts as one loop), `Incremental` |
| `SetUnscaledTime(true)` | ignores `Time.TimeScale` |
| `SetRelative(true)` | end value is an offset |
| `SetTimeScale(x)`, `SetAutoKill(false)` | per-tween speed; keep a finished tween for `Restart()` |
| `SetId(object)`, `SetLink(Entity)` | id for `Tween.Kill(id)`; kill when the entity is destroyed |
| `OnStart`, `OnUpdate`, `OnStepComplete`, `OnComplete`, `OnKill` | `Action` callbacks |
| `Pause()`, `Play()`, `TogglePause()`, `Restart(includeDelay = true)`, `Rewind()`, `Goto(time, andPlay = false)`, `Complete()`, `Kill(complete = false)` | control |

`TweenHandle` members: `IsActive`, `IsPlaying`, `IsComplete`, `Duration`, `Elapsed`, `Progress`, `CompletedLoops`, `From()`, `From(float)`, `From(Vector2)`, `From(Vector3)`, `From(Color)`, `WaitForCompletion()` (returns `WaitUntil` for coroutines, see `funke-script-async`).

`Sequence` members: `Append`, `Prepend`, `Join` (same start as the previous item), `Insert(time, tween)`, `AppendInterval`, `PrependInterval`, `AppendCallback`, `InsertCallback(time, callback)`, `Handle`. A `Sequence` converts implicitly to `TweenHandle`.

```csharp
using Funke;
using Funke.Tween;
using Funke.UI;

public class ScreenFade : EntityScript
{
    public string NextScene = "Level2";
    private Image? m_Overlay;

    public override void OnStart() => m_Overlay = GetComponent<Image>();

    public void FadeOutAndLoad()
    {
        if (m_Overlay == null) return;
        m_Overlay.FadeTo(1f, 0.4f)
            .SetUnscaledTime()              // runs while Time.TimeScale is 0
            .OnComplete(() => SceneManager.LoadScene(NextScene))
            .From(0f);                      // chain From last
    }
}
```

## Rules

- A tween starts on the next frame and updates once per frame, before the scripts' `OnUpdate`. A script that writes the same property every frame overwrites the tween.
- Component shortcuts are linked to their entity: destroying the entity kills the tween without callbacks. `Tween.To` on your own fields is not linked; add `.SetLink(Entity)`.
- Handles are values. After a tween ended or was killed, `IsActive` is false and every call on the handle does nothing. Keep the handle in a field and call `Kill()` before starting a replacement, or two tweens fight over the same property.
- Build a sequence in one go; it cannot be changed after it started. Control its tweens through the sequence only.
- `From(value)` applies immediately, so there is no one-frame flash.
- `Transform2D.RotateTo` and `RotateBy` take degrees. 3D rotation interpolates Euler angles per axis, so `RotateTo(new Vector3(0f, 360f, 0f), 1f)` is a full turn.
- A camera that a follow script positions every frame needs a parent rig; shake the child.
- Stopping Play mode in the editor drops every tween without callbacks.

## Limits

- No path or spline tweens, no text typing tweens, no `int` tweens (use `Tween.Value` with a `float` and round).
- No quaternion or shortest-arc 3D rotation.
- No shortcut for material or shader properties; use `Tween.To`.
- Do not tween the transform of a dynamic rigidbody (`funke-script-physics`).
- Nothing is saved in scenes; every tween is created in code.

Source: Funke-PackageRegistry repository, `packages/Funke.Tween/` (`README.md`, `Source/`).
