---
name: funke-component-animation
description: "The Funke Animator component and its assets: .anim clips, .animctrl controllers with parameters, states, transitions, blend trees and layers, sprite flip-book clips, animation events, culling mode and distance rate, and when to use Animator, SkinnedMeshRenderer clips, Funke.Tween or particles. Also covers the removed SpriteAnimator2D. Use when something in a Funke game should move, bob, spin, flash or flip through frames, when writing .anim or .animctrl files, or when an animation does not play or a track is skipped."
---

# Animator and animation

## Which tool

| Motion | Use |
|---|---|
| A looping prop motion: bobbing pickup, spinning fan, swinging sign, blinking light, pulsing color | `Animator` with one looping `.anim` in `clipAsset`, no controller |
| Sprite flip-book (walk cycle, coin spin, explosion frames) | `Animator` + `.anim` with a discrete `SpriteRenderer.Texture` track over sheet slices |
| A character or object with states (idle, run, jump, open/closed door) | `Animator` with an `.animctrl` controller; scripts only set parameters |
| A rigged glTF model (skeletal clips) | `SkinnedMeshRenderer` plays the model's clips; an `Animator` controller can drive it with model clips. Renderer settings and root motion: `funke-component-renderers` |
| UI motion: panels sliding in, button pop, fades, number count-ups | package `Funke.Tween` (`funke-package-tween`) |
| One-off code-driven motion with a computed target (move to a clicked point, camera to a target) | `Funke.Tween` |
| Fire, smoke, sparks, dust, trails, debris | particle systems (`funke-component-particles`), never frames baked into a mesh or texture |
| Physical motion (falling, bouncing, swinging on a rope) | physics bodies and joints (`funke-component-physics`, `funke-component-joints`) |

**`SpriteAnimator2D` no longer exists.** It was removed with its system and C# API (CHANGELOG, "Sprite animation cleanup"). Old scenes and prefabs that still contain a `"SpriteAnimator2D"` key still load, but nothing animates; the loader logs one warning and `funke validate` lists every entity that has it. Convert it to an `Animator` with a flip-book clip (below). Scripts that call `GetComponent<SpriteAnimator2D>()` no longer compile.

## Composition

- The `Animator` sits on the root of what it animates. Tracks reach children by name path (`"Arm/Hand"`), so one clip animates a whole hierarchy. Renaming, moving or deleting a child breaks its tracks: the Animator skips them, and the editor and `funke validate` name the clip and path. Siblings on an animated path need different names; otherwise only the first one moves, also with a warning.
- Clips and controllers are shared assets. Ten coin prefabs use one `Spin.anim`; enemy variants use one controller. Never write one `.anim` per instance. Per-instance differences go into prefab overrides (`"Overrides": { "Animator.speed": 0.5 }`).
- An animated prop is a prefab: renderer, `Animator` and clip assigned once, placed many times.
- Do not move transforms from `OnUpdate` for motion that repeats (bobbing, spinning, swinging, flashing). That is a clip. Scripts decide *when* (set a parameter, trigger), the controller decides *how*.
- Footsteps, hit frames and sounds that match the motion are animation events on the clip, not timers in a script.
- Speeds, durations and thresholds are Inspector values on the Animator, the controller or a Data Asset, not constants in code.
- A property animated by a clip cannot also be written by a script: the Animator runs after scripts each frame and wins. Animate a parent and move the child from code, or the other way round.

## Animator settings

Scene key `Animator`.

| Inspector | Key | Default | Meaning |
|---|---|---|---|
| Controller | `controllerAsset` | none | `.animctrl` GUID (decimal string). Wins over Clip. |
| Clip | `clipAsset` | none | `.anim` GUID played on its own (looping per its `loop`) when there is no controller. |
| Speed | `speed` | `1` | Playback multiplier; 0 freezes the pose. |
| Update Mode | `updateMode` | `0` | `0` Normal (follows `Time.TimeScale`), `1` Unscaled Time (keeps playing in a pause menu), `2` Fixed (steps with physics). |
| Apply In Edit Mode | `applyInEditMode` | `false` | Editor preview without Play; saving never stores animated values. |
| Culling Mode | `cullingMode` | `0` | Outside the game camera's view: `0` Always Animate, `1` Cull Pose (clock, transitions and events run, no pose), `2` Cull Completely (pauses). |
| Distance Rate | `distanceRate` | `0` | `0` Project Setting, `1` Off, `2` Custom. Far animators update every 2nd / 4th frame; skipped time is added to the next update. Ignored in Fixed mode. |
| Half Rate From | `halfRateDistance` | `20` | With Custom: world units from the camera for every 2nd frame. |
| Quarter Rate From | `quarterRateDistance` | `40` | With Custom: every 4th frame. |

