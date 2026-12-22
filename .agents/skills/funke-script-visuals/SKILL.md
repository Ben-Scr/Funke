---
name: funke-script-visuals
description: "Drive what the player sees and hears from Funke C#: sprites, text, cameras, lights, particles, materials, post-processing, graphics settings, Animator and skinned-mesh animation, and audio playback. Use when a script changes a sprite, text or colour, moves or shakes a camera, plays an animation, emits particles or plays a sound."
---

# Visuals, animation and audio from scripts

## Sprites and text

```csharp
using Funke;

public class HitFlash : EntityScript
{
    public Texture? HurtSprite;
    private SpriteRenderer? m_Sprite;
    private TextRenderer? m_Label;
    private float m_Timer;

    public override void OnStart()
    {
        m_Sprite = GetComponent<SpriteRenderer>();
        m_Label = GetComponent<TextRenderer>();
    }

    public void Flash()
    {
        m_Timer = 0.1f;
        if (m_Sprite != null) m_Sprite.Color = Color.Red;
        if (m_Label != null) m_Label.Text = "Ouch";
    }

    public override void OnUpdate()
    {
        if (m_Timer <= 0f) return;
        m_Timer -= Time.DeltaTime;
        if (m_Timer <= 0f && m_Sprite != null) m_Sprite.Color = Color.White;
    }
}
```

