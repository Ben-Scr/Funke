---
name: funke-component-cameras
description: "Funke camera components: Camera2D, Camera3D and CameraFollowRig. Projection, orthographic size and zoom, field of view, near and far clip planes and z-fighting, clear color, sky and fog, post-processing hookup, following a player with the rig or a script, screen shake, split screen and overlay cameras, portrait and landscape. Use when adding or tuning a camera, when the view is wrong, flickers, jitters, shows the wrong area on phones, or when surfaces z-fight."
---

# Cameras

## Which camera

| Need | Use |
|---|---|
| 2D game, side or top view | `Camera2D` on an entity with `Transform2D` |
| 3D game | `Camera3D` on an entity with `Transform3D`; it looks down local -Z |
| 3D third-person follow or orbit with no camera logic of your own | `CameraFollowRig` on the `Camera3D` entity |
| Follow with shake, look-ahead, dead zone, or any 2D follow | a script with `CameraFollow2D` / `CameraFollow3D` |
| 2D sprite HUD over a 3D world | a second camera, a `Camera2D` with a transparent output (below) |

- Main 2D camera: the first enabled `Camera2D` with a `Transform2D`. If a scene has no `Camera2D` and no `Camera3D`, the engine adds a runtime "Main Camera" `Camera2D`. A scene with a `Camera3D` gets none.
- Main 3D camera: the first enabled `Camera3D` of the loaded scenes. It also carries the audio listener.

## Composition

- The camera is its own root entity, not a child of the player. It follows by rig or script. A camera parented to the player inherits every rotation and bump and is destroyed with the player.
- Only one owner writes a camera's transform: the rig, or one script. Two writers fight and jitter.
- The camera entity holds the camera, its `PostProcessing2D` and its follow logic. HUD and menus are UI (`funke-component-ui-widgets`), not children of the camera.
- Follow targets, offsets, damping and shake strength are Inspector fields or Data Assets, and the camera setup is part of a prefab or the gameplay scene.

## Camera2D

| Setting (scene key) | Default | Meaning |
|---|---|---|
| Orthographic size (`orthoSize`) | 5 | Half the visible height in world units; the width follows the aspect ratio |
| Zoom (`zoom`) | 1 | Multiplies the half height: 2 shows twice as much (zooms out), 0.5 zooms in |
| Clear color (`clearR`, `clearG`, `clearB`, `clearA`) | 0.1, 0.1, 0.1, 1 | Background |
| Post processing (`postProcessing`) | true | This camera's `PostProcessing2D` effects |
| Output (`output`) | full screen | Split screen and layers, below |

Position and rotation come from the entity's `Transform2D`. 2D draw order is `sortLayer`, then `sortOrder`, then entity order; z does not exist. Checked: `orthoSize` 5 at 1920x1080 shows 10 units high; `zoom` 2 halves every sprite on screen.

## Camera3D

| Setting (scene key) | Default | Meaning |
|---|---|---|
| Projection (`projection`) | 0 Perspective | 1 Orthographic |
| Field of view (`fov`) | 60 | Vertical, degrees, clamped 1-179 |
| Orthographic size (`orthoSize`) | 5 | Half height in world units (orthographic only) |
| Near / far clip (`near`, `far`) | 0.1 / 1000 | World units; near is at least 0.0001 |
| Background (`background`) | 0 Skybox | 1 SolidColor with `clearColor {r,g,b,a}`. Always write `"background": 0` for a sky: a `clearColor` without `background` loads as SolidColor |
| Sky (`skyTop`, `skyHorizon`, `skyGround`, `sunSize` 2, `skyAmbient` 0.5) | blue gradient | Procedural sky; the sun disc points along the main DirectionalLight |
| Skybox material (`skyboxMaterial`) | none | `.material` with a `Skybox` shader; `ambientFromSkybox` lights from it |
| Environment lighting (`environmentLighting`, `environmentMap`, `environmentIntensity` 1, `environmentRotation` 0, `environmentRefreshInterval` 0) | off | Image-based ambient + roughness-blurred reflections from an equirectangular map (`.hdr` = linear HDR) or, without a map, the captured sky / skybox material; replaces the `skyAmbient` gradient. Refresh (s) only for skies animated by `globals.time` |
| Fog (`fog`, `fogColor`, `fogStart` 40, `fogEnd` 160) | off | Distance fog; match `fogColor` to `skyHorizon` |
| Volumetric fog (`volumetricFog`, `volumetricColor`, `volumetricDensity` 0.03, `volumetricHeight` 0, `volumetricHeightFalloff` 0, `volumetricAnisotropy` 0.5, `volumetricLightIntensity` 1, `volumetricAmbient` 0.25, `volumetricDistance` 64) | off | Sun shafts and lamp glow, shadowed. Density 0.02–0.05 for dusty air; falloff ~0.3 for ground mist; ambient ~0.1 indoors. The sun needs `castShadows`. Transparent things get the fog behind them. ~0.7 ms desktop 1440p |
| Post processing (`postProcessing`) | true | Written only when false |

