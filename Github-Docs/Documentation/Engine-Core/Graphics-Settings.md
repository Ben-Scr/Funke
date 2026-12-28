# Graphics Settings

Graphics settings trade image quality for speed: render scale, post-processing, particles, shadows, lights, ambient occlusion, indirect light, texture quality, anisotropic filtering, anti-aliasing and the update rate of distant animations. A project sets its defaults in **Project Settings → Graphics**; a game changes them at runtime through `RenderSettings`, for example from its own options menu.

For browser exports, see [Web rendering support and limits](Web-Rendering.md) for tested effects, required camera settings and readback limits.

## Where the defaults live

The editor writes the settings to the `graphics` object in `project.json`. Keys you leave out use their default, so older projects keep working.

```json
{
  "graphics": {
    "renderScale": 1.0,
    "upscaleFilter": "Linear",
    "postProcessingEnabled": true,
    "postProcessingQuality": "High",
    "particleQuality": "High",
    "shadowQuality": "Medium",
    "shadowDistance": 40.0,
    "shadowCascades": 1,
    "softShadows": "High",
    "volumetricFog": "High",
    "hdrSceneColor": false,
    "maxLights": 16,
    "exposure": 1.0,
    "toneMapping": "ACES",
    "ambientOcclusion": "Off",
    "ambientOcclusionRadius": 1.0,
    "ambientOcclusionIntensity": 1.0,
    "screenSpaceReflections": "Off",
    "indirectDiffuse": "Off",
    "indirectDiffuseIntensity": 1.0,
    "indirectDiffuseRadius": 5.0,
    "textureQuality": "Full",
    "anisotropicFiltering": "X16",
    "antiAliasing": "Off",
    "antiAliasingQuality": "High",
    "animationDistanceRate": false,
    "animationHalfRateDistance": 20.0,
    "animationQuarterRateDistance": 40.0
  }
}
```

Settings with a fixed set of values are stored by name. An unknown name falls back to the default; a value of the wrong type (a number where a name belongs) makes the project fail to load with a message naming the key.

