---
name: funke-component-postprocessing
description: "Funke screen effects: the Post Processing component (PostProcessing2D) with bloom, color grading, vignette, chromatic aberration, grain, lens distortion, pixelated and gaussian blur plus custom WGSL effects, on 2D and 3D cameras; anti-aliasing (FXAA, MSAA 4x), render scale, post-processing quality and tone mapping from Graphics Settings; costs, tasteful values and mobile limits. Use when adding glow, a mood grade, a retro or pause look, an options menu for graphics, or when an effect does not show, looks overblown or costs too much."
---

# Post-processing and anti-aliasing

## When to use

| Want | Use |
|---|---|
| Neon, magic, lamps, lava that glow into their surroundings | Bloom (plus a real light: skill `funke-component-lights`) |
| A mood: warm sunset, cold night, desaturated horror | Color Grading |
| Darker screen edges, focus on the centre, damage flash | Vignette |
| Retro low-res look | Render Scale + Point upscale filter, or Pixelated (+ Quantize Color) |
| Blurred world behind a pause menu | Gaussian Blur, enabled only while paused |
| Film/VHS texture | Grain, small Chromatic Aberration |
| Jagged 3D edges | MSAA 4x (3D, keeps pixel-art textures sharp) or FXAA (2D and 3D) |
| Anything else (outline, CRT, palette swap) | custom PostProcess material (skill `funke-shader-targets`) |

Never paint a glow halo or a vignette into sprites, UI frames or textures; never fake bloom with stacked transparent quads.

## Composition