### Near, far and z-fighting

The 3D depth buffer is 24-bit (`Depth24PlusStencil8`) with a standard, non-reversed 0-1 range and a `Less` test. Precision piles up next to the near plane, so the near plane decides how far away two close surfaces can still be told apart.

- Set `near` as large as the game allows: 0.1-0.3 for a first-person or third-person camera, 0.5-1 for strategy or top-down views. Set `far` only as far as the level needs and hide the end with fog.
- Keep `far / near` at about 10,000 or below. Checked with split screen: two planes 1 cm apart, `near` 0.0001 / `far` 100000 showed the lower plane over the whole view and lost the sky gradient; `near` 0.5 / `far` 500 drew them correctly.
- Surfaces that share a plane flicker at any setting. Fix the content: leave a few centimetres between a road and the ground, a decal and its wall, or merge them into one surface in Blender.
- Huge worlds: keep coordinates near the origin (`Github-Docs/Documentation/Engine-Core/Coordinate-Precision.md`) instead of pushing `far`.

## Post-processing

Add `PostProcessing2D` to the camera entity (2D or 3D). It runs when the camera's `postProcessing` is true and the project setting `graphics.postProcessingEnabled` allows it. Effects and keys: `funke-component-postprocessing`.

## Following

### CameraFollowRig (3D only, on the Camera3D entity)

| Setting (scene key) | Default | Meaning |
|---|---|---|
| Target (`target`) | none | Entity uuid as a string; needs a `Transform3D` |
| Offset (`offsetX/Y/Z`) | 0, 2, 5 | World-space offset from the target; ignored with Orbit. It does not turn with the target |
| Damping (`damping`) | 8 | Convergence rate per second; 0 snaps |
| Orbit (`orbit`) | false | Use Yaw/Pitch/Distance instead of Offset |
| Yaw (`yaw`) | 0 | Degrees about +Y; 0 puts the camera on the target's +Z side looking toward -Z |
| Pitch (`pitch`) | -15 | Degrees, clamped to +/-89; the camera's X rotation. **Negative is above the target looking down.** (Engines before 2026-12-16 defaulted to 15, below the target.) |
| Distance (`distance`) | 5 | Orbit radius |
| Look at target (`lookAtTarget`) | true | Aims -Z at the target's pivot |

Checked: orbit with `pitch` -30 shows the target from above; `pitch` 30 put the camera under the ground plane. The rig runs only in Play mode, after all scripts (pre-render), so it never lags its target. It snaps on the first frame and on a target change; call `Reset()` after teleporting the target. It does not avoid walls. It overwrites the camera's position every frame and its rotation with Look At Target, so shake written to that transform is lost.

### Script follow

```csharp
using Funke;

public class FollowCamera3D : EntityScript   // on an unparented Camera3D entity without a rig
{
    public Entity? Target;
    public Vector3 AimOffset = new Vector3(0f, 1.2f, 0f);
    public float Yaw = 0f;
    public float Pitch = -25f;               // negative = above
    public float Distance = 8f;
    public float Damping = 8f;
    public float ShakeDecay = 3f;

    private readonly CameraFollow3D m_Follow = new();
    private float m_Shake;

    public void Shake(float strength) => m_Shake = Mathf.Max(m_Shake, strength);

    public override void OnUpdate()
    {
        Transform3D? target = Target?.Transform3D;
        if (target == null || Transform3D == null) return;
        m_Follow.Damping = Damping;
        Vector3 aim = target.WorldPosition + AimOffset;
        Vector3 position = m_Follow.StepOrbit(aim, Yaw, Pitch, Distance, Time.DeltaTime);
        Transform3D.WorldRotation = m_Follow.LookAt(aim);
        if (m_Shake > 0f)                    // added after Step, so the smoothing never sees it
        {
            position += new Vector3(ParallelRandom.NextFloat(-1f, 1f), ParallelRandom.NextFloat(-1f, 1f), 0f) * m_Shake;
            m_Shake = Mathf.Max(0f, m_Shake - ShakeDecay * Time.DeltaTime);
        }
        Transform3D.Position = position;     // world space only because the camera has no parent
    }
}
```