- `SpriteRenderer`: `Texture`, `SpriteName` (a slice from the texture's `.meta`; empty means the whole texture), `Color`, `FlipX`, `FlipY`, `SortingLayer`, `SortingOrder`, `PixelsPerUnit`, `FilterMode`, `Material`.
- `TextRenderer`: `Text`, `Font`, `FontSize`, `Color`, `Bold`, `Italic`, `Alignment`, `VerticalAlignment`, `WrapMode`, `LetterSpacing`, `LineSpacing`, `OutlineWidth`, `OutlineColor`, `ShadowOffset`, `ShadowColor`, sorting. `RichText = true` enables `<b>`, `<i>`, `<color=#RRGGBB>`, `<size=48>`; escape literal `<` as `&lt;`.
- Built-in shapes: `Texture.Square`, `Circle`, `Pixel`, `Capsule` and others, for greybox sprites.
- Draw order in 2D is `SortingLayer`, then `SortingOrder`. There is no automatic y-sort.

## Cameras

- `Camera2D.Main` and `Camera3D.Main` return the main camera or null.
- `Camera2D`: `OrthographicSize`, `Zoom`, `ClearColor`, `ScreenToWorld`, `WorldToScreen`, `Frustum` (an `AABB` of the visible world).
- `Camera3D`: `Projection`, `FieldOfView`, `NearClip`, `FarClip`, sky and fog settings, `ScreenPointToRay`, `TryWorldToScreenPoint`.
- Follow helpers that keep their own state: `CameraFollow2D` and `CameraFollow3D` (`Step(target, dt)` returns the smoothed position), and the `CameraFollowRig` component for 3D.
- A camera that follows from its own `OnUpdate` can lag one frame behind its target, because update order is not defined. Follow from an event the target raises after it moved.
- There is no built-in screen shake. Add an offset in the follow script, or use `Camera2D.Shake` from the `Funke.Tween` package.

## Particles

`ParticleSystem2D` and `ParticleSystem3D`: `Play()`, `Pause()`, `Stop()`, `Emit(count)` for a burst, `IsPlaying`, plus `LifeTime`, `Speed`, `EmitOverTime`, `Color`, `Texture`. 3D adds `Restart()`, `Clear()`, `ParticleCount`, shape, gravity and blend settings. For a one-shot effect, instantiate a prefab that holds the system and call `Destroy(lifetime)` on it.

## Materials and post-processing

- `renderer.Material` holds a shared `Material` asset. Setting `material.SetFloat("speed", 2f)` changes it for **every** user and outlives the scene in the editor. Give each independent user its own `.material`, or restore values in `OnDestroy` (`funke-shader-materials`).
- Per-renderer tint without touching the material: `SpriteRenderer.Color`, `MeshRenderer.Color`.
- `PostProcessing2D` on the camera entity exposes value structs. Copy, change, assign back:

```csharp
using Funke;

public class DamageVignette : EntityScript
{
    public override void OnStart()
    {
        var post = GetComponent<PostProcessing2D>();
        if (post == null) return;
        var vignette = post.Vignette;
        vignette.Enabled = true;
        vignette.Intensity = 0.4f;
        post.Vignette = vignette;      // assigning the struct applies it
    }
}
```

Effects: `ColorGrading`, `Vignette`, `ChromaticAberration`, `Grain`, `Bloom`, `LensDistortion`, `Pixelated`, `GaussianBlur`, and `CustomEffects` for shader passes. Changing a field of `post.Vignette` directly does nothing, because the property returns a copy.

- Quality options for a settings menu: `RenderSettings` (`RenderScale`, `ShadowQuality`, `AntiAliasing`, `PostProcessingEnabled`, `TextureQuality`, …). Setters return a `GraphicsApplyStatus`.

## Animation

Keyframe animation is authored in `.anim` clips and `.animctrl` controllers. Scripts set parameters and react to events.

```csharp
using Funke;

public class HeroAnimation : EntityScript
{
    private Animator? m_Animator;

    public override void OnStart() => m_Animator = GetComponent<Animator>();

    public override void OnUpdate()
    {
        if (m_Animator == null) return;
        m_Animator.SetBool("IsRunning", Input.GetAxis().X != 0f);
        if (Input.GetKeyDown(KeyCode.Space)) m_Animator.SetTrigger("Jump");
    }

    public void OnFootstep(string foot) => Print(foot);   // called by an animation event named OnFootstep
}
```

- `SetFloat`, `SetInteger`, `SetBool`, `SetTrigger`, `ResetTrigger`, `HasParameter`; `Play(state, normalizedTime)`, `CrossFade(state, seconds)`; `CurrentStateName`, `NormalizedTime`, `IsInTransition`, `Speed`.
- An animation event calls a **public** method of that name with zero or one parameter on a script of the entity.
- The Animator runs after scripts each frame. A property that a clip animates cannot also be driven from a script; the clip wins.
- 3D models: `SkinnedMeshRenderer.Play(clip, crossFade)`, `Pause`, `Resume`, `Stop`, `ClipNames`, `GetClipLength`, `TryGetBone(name, out position, out forward, out up)` for attachments, `SetMorphWeight(name, weight)` for blend shapes (faces, blinking), `RootMotionDeltaPosition` when root motion is in `Script` mode.
- An unknown parameter or state name logs one warning and does nothing: check the log after wiring.

## Audio

```csharp
using Funke;

public class Sounds : EntityScript
{
    public Audio? Jump;
    public Audio? Explosion;

    public void PlayJump() => Jump?.PlayOneShot(0.8f);

    public void PlayExplosionAt(Vector3 position)
        => Explosion?.PlayOneShotAt(position, volume: 1f, minDistance: 2f, maxDistance: 40f);
}
```

- One-shots: `clip.PlayOneShot(volume)`, `clip.PlayOneShotAt(position, …)`. A controllable one: `AudioOneShot shot = clip.StartOneShot();` then `shot.SetVolume`, `shot.Stop`, `shot.IsActive`.
- Loops and music: an `AudioSource` component with `Audio`, `Loop`, `Volume`, `Pitch`, `Play()`, `Pause()`, `Resume()`, `Stop()`, `IsPlaying`. Positional sound: `Spatial = true` with `MinDistance`, `MaxDistance`, `Rolloff`.
- `Audio.MasterVolume` scales everything. There are no mixer groups in the core; music and effects volume come from your own multiplier or the `Funke.AudioMixer` package.
- Automated test runs are muted by the engine (`Application.IsAutomatedRun`). Verify that a sound was triggered by logging, not by listening.
- Files outside the project: `AudioStream.Open(path)` and `VideoPlayer.Open(path)` (video on Windows, Android, iOS and Web; Web needs MP4 or MOV). Dispose them in `OnDestroy`.

## Debug drawing

`Gizmo` (namespace `Funke.Graphics`) draws lines, boxes, circles, spheres and text for one frame: `Gizmo.Color = Color.Green; Gizmo.DrawLine(a, b);`. It is a development aid, not a rendering feature for players.

Reference: `Github-Docs/Documentation/Engine-Core/Animation.md`, `Engine-Core/3D.md`, `Engine-Core/Spatial-Audio.md`, `Engine-Core/Graphics-Settings.md`.