- The **Post Processing** component (scene key `PostProcessing2D`, C# `PostProcessing2D`) goes on the **camera entity**: on the `Camera3D` in a 3D game, on the `Camera2D` in a 2D game. The renderer reads it only from the camera's own entity; on any other entity it does nothing.
- One setup per camera. Do not put a second Post Processing on the HUD `Camera2D` of a 3D game.
- Make the configured camera a prefab (or keep it in the scene) and tune values in the Inspector. Gameplay changes (hit flash, underwater, pause blur) live in one `ScreenEffects` script on the camera that reads its strengths from Inspector fields or a Data Asset; other scripts call it (`ScreenEffects.Flash()`), they never write post-processing values themselves.
- Three switches must all be on: the camera's `postProcessing` (Camera2D/Camera3D key, default true), project `graphics.postProcessingEnabled` (default true) and the effect's own `enabled`. The Editor View has its own Post Processing toggle; the Game View shows the real result.
- Screen-space UI is drawn after post-processing and anti-aliasing, so menus stay sharp and unblurred. World-space UI and 2D lighting are part of the scene image and do get the effects.

## Settings

Scene key `PostProcessing2D`; every effect is a nested object, every color is `{ "r", "g", "b", "a" }`. Omitted keys keep the default. Ranges are the Inspector and C# clamps.

| Effect (key) | Field (key) | Default | Range / meaning |
|---|---|---|---|
| Color Grading (`colorGrading`) | `exposure` | 0 | stops, −10..10 |
| | `contrast` / `saturation` | 1 / 1 | 0..4, 1 = neutral; saturation 0 = grey |
| | `temperature` / `tint` | 0 / 0 | −1 cool..1 warm / −1 green..1 magenta |
| | `colorFilter` | white | multiplies the image |
| Vignette (`vignette`) | `color` | black | |
| | `intensity` / `smoothness` / `roundness` | 0.45 / 0.3 / 1 | 0..1; roundness 1 = circle, 0 = follows the aspect |
| | `centerX`, `centerY` | 0.5, 0.5 | screen UV |
| Chromatic Aberration (`chromaticAberration`) | `intensity` | 0.25 | 0..1 |
| Grain (`grain`) | `intensity` / `size` / `colored` | 0.2 / 1 / false | 0..1 / 0.3..3 |
| Bloom (`bloom`) | `threshold` | 0.9 | luminance above which pixels glow, 0..10 |
| | `intensity` | 5 | 0..10 |
| | `scatter` | 0 | 0..1, widens the glow (× 1..11) |
| | `taps` | 80 | 7..500, glow radius: about `taps / 2 × (1 + 10 × scatter)` screen pixels (capped by quality, below) |
| | `tint` | white | |
| Lens Distortion (`lensDistortion`) | `intensity` / `scale` / `centerX,Y` | 0 / 1 / 0.5 | −1 pincushion..1 barrel / 0.5..1.5 |
| Pixelated (`pixelated`) | `blockSize` | 8 | 1..64 **screen** pixels per block |
| | `quantizeColor` / `paletteSteps` | false / 256 | 2..256 levels per channel |
| Gaussian Blur (`gaussianBlur`) | `radius` / `taps` | 0 / 50 | 0..1 / 7..500 |
| Custom (`customEffects`) | list of PostProcess material GUID strings | none | up to 16, run in order; `disabledEffects` bitmask |

Order: Bloom → Color Grading → Gaussian Blur → Lens Distortion → Chromatic Aberration → Vignette → Grain → Pixelated → custom effects. Every effect object needs `"enabled": true`; a defaulted effect is off.

## Bloom: 3D vs 2D

- **3D**: lit surfaces are tone-mapped (ACES) before post-processing, so even a lit emissive material rarely passes the default threshold. What blooms are **unlit** materials with emissive colour (`"lit": false`, `emissiveIntensity` 2 or more) and very bright highlights. Glowing objects: unlit emissive material for the glowing part, plus a PointLight child for the light it throws.
- **3D with `"hdrSceneColor": true`** (project.json `graphics`, `RenderSettings.HdrSceneColor`): bloom follows real brightness, so strong lit or emissive surfaces glow more than white walls. `threshold` below 1 picks the same pixels, above 1 counts in multiples of white; lower `intensity` when bright things flood the image.
- **2D**: sprite colours stay at or below 1, so the 3D threshold of 0.9 catches almost nothing. Use threshold 0.6–0.7 and keep the floor and background darker than the things that should glow.
- Defaults (intensity 5, scatter 0) give a tight, strong halo. For a soft glow lower intensity and raise scatter.

## Recipes (checked in the runtime)

| Look | Values |
|---|---|
| 3D neon / lamps at night | bloom `threshold 0.9, intensity 1, scatter 0.3, taps 33`; neon material `lit false`, emissive (0.1, 0.9, 1) × 2 |
| 2D neon / glowing pickups | bloom `threshold 0.6, intensity 1.5, scatter 0.4, taps 33` |
| Subtle vignette | `intensity 0.25–0.3, smoothness 0.4, roundness 1` (0.3 with roundness 0.6 is already a heavy oval) |
| Warm day grade (3D) | colorGrading `contrast 1.1, saturation 1.15, temperature 0.1` |
| Cold, muted night | colorGrading `contrast 1.15, saturation 0.6, temperature -0.3`, colorFilter (0.9, 0.95, 1) |
| Pause background | gaussianBlur `radius 0.3, taps 33`, enabled only while paused |
| Retro 3D low-res | `project.json` `"graphics": { "renderScale": 0.25, "upscaleFilter": "Point" }` (resolution-independent, also cheaper) |
| Retro 2D filter | pixelated `blockSize 4–8, quantizeColor true, paletteSteps 16`, grain `0.15` |

- Chromatic aberration 0.15 already fringes every sprite edge on screen; 0.05–0.1 for a hint, more only as a short hit effect.
- Pixelated `blockSize` is in screen pixels: 4 is chunky at 720p and barely visible at 1440p. For a fixed virtual resolution use Render Scale with the Point filter.
- Pixel-art games: leave FXAA off (it softens texel edges); MSAA 4x keeps 3D pixel-art textures crisp.

```json
"PostProcessing2D": {
  "bloom":    { "enabled": true, "threshold": 0.9, "intensity": 1.0, "scatter": 0.3, "taps": 33, "tint": { "r": 1, "g": 1, "b": 1, "a": 1 } },
  "vignette": { "enabled": true, "color": { "r": 0, "g": 0, "b": 0, "a": 1 }, "intensity": 0.3, "smoothness": 0.4, "roundness": 1, "centerX": 0.5, "centerY": 0.5 }
}
```

## Anti-aliasing and graphics settings

Project defaults in `project.json` → `graphics` (Project Settings → Graphics), runtime changes through `RenderSettings`:

| Setting | Key | Default | Notes |
|---|---|---|---|
| Anti-Aliasing | `antiAliasing` | `Off` | `FXAA`: one screen pass on the 2D and 3D scene image, softens texture edges a little. `MSAA4x`: 3D geometry edges only, textures untouched, 2D sprites not smoothed; ~63 MiB extra at 1080p |
| Anti-Aliasing Quality | `antiAliasingQuality` | `High` | FXAA only; Low is cheapest |
| Post-Processing | `postProcessingEnabled` | true | master switch for camera effects |
| Post-Processing Quality | `postProcessingQuality` | `High` | caps bloom/blur taps: Low 11, Medium 33, High 500 |
| Render Scale / Upscale Filter | `renderScale`, `upscaleFilter` | 1, `Linear` | 0.25–1; scales the scene image (3D included), UI stays full resolution |
| Exposure / Tone Mapping | `exposure`, `toneMapping` | 1, `ACES` | 3D lit materials only |

Runtime changes are not saved: store the player's choice (PlayerPrefs) and apply it at start.

## C#

```csharp
public sealed class ScreenEffects : EntityScript   // on the camera entity
{
    public Color HitColor = new Color(0.6f, 0f, 0f, 1f);
    public float HitIntensity = 0.5f;
    private PostProcessing2D? m_Post;
    private float m_BaseVignette;

    public override void OnStart()
    {
        m_Post = GetComponent<PostProcessing2D>();
        if (m_Post != null) m_BaseVignette = m_Post.Vignette.Intensity;
    }

    public void Flash()
    {
        if (m_Post == null) return;
        var v = m_Post.Vignette;      // value struct: copy, change, assign back
        v.Enabled = true;
        v.Color = HitColor;
        v.Intensity = HitIntensity;
        m_Post.Vignette = v;          // fade back to m_BaseVignette over a few frames
    }
}
```

- Effects: `ColorGrading`, `Vignette`, `ChromaticAberration`, `Grain`, `Bloom`, `LensDistortion`, `Pixelated`, `GaussianBlur` (structs with `Enabled` and the fields above, plus `…Settings.Default`), `CustomEffects` (`CustomEffect(materialId, enabled)` array: read, edit, assign). `post.Bloom.Intensity = 2` does not compile (the property returns a copy); always assign the whole struct.
- `Camera2D.PostProcessingEnabled`, `Camera3D.PostProcessingEnabled`.
- `RenderSettings.SetAntiAliasing(AntiAliasingMode.MSAA4x)` (returns `GraphicsApplyStatus`), `AntiAliasingQuality`, `PostProcessingEnabled`, `PostProcessingQuality`, `RenderScale`, `UpscaleFilter`, `Exposure`, `ToneMapping`, `Get()`/`Apply()`/`ResetToDefaults()`.
- Check a member before using it: `funke api show PostProcessing2D` (exit 1 = it does not exist).

## Costs

- Any enabled effect, FXAA or Render Scale below 1 makes the scene render into an RGBA16F intermediate first.
- Color grading, vignette, chromatic aberration, grain and lens distortion share one composite pass: a typical bloom + grade + vignette stack is bloom's passes plus one full-screen pass.
- Bloom: a threshold pass at half resolution, then two blur passes. Wide glows are blurred at a quarter resolution or less, so a large `scatter` or `taps` stays smooth and costs no more than a small one.
- Gaussian Blur: two passes (the first at half resolution), at most 33 taps per direction. Pixelated: its own pass. Each custom effect: one pass.
- FXAA: one pass. MSAA 4x: multisampled colour and depth targets, memory and bandwidth heavy.
- Phones start with automatic lighter values (MSAA, AO, SSR, indirect light, volumetric fog, soft shadows and HDR off, Post-Processing Quality Low); override them with `mobileGraphics` in `project.json` (same keys as `graphics`). A game menu that applies its own preset at startup replaces them.
- Mobile: Post-Processing Quality Medium or Low, bloom `taps` ≤ 33, no permanent Gaussian Blur, no MSAA on low-end devices, FXAA Low or off, Render Scale 0.75 on high-DPI phones. Offer these in the game's graphics menu and measure on the device.

## Common mistakes

- Post Processing on a separate "Effects" entity instead of the camera: nothing happens.
- Effect object without `"enabled": true`, or the camera's `postProcessing: false`.
- 2D bloom with the 3D threshold 0.9: no glow. 3D lit emissive expected to bloom: tone mapping keeps it under the threshold; use an unlit emissive material.
- Bloom at the default intensity 5 on a bright scene: everything washes out; start at 1.
- Vignette, grain and chromatic aberration all on at high values: muddy picture and unreadable edges.
- Post values hard-coded in several scripts; one owner script on the camera with Inspector values instead.
- FXAA on pixel art; MSAA expected to smooth 2D sprites.

Exact keys: `funke schema scene` (`PostProcessing2D`, `Camera2D.postProcessing`, `Camera3D.postProcessing`). Docs: `Github-Docs/Documentation/Engine-Core/Graphics-Settings.md`, `3D.md` (Rendering), `Custom-Shaders.md`. Related skills: `funke-component-lights`, `funke-shader-targets`, `funke-script-visuals`, `funke-rendering` (engine internals).