Culling and distance rate pay off with many animated characters. Keep Always Animate for animations that matter off screen (a platform a body stands on, an Animator that moves the camera).

## Clip files (`.anim`)

A flip-book (asset kind `AnimationClip`, `.meta` from `funke assets guid <file>`):

```json
{
  "type": "AnimationClip", "version": 1,
  "length": 0.8, "loop": true, "sampleRate": 10,
  "tracks": [
    { "path": "", "component": "SpriteRenderer", "property": "Texture",
      "discrete": [ { "t": 0,   "v": "14979087063587052061|slice|blink_0" },
                    { "t": 0.2, "v": "14979087063587052061|slice|blink_1" },
                    { "t": 0.4, "v": "14979087063587052061|slice|blink_2" },
                    { "t": 0.6, "v": "14979087063587052061|slice|blink_3" } ] }
  ]
}
```

A curve clip with a child track and an event:

```json
{
  "type": "AnimationClip", "version": 1, "length": 1.0, "loop": true, "sampleRate": 60,
  "tracks": [
    { "path": "", "component": "Transform2D", "property": "Rotation",
      "keys": [ { "t": 0, "v": 0 }, { "t": 1, "v": 360 } ] },
    { "path": "Eye", "component": "SpriteRenderer", "property": "Color.r",
      "keys": [ { "t": 0, "v": 0 }, { "t": 0.5, "v": 1, "interp": "bezier" }, { "t": 1, "v": 0 } ] }
  ],
  "events": [ { "t": 0.5, "function": "OnFootstep", "argument": "left" } ]
}
```

- `component` is the serialized component name (`Transform2D`, `Transform3D`, `RectTransform2D`, `SpriteRenderer`, `MeshRenderer`, `Image`, `PointLight`, ...). `property` is the Inspector property name with `.x/.y/.z/.w` or `.r/.g/.b/.a` for one channel (`Position.y`, `Scale.x`, `Color.a`).
- Rotation tracks are in **degrees** (`Transform2D.Rotation` 0 → 360 is one turn), although scene JSON stores `Transform2D.rotation` in radians. Rotation tracks may add `"rotationMode": "shortestAngle"` or `"quaternion"`.
- `interp`: `linear` (default), `step`, `bezier` (`in`/`out` tangents, default flat).
- Assets, text and enums use `discrete` keys. A sprite slice is `"<texture GUID>|slice|<slice name>"` on the `Texture` property; there is no `SpriteName` property. Slice a sheet with `funke sprite slice <png> --count 4x1 --name walk`.
- Events call a public method of that name on the scripts of the Animator's entity, with no parameter or one `string`/`int`/`float`/`bool`. They fire on every loop.
- **C# script fields as tracks:** `"component"` is the script class (`"Pulse"`, `"Game.Pulse"` or `"type:Game.Pulse"`; a bare name matches any namespace), `"property"` a public or `[ShowInEditor]` field (`float`, `int`, `bool`, `Vector2/3/4`, `Color`), e.g. `{ "path": "", "component": "Pulse", "property": "Glow", "keys": [...] }`. The track binds once the script instance exists (also children enabled later, spawned prefabs, hot reload). Before the 2026-12-16 fix these tracks were skipped with `no component or C# script 'Pulse'`; that warning now means the script really is not on that entity.

## Controller files (`.animctrl`)

```json
{
  "type": "AnimatorController", "version": 1,
  "parameters": [ { "name": "IsRunning", "type": "bool", "default": false }, { "name": "Jump", "type": "trigger" } ],
  "states": [ { "name": "Idle", "clip": "<Idle.anim GUID>", "speed": 1, "position": [0, 0] },
              { "name": "Run",  "clip": "<Run.anim GUID>", "loop": "loop", "position": [260, 0] },
              { "name": "Jump", "clip": "<Jump.anim GUID>", "loop": "once", "position": [260, 160] } ],
  "defaultState": "Idle",
  "transitions": [
    { "from": "Idle", "to": "Run", "conditions": [ { "parameter": "IsRunning", "mode": "if" } ], "hasExitTime": false, "duration": 0.2 },
    { "from": "Run", "to": "Idle", "conditions": [ { "parameter": "IsRunning", "mode": "ifNot" } ], "hasExitTime": false, "duration": 0.2 },
    { "fromAny": true, "to": "Jump", "conditions": [ { "parameter": "Jump", "mode": "if" } ], "duration": 0.1 },
    { "from": "Jump", "to": "Idle", "hasExitTime": true, "exitTime": 1, "duration": 0.1 }
  ]
}
```