Checked in the runtime. The 2D version is the same with `CameraFollow2D.Step(target.WorldPosition, dt)`, `Offset` and `Transform2D.WorldPosition`. Call `m_Follow.Reset()` after a teleport. Script update order is not defined: a target moved by physics with interpolation (default on) is already at its drawn pose. For a target moved by another script, have that script call the camera after it moves. The `Funke.Tween` package also has `Camera2D.Shake` and `Camera3D.Shake` (`funke-package-tween`). A FOV kick (`Camera3D.FieldOfView`) works together with the rig.

## Multiple cameras

`output` on `Camera2D` and `Camera3D`: `target` (0 Automatic, 1 Screen, 2 Texture), `x`, `y`, `width`, `height` (0-1 from the top left), `order` (lower draws first), `clear` (0 Background, 1 Transparent).

```json
"Camera3D": { "near": 0.3, "far": 300, "background": 0,
  "output": { "target": 1, "x": 0, "y": 0, "width": 0.5, "height": 1, "order": 0 } }
```

- Split screen: each camera gets `target` 1 and its own rectangle. Checked with two side-by-side 3D cameras.
- Once any enabled camera uses Screen or Texture, only explicit outputs render; up to eight. Uncovered screen stays black.
- Sprite HUD over 3D: a `Camera2D` with `target` 1, a higher `order` and `clear` 1. Screen-space UI needs no camera.
- Picking in multi-view games: `Camera2D.AtScreenPoint` / `Camera3D.AtScreenPoint`, then that camera's conversion methods.
- Extra views cost a full render each. Switch views by enabling/disabling camera entities, not by creating cameras.

## Portrait and landscape

`Camera2D` keeps the visible height; a portrait phone sees a narrow strip. `Camera3D` field of view is vertical, so portrait also loses width. Fit what must stay visible:

```csharp
public class FitWidth2D : EntityScript       // keep HalfWidth world units visible left and right
{
    public float HalfWidth = 5f;
    private Camera2D? m_Camera;
    public override void OnStart() => m_Camera = GetComponent<Camera2D>();
    public override void OnUpdate()
    {
        if (m_Camera != null) m_Camera.OrthographicSize = HalfWidth / Application.AspectRatio;
    }
}
```

For 3D, convert a horizontal FOV: `vertical = 2 * atan(tan(h / 2) / Application.AspectRatio)` in degrees, capped (about 80), or pull the camera back on `AspectRatio < 1`. `Application.AspectRatio` is the whole game surface; with split screen use the camera's `PixelRect`. Test both orientations (`Run.ps1` screenshots, `funke editor play --size 1080x2400`).

## C#

- `Camera2D`: `Main`, `OrthographicSize`, `Zoom`, `ClearColor` (`Vector4`), `PostProcessingEnabled`, `Output`, `PixelRect`, `ViewportSize`, `Frustum`, `ScreenToWorld`, `WorldToScreen`, `TryWorldToScreenPoint`, `TryScreenToWorldPoint`, `AtScreenPoint`.
- `Camera3D`: `Main`, `Projection`, `FieldOfView`, `OrthographicSize`, `NearClip`, `FarClip`, `Background`, `ClearColor`, sky and fog properties, `SkyboxMaterial`, `Output`, `ScreenPointToRay`, `TryScreenPointToRay`, `TryWorldToScreenPoint`, `TryScreenToWorldPoint`, `AtScreenPoint`.
- `CameraFollowRig`: `Target` (`Entity?`), `Offset`, `Damping`, `Orbit`, `Yaw`, `Pitch`, `Distance`, `LookAtTarget`, `Reset()`.
- `CameraFollow2D` / `CameraFollow3D`: `Offset`, `Damping`, `Step`, `StepOrbit` (3D), `LookAt` (3D), `Reset`, `Position`, `IsInitialized`.

## Common mistakes

- `near` 0.001 or smaller "to avoid clipping": everything far away z-fights. Raise `near`, shorten `far`.
- Positive `pitch` on the rig expecting a view from above.
- A follow script and a `CameraFollowRig` on the same camera, or the camera parented to the player.
- Screen shake written to a rig-driven camera transform.
- `zoom` 2 expecting a closer view.
- Missing `"background": 0` with a `clearColor`, giving a flat color instead of the sky.
- A sprite HUD in a 3D scene with no `Camera2D` (none is created when a `Camera3D` exists).
- Several cameras with outputs left on Automatic, expecting split screen.
- Layout tuned only at 16:9 landscape; check portrait phones.

Exact keys and types: `funke schema scene`. Docs: `Github-Docs/Documentation/Engine-Core/3D.md` (sky, fog, split screen), `Camera-Follow.md`, `Graphics-Settings.md`.