| Setting | Values (default **bold**) | Applies to |
|---|---|---|
| Render Scale | 0.25 – **1.0** | 2D scene resolution; screen-space UI and gizmos stay at full resolution |
| Upscale Filter | Point, **Linear** | how a reduced Render Scale is stretched to the screen |
| Post-Processing | **on**, off | the camera's Post Processing effects (bloom, color grading, …) |
| Post-Processing Quality | Low, Medium, **High** | blur and bloom sample counts |
| Particle Quality | Off, Low, Medium, **High** | share of 2D and 3D particles drawn |
| Shadow Quality | Off, Low (1024), **Medium (2048)**, High (4096) | 3D shadow map size; point/spot light shadow tiles are a quarter of it ([Point and spot light shadows](3D.md#point-and-spot-light-shadows)) |
| Shadow Distance | 1 – 1000, **40** | 3D shadow range in world units |
| Shadow Cascades | **1** – 4 | 3D: shadow maps the Shadow Distance is split into; see [Shadow cascades](#shadow-cascades) |
| Soft Shadows (`softShadows`) | Off, Low, **High** | 3D: filter quality for a sun with an Angular Size; no effect without one; see [Soft sun shadows](3D.md#soft-sun-shadows) |
| Volumetric Fog (`volumetricFog`) | Off, Low, **High** | 3D: quality of the fog of cameras that have Volumetric Fog; see [Volumetric fog](3D.md#volumetric-fog) |
| HDR Scene Color (`hdrSceneColor`) | true, **false** | 3D: bloom, reflections and indirect light use the real brightness of light above white; see [HDR scene color](3D.md#hdr-scene-color) |
| Max Lights | 1 – 64, **16** | 3D lights per frame |
| Exposure | 0.01 – 16, **1** | 3D brightness before tone mapping |
| Tone Mapping | None, Reinhard, **ACES** | 3D |
| Ambient Occlusion | **Off**, Low, High | 3D: darkens ambient and sky light in creases and contact points; see [Ambient occlusion](3D.md#ambient-occlusion) |
| AO Radius | 0.05 – 10, **1** | 3D: world units within which geometry occludes a point |
| AO Intensity | 0 – 4, **1** | 3D: exponent on the occlusion; 1 is physically based |
| Indirect Light (`indirectDiffuse`) | **Off**, Low, High | 3D: light bounced from lit surfaces on screen onto shaded ones; see [Indirect light](3D.md#indirect-light) |
| Indirect Intensity | 0 – 4, **1** | 3D: multiplier on the bounced light |
| Indirect Radius | 0.25 – 50, **5** | 3D: world units a ray travels to find a lit surface |
| Screen-Space Reflections | **Off**, Low, High | 3D: glossy opaque standard-material surfaces reflect what is on screen; see [Reflections](3D.md#reflections) |
| Texture Quality | **Full**, Half, Quarter | scene textures that are not Point-filtered (2D and 3D) |
| Anisotropic Filtering | Off, 2x, 4x, 8x, **16x** | textures filtered Trilinear or Anisotropic |
| Anti-Aliasing | **Off**, FXAA, MSAA4x | FXAA: the 2D and 3D scene image; MSAA4x: edges of 3D geometry |
| Anti-Aliasing Quality | Low, Medium, **High** | FXAA search length and edge sensitivity |
| Animation › Distance Rate | **off**, on | Animators and Skinned Mesh Renderers whose Distance Rate is Project Setting |
| Animation › Half Rate From | 0 – 100000, **20** | world units from the camera from which they update every 2nd frame |
| Animation › Quarter Rate From | 0 – 100000, **40** | world units from the camera from which they update every 4th frame |

## Phones and tablets

The `graphics` settings are what PCs, the editor and the Web use. Android and iOS games start with the same settings, minus the effects that cost a phone GPU the most. Nothing is ever raised:

| Setting | On phones and tablets |
|---|---|
| Anti-Aliasing | MSAA4x becomes Off; FXAA stays |
| Post-Processing Quality | Low |
| Shadow Quality | at most Medium |
| Shadow Cascades | 1 |
| Soft Shadows, Volumetric Fog, Ambient Occlusion, Indirect Light, Screen-Space Reflections | Off |
| HDR Scene Color | off |
| Anisotropic Filtering | at most 2x |

Everything else, such as Render Scale, Shadow Distance, Max Lights and Exposure, follows `graphics`.

To choose your own values, turn on **Project Settings → Graphics → Phones → Custom Phone Settings**. The editor then stores a second block, and later changes to `graphics` no longer affect phones. Written by hand, the block may hold only the keys you want to change; the others keep the values from the table:

```json
{
  "mobileGraphics": {
    "antiAliasing": "FXAA",
    "volumetricFog": "Low",
    "renderScale": 0.8
  }
}
```

It takes the same keys as `graphics`. An empty `mobileGraphics` object means the automatic values.

`RenderSettings.Get()` returns the phone values on a phone, and `RenderSettings.ResetToDefaults()` goes back to them. A game that applies its own quality level at startup replaces them, so its options menu needs a lighter default on phones (`Engine.Platform`), or it should start from `RenderSettings.Get()`.

## Shadow cascades

One shadow map has to cover the whole **Shadow Distance**. At 40 units that is sharp enough. At a few hundred units its texels are larger than small objects, so nearby shadows turn into smears or disappear. **Shadow Cascades** splits the distance into 2 to 4 maps: the near ones cover little ground and are sharp, the far ones cover the rest.

| Cascades | Each cascade ends at (share of Shadow Distance) | Map size per cascade |
|---|---|---|
| **1** | 100 % | the Shadow Quality's size (the single map) |
| 2 | 25 %, 100 % | half the Shadow Quality's size |
| 3 | 10 %, 30 %, 100 % | half the Shadow Quality's size |
| 4 | 6.7 %, 20 %, 46.7 %, 100 % | half the Shadow Quality's size |

- A cascade is chosen by the distance from the camera, not by view depth. The borders are spheres around the camera and do not move when the camera turns.
- The last tenth of each cascade blends into the next one. The last cascade fades out at the Shadow Distance, like the single map.
- All cascades share one texture: two sit side by side, three or four in a 2×2 grid. That texture is never larger than the single map, so cascades do not need more memory. The price is the far end: the last cascade covers the full distance at half the resolution.
- Every cascade is snapped to its own texel grid in world space, so shadows do not shimmer while the camera moves or turns. This also holds far from the world origin.
- Casters outside the camera view still cast into every cascade they reach, and all cascades capture casters equally far towards the light.
- Custom mesh shaders and `sampleSunVisibility` in custom post effects use the cascades without changes.

Cost: each cascade draws the shadow casters inside its volume again, so shadow draws and GPU time grow with the count, but by less than the count. Measured on 9 December 2026 (Radeon RX 7800 XT, Direct3D 12, a 2,673-entity scene with casters spread over a 300-unit Shadow Distance, 240 frames, two alternating runs each, 1440p):

| Cascades | Shadow pass, GPU | Shadow pass, CPU | Mesh pass, GPU |
|---|---|---|---|
| 1 | 0.08 – 0.09 ms | 0.026 – 0.032 ms | 0.29 – 0.34 ms |
| 2 | 0.09 – 0.14 ms | 0.038 – 0.043 ms | 0.27 – 0.33 ms |
| 4 | 0.15 – 0.19 ms | 0.054 – 0.058 ms | 0.26 – 0.33 ms |

The ranges cover Medium and High Shadow Quality, which did not differ measurably here. Four cascades roughly doubled the shadow pass; the extra sampling in the blend bands did not show in the mesh pass. In a second test scene with 578 casters, shadow triangles per frame went from 6,936 (one map) to 8,112 (two cascades) and 11,412 (four). The GPU timer resolves about 0.066 ms, so treat the GPU columns as approximate, and measure on your target device: phones pay more for extra passes than a desktop card.

Keep 1 for small levels and short shadow distances. Use 3 or 4 when Shadow Distance is above roughly 100 units and small objects near the camera need shadows.

## Texture quality

**Half** and **Quarter** make every scene texture skip its top one or two mip levels: a 1024 px texture is sampled at most at 512 px or 256 px. Distant surfaces look the same as before, close-up ones get softer, and the GPU reads less texture memory. The textures themselves stay loaded at full size, so the setting does not lower video memory use and switching back is instant.

What it never touches:

- **Point-filtered textures.** Pixel art keeps every texel crisp at every setting.
- **UI.** Images, text and UI materials keep full resolution.
- **Textures of custom post-processing effects** (LUTs, noise), which are data rather than surface detail.

A texture's filter is its import setting (the `.meta` file, or the texture's Inspector). A data texture on a mesh or sprite material that must keep full detail can use Point filtering.

## Anisotropic filtering

Floors, roads and walls seen at a grazing angle blur with plain trilinear filtering. Anisotropic filtering takes more samples along the stretched direction and keeps them sharp. **Anisotropic Filtering** sets the sample limit for all textures filtered **Trilinear** or **Anisotropic**; at **Off** both behave like plain trilinear filtering. **Bilinear** and **Point** textures are not affected, so a texture needs the Trilinear or Anisotropic filter to benefit. The cost is small on desktop GPUs and noticeable on older phones, which is why games usually offer the setting in their options menu.

## Anti-aliasing

**FXAA** (fast approximate anti-aliasing) smooths the stair-steps along the edges of meshes, rotated sprites and lines in one extra screen pass. It runs on the scene image before the camera's post-processing effects. Screen-space UI and overlays are drawn afterwards and stay sharp; [world-space UI](World-Space-UI.md) is part of the scene pass and receives its effects. FXAA is available on desktop, Android and Web.

Because FXAA only sees the final image, it also softens hard color edges inside textures a little, which shows most on pixel art. Pixel-art games often leave it off or offer it as an option. **Low** finds fewer edges and is the cheapest; **High** follows long, shallow edges further.

**MSAA 4x** (multisample anti-aliasing, `MSAA4x` in `project.json` and C#) draws the 3D scene with four coverage samples per pixel and averages them. It smooths the silhouettes and seams of meshes, 3D particles and 3D lines, but each pixel's color is still computed once from the texture, so a pixel inside a surface stays exactly as it is without anti-aliasing: Point-filtered textures (pixel art, voxel worlds) keep every texel crisp. That makes it the choice for 3D pixel-art games. What it does not smooth:

- **2D sprites.** They are drawn after the 3D scene and keep their edges; 2D games use FXAA.
- **Cut-out texels.** Leaves or grass whose transparent texels a shader discards keep hard edges.
- **Shading inside a surface**, such as sharp specular highlights.

Custom shaders that pick an atlas tile from the UV need a small margin under MSAA, see [Custom Shaders › Mesh3D](Custom-Shaders.md#mesh3d).

MSAA 4x uses multisampled WebGPU color and depth targets. It costs memory and bandwidth: the four-sample color and depth attachments alone take about 63 MiB at 1920×1080 with four-byte formats, before resolve targets and other buffers. Measure its cost on the target device. **Anti-Aliasing Quality** only applies to FXAA.

The scene is drawn and resolved in one render pass, so phone GPUs can keep the samples in tile memory. Volumetric fog, screen-space reflections, indirect light, weighted-blended surfaces, soft particles and shaders with `@sceneInputs` read the scene in between; each makes the samples go through memory and costs more on phones with MSAA than without. On a Pixel 9a (23 December 2026, 2424 × 1080, those screen effects off), MSAA 4x added about 8 to 10 ms per frame in three of four example games. That is why phones start without it; offer it as an option.

In the editor, the Game View shows anti-aliasing as the game will. The Editor View shows it when its **Post Processing** toggle is on.

## Animation distance rate

With **Distance Rate** on, Animators and Skinned Mesh Renderers far from the game camera update every 2nd frame from **Half Rate From** and every 4th frame from **Quarter Rate From**; the skipped time is added to their next update, so they keep their tempo. It applies to components whose own **Distance Rate** is **Project Setting** (the default); **Off** and **Custom** on a component override it. The benefit depends on the number of distant animated objects and the cost of their animation. See [Animation › Culling and distance rate](Animation.md#culling-and-distance-rate).

## Changing settings at runtime

`RenderSettings` changes take effect at the start of the next frame; texture samplers are rebuilt then, without reloading any texture. Call it from the main thread (any script callback).

```csharp
using Funke;

public class GraphicsOptions : EntityScript
{
    public void ApplyLowPreset()
    {
        RenderSettings.TextureQuality = TextureQualityLevel.Half;
        RenderSettings.AnisotropicFiltering = AnisotropicFilteringLevel.X2;
        RenderSettings.AntiAliasing = AntiAliasingMode.Off;
        RenderSettings.ShadowQuality = ShadowQualityLevel.Low;
    }

    public void ToggleAntiAliasing()
    {
        // MSAA keeps pixel-art textures sharp in a 3D game; FXAA would soften them.
        GraphicsApplyStatus status = RenderSettings.SetAntiAliasing(
            RenderSettings.AntiAliasing == AntiAliasingMode.Off ? AntiAliasingMode.MSAA4x : AntiAliasingMode.Off);
        if (status != GraphicsApplyStatus.Applied)
            Log.Warn($"Anti-aliasing not changed: {status}");
    }
}
```

Every setting is a property (`RenderSettings.TextureQuality = …`). To see whether a change was accepted, use its `Set…` method where there is one (`SetTextureQuality`, `SetAnisotropicFiltering`, `SetAntiAliasing`, `SetAntiAliasingQuality`, `SetRenderScale`, …) or `RenderSettings.Apply(settings)`; both return a `GraphicsApplyStatus`:

| `GraphicsApplyStatus` | Meaning |
|---|---|
| `Applied` | queued for the next frame |
| `Unchanged` | the value was already set |
| `NotInitialized` / `ShuttingDown` | no running application |
| `WrongThread` | called from a worker thread |

Out-of-range values are clamped (a cast like `(AnisotropicFilteringLevel)99` becomes `X16`). `RenderSettings.Get()` returns all settings as a `GraphicsSettings` struct and `RenderSettings.Apply(settings)` sets them in one call; `RenderSettings.ResetToDefaults()` goes back to the project's values. Runtime changes are not saved: store the player's choice yourself (for example with `PlayerPrefs`) and apply it when the game starts.

The animation distance rate has the properties `RenderSettings.AnimationDistanceRateEnabled`, `AnimationHalfRateDistance` and `AnimationQuarterRateDistance`. Ambient occlusion has `RenderSettings.AmbientOcclusion` (`AmbientOcclusionQualityLevel.Off`, `Low`, `High`), `AmbientOcclusionRadius` and `AmbientOcclusionIntensity`. Indirect light has `RenderSettings.IndirectDiffuse` (`IndirectDiffuseQualityLevel.Off`, `Low`, `High`), `IndirectDiffuseIntensity` and `IndirectDiffuseRadius`. Reflections and soft shadows have `RenderSettings.ScreenSpaceReflections` (`ScreenSpaceReflectionsQualityLevel.Off`, `Low`, `High`) and `RenderSettings.SoftShadows` (`SoftShadowsQualityLevel.Off`, `Low`, `High`).

C++ has the same API in `Graphics/RenderSettings.hpp` (`RenderSettings::SetTextureQuality(TextureQualityLevel::Half)`, `RenderSettings::SetAnimationDistanceRateEnabled(true)` and so on).