- Parameter `type`: `float`, `int`, `bool`, `trigger`. Condition `mode`: `greater`, `less`, `equals`, `notEquals` (with `threshold`), `if`, `ifNot`. All conditions of a transition must hold.
- State `loop`: `clip` (default), `loop`, `once`. `exitTime` is in clip lengths; `duration` is the crossfade in seconds.
- Blend trees (1D), layers with masks and model clips (`"modelClip": "Run"`) are described in `Github-Docs/Documentation/Engine-Core/Animation.md`; controllers with them are `"version": 2`.
- `funke validate` reports a transition to a missing state, a condition on a missing parameter and an Animator whose `controllerAsset` is not a `.animctrl`. It does not check track property names; a typo shows up at runtime as a `[Animator] ... skips track` warning.

## C# API

```csharp
using Funke;

public class Door : EntityScript
{
    private Animator? m_Animator;

    public override void OnStart() => m_Animator = GetComponent<Animator>();

    public void SetOpen(bool open) => m_Animator?.SetBool("Open", open);

    public void OnDoorShut() => Print("shut");   // animation event on the Close clip
}
```

- Parameters: `SetFloat/GetFloat`, `SetInteger/GetInteger`, `SetBool/GetBool`, `SetTrigger`, `ResetTrigger`, `HasParameter`. A wrong name logs one warning.
- State: `Play(state, normalizedTime)`, `CrossFade(state, seconds)`, `CurrentStateName`, `NextStateName`, `NormalizedTime`, `IsInTransition`, `TransitionProgress` (base layer).
- Fields: `Controller` (`AnimatorController?`), `Clip` (`AnimationClip?`), `Speed`, `CullingMode`, `DistanceRate`, `HalfRateDistance`, `QuarterRateDistance`. Update Mode has no C# property; set it in the Inspector.
- `public AnimatorController? Skin;` fields are asset slots in the Inspector, so a script can swap controllers per skin.
- Check names with `funke api show Animator`. Scripted use: `funke-script-visuals`.

## Verify

`scripts\dev\Run.ps1 -App Runtime -Project <dir> -ScreenshotAt 1s,2s` and compare the shots; log state from a script (`m_Animator.CurrentStateName`, `NormalizedTime`) and read `bin-int\_agent\run\Runtime.log` for `[Animator]` warnings. In the editor, **Tools > Animation** and **Tools > Animator** show the live state in Play mode.

## Common mistakes

| Symptom | Cause |
|---|---|
| Nothing animates, no warning | Component is the removed `SpriteAnimator2D` (warned since 2026-12-16); or `clipAsset`/`controllerAsset` written as a number instead of a GUID string; or `speed` 0. |
| `[Animator] ... skips track X.Y` | Child renamed, wrong component name, property typo, or a C# script field track (see above). |
| Flip-book shows the whole sheet | Discrete value is a bare texture GUID; use `<GUID>|slice|<name>`. |
| Object barely rotates | Rotation keys written in radians (6.28 = 6.28 degrees); tracks are degrees. |
| A value stays where the old state left it | Properties only the previous state animated keep their last value after a transition; key them in every state that should reset them. |
| Trigger fires late or twice | Triggers stay set until a transition consumes them; `ResetTrigger` when the action was cancelled. |
| Script position writes are ignored | The clip animates the same property and runs after scripts. |
| Every instance has its own `.anim` copy | Share one clip; use prefab overrides for speed. |
| Particles or glow frames baked into a mesh or sprite sheet | Use a particle system child; animate only what the object itself does. |

Exact keys and types: `funke schema scene` (entity property `Animator`). Full reference: `Github-Docs/Documentation/Engine-Core/Animation.md`. Animation craft: `game-animation`, `game-animation-2d`, `game-animation-3d`.
