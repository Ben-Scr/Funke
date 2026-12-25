---
name: funke-component-lights
description: "Funke light components: 3D DirectionalLight, PointLight and SpotLight (color, intensity, range, cone angles, ambient, shadows, shadow quality and cascades, light budget) and 2D lighting from the package Funke.Lighting2D (Light2D, AmbientLight2D, ShadowOccluder2D, Light Receiver 2D, light layers, emission, soft shadows, normal maps). Use when lighting a scene, building a lamp, torch, sun or night scene, when deciding between a light and colour painted into a texture, or when lights are missing, too dark, without shadows or too expensive."
---

# Lights

## When to use what

| Need | 3D | 2D |
|---|---|---|
| Sun or moon over the whole level | one `DirectionalLight` | `AmbientLight2D` (no directional light in 2D) |
| Lamp, torch, campfire, glowing pickup | `PointLight` on a child entity | `Light2D` on a child entity |
| Flashlight, stage light, street lamp cone | `SpotLight` | `Light2D` (no cones in 2D) |
| Base brightness of shadowed areas | `DirectionalLight.ambient` + camera `skyAmbient` | `AmbientLight2D` |
| Walls and props that block light | any `MeshRenderer` with `castShadows` | `ShadowOccluder2D` |
| A surface that glows by itself | emissive material **and** a light next to it | `Light Receiver 2D` with `emission` **and** a `Light2D` |
| The glow halo around bright things | bloom, skill `funke-component-postprocessing` | same |

Emissive colour only brightens the surface itself; it lights nothing around it. A neon sign, lava or a lamp bulb needs the emissive look plus a light that reaches the surroundings.

## Composition

- A light is a component on its own child entity named after its role. Lamp prefab: `StreetLamp` root (Transform3D, logic, switch script) → `Pole` mesh → `Head` mesh (emissive material) → `Light` (PointLight). Torch: root → `Stick` → `Flame` (mesh or sprite, plus a `Flame` particle system child) → `Light` → `Crackle` AudioSource. An entity holds at most one light component.
- Every reusable lit object is a prefab. Instances override only what differs (`"Overrides": { "PointLight.intensity": 8 }`).
- Never fake light: do not paint light pools, glow halos or rim light into textures when the game has dynamic lights, and do not stack emissive geometry to "look lit". A light pool painted onto a floor texture stays when the lamp is switched off, moves with the floor and ignores shadows.
- Paint into textures only what lighting cannot do: material colour, small baked ambient occlusion in creases, stylised shading in a game that deliberately has no dynamic lights (flat pixel art without Lighting2D).
- Light values are Inspector values (or Data Asset values for a day/night table), not constants in code. A script that flickers a torch reads its base intensity from the component at `OnStart` and varies around it.
- Housing meshes around a point light should not cast shadows (`castShadows: false` on the lamp head, lantern glass). A light directly above its own pole casts the pole's top as a dark disc on the ground; offset the light (an arm) or turn off `castShadows` on the pole.

## 3D lights (Funke.3D)

Lighting is PBR in linear space: colours are sRGB in the file and converted. Point and spot lights fall off with the inverse square of the distance, windowed to exactly zero at `range`, so intensity is "brightness about one unit away"; a light 4 units above the ground needs an intensity around 10 to 15. A scene with no light component at all gets a default light from above.

| Component (key) | Field | Key | Default | Notes |
|---|---|---|---|---|
| DirectionalLight | Color | `color` {r,g,b,a} | 1, 0.96, 0.9 | Shines along the entity's −Z. `rotX -40` = afternoon sun |
| | Intensity | `intensity` | 1 | No falloff |
| | Ambient | `ambient` {r,g,b,a} | 0.22, 0.24, 0.28 | Flat light everywhere; only the **main** (first enabled) light's ambient counts |
| | Cast Shadows | `castShadows` | true | Only the main directional light casts shadows |
| | Angular Size | `angularSize` | 0 (0–20°) | Above 0, sun shadows are sharp at the caster and softer with distance. 0.53 = real sun, 1–2 = haze |
| PointLight | Color / Intensity / Range | `color`, `intensity`, `range` | white, 4, 10 | Range in world units |
| | Cast Shadows | `castShadows` | false | Takes 6 of 8 local shadow tiles |
| | Shadow Bias | `shadowBias` | 1 | Raise against acne, lower when shadows detach |
| | Shadow Near Plane | `shadowNearPlane` | 0.1 | Keep below the distance to the nearest caster |
| SpotLight | Color / Intensity / Range | `color`, `intensity`, `range` | white, 6, 15 | Cone along the entity's −Z |
| | Inner / Outer Angle | `innerAngle`, `outerAngle` | 20°, 30° | Half angles: full inside inner, zero at outer |
| | Shadows | `castShadows`, `shadowBias`, `shadowNearPlane` | false, 1, 0.1 | 1 local tile; shadows cover the cone up to 80° |

Sky ambient: a `Camera3D` with `background: 0` (Skybox) adds hemispheric light from `skyTop`/`skyHorizon`/`skyGround`, scaled by `skyAmbient` (default 0.5); `background: 1` (Solid Color) turns it off. `ambientFromSkybox: true` takes it from a skybox material. `environmentLighting: true` on the camera replaces this gradient with image-based lighting from the captured sky or an `environmentMap` panorama: reflections on metals/glossy materials blurred by roughness (about 0.2 ms GPU per recapture on desktop, recaptured only when sky, sun or material change). Night scenes need dark sky colours, otherwise the sky ambient keeps everything lit.

Project-wide settings (`project.json` → `graphics`, or `RenderSettings` in C#):

| Setting | Key | Default | Effect |
|---|---|---|---|
| Max Lights | `maxLights` | 16 (1–64) | Lights per frame: directional first, then the point/spot lights whose range is closest to the camera. Extra lights switch off by distance, which pops |
| Shadow Quality | `shadowQuality` | `Medium` | Off, Low 1024, Medium 2048, High 4096 sun map; point/spot tiles are a quarter (256/512/1024) |
| Shadow Distance | `shadowDistance` | 40 | Sun shadow range from the camera; fades out at the end |
| Shadow Cascades | `shadowCascades` | 1 (1–4) | Use 3–4 when Shadow Distance is above ~100 and small nearby objects need sharp shadows |
| HDR Scene Color | `hdrSceneColor` | `false` | true: bloom, SSR and indirect light use the real brightness above white; image without them unchanged |
| Volumetric Fog | `volumetricFog` | `High` | Off/Low/High quality for cameras with `volumetricFog: true` (sun shafts, lamp glow); no effect without one |
| Soft Shadows | `softShadows` | `High` | Off/Low/High quality for a sun with `angularSize` > 0; no effect without one. Desktop 1440p with MSAA 4x: about +0.8 ms Low, +1.4 ms High |
| Exposure / Tone Mapping | `exposure`, `toneMapping` | 1, `ACES` | Brightness of lit results; unlit materials and the sky ignore them |
| Ambient Occlusion | `ambientOcclusion`, `ambientOcclusionRadius`, `ambientOcclusionIntensity` | `Off`, 1, 1 | Low/High darken ambient and sky light in pits, creases and contact points (direct light unchanged). Desktop High ≈ 0.25 ms at 1080p; about 3 ms GPU per frame on a Pixel 9a at either level, so offer it as an option on phones |
| Indirect Light | `indirectDiffuse`, `indirectDiffuseIntensity`, `indirectDiffuseRadius` | `Off`, 1, 5 | Low/High add one bounce of light from lit surfaces on screen (sunlit sand warms a pit's shaded side, a red wall tints the ground in its shadow). Screen-space: off-screen or hidden surfaces bounce nothing. Desktop 1080p ≈ 0.25 ms Low, 0.5 ms High; combine with Ambient Occlusion, which removes the blocked sky light |
| Screen-Space Reflections | `screenSpaceReflections` | `Off` | Low/High: glossy (roughness < 0.6) opaque standard-material surfaces reflect what is on screen; misses keep the sky/environment reflection. ≈ 0.5 ms at 1440p desktop, ≈ 3 ms GPU per frame on a Pixel 9a. C#: `RenderSettings.ScreenSpaceReflections`. For water and mirrors use a Planar Reflection component and an `@reflection` shader (`funke-shader-targets`). For mirrors in rooms add a `ReflectionProbe` component |

These settings only know what is on screen. For rooms, arcades and glowing objects add a `LightProbeVolume` entity around them: its probes give lit meshes the sky and bounced light that really reaches them (indoors gets dark, a sunlit wall tints the room). Fit `boxSize*` to the walls, keep at least two probes across a room, give small rooms their own box with higher `priority`, and call `LightProbeVolume.Capture()` after lights or walls change. For web and phones, store the settled probes with the console commands `lightprobes.live` and, ten seconds after the scene loaded, `lightprobes.bake` (desktop player), and bake again after changing lights or walls: otherwise every scene load captures them for many seconds. Sampling them is not measured on phones; fields in `Github-Docs/Documentation/Engine-Core/3D.md`.

Local shadow budget: each view has 8 tiles, enough for one shadowed point light and two shadowed spot lights. Further shadow-casting lights render unshadowed (console warning). Give shadows to the one or two lights the player looks at; decorative lights stay unshadowed.

## 2D lights (package Funke.Lighting2D)

Not built in. `funke package add Funke.Lighting2D` installs registry release 0.1.1: `Light2D`, `AmbientLight2D`, rectangle `ShadowOccluder2D`, light/occluder budgets. Polygon occluders, light layers, `Light Receiver 2D`, soft shadows and normal maps exist in the package source (repo Funke-PackageRegistry, `packages/Funke.Lighting2D`) but are not in a published release yet; to use them install from a checkout with `funke package add <checkout>/packages/Funke.Lighting2D` and build the package (open the project in the editor, which compiles package layers). If the log says `Skipping native package 'Funke.Lighting2D' ... built against a different Funke-Engine binary`, the package must be rebuilt for this engine. Installing also enables `Funke.Physics2D`, because the package manifest predates module requirements version 2.

How it renders: lights add up to an illumination value per pixel, `ambient + Σ color·intensity·a·(1 − d/radius)^falloff`, and the 2D scene colour is multiplied by it. Illumination 1 = the sprite's own colour. With point lights but no ambient component the base is 0.1; an ambient with intensity 0 gives full darkness. Screen-space UI and 3D meshes are never lit.

Scene keys (component names `Light2D`, `AmbientLight2D`, `ShadowOccluder2D`, `LightReceiver2D`; not in `funke schema scene`, which lists engine components only). Colours are flat `r`,`g`,`b`,`a` keys; alpha scales strength.

| Component | Keys (default) | Ranges |
|---|---|---|
| Light2D | `enabled` (true), `r g b a` (1, 0.85, 0.6, 1), `intensity` (1.5), `radius` (5, world units, ignores scale), `falloff` (1.5), `castShadows` (true), `layers` (65535 = all, omitted at default), `sourceRadius` (0), `height` (1) | intensity 0–100, falloff 0.05–10; `sourceRadius` > 0 = soft shadows, `height` matters only for normal maps |
| AmbientLight2D | `enabled`, `r g b a` (0.65, 0.75, 1, 1), `intensity` (0.15), `lightBudget` (32), `occluderBudget` (64), `shadowQuality` ("hard", "low", "medium", "high"; default "medium") | Enabled ambients add up; the lowest budget and quality win |
| ShadowOccluder2D | `enabled`, `sizeX` `sizeY` (1, local), `offsetX` `offsetY` (0), `opacity` (1); polygon: `"version": 2, "shape": "polygon", "points": [[x,y],…]` | 3–16 points, simple polygons only |
| LightReceiver2D | `layers` (65535), `emission` (0), `normalMap` (texture asset id as a string) | emission 0 = fully lit, 1 = keeps its colour in darkness |

- Occluders are solid: pixels inside an occluder are in shadow. An occluder the size of the crate's sprite turns the crate black except for ambient. For readable props use a footprint occluder (`sizeY 0.3, offsetY -0.35` on a unit crate keeps its upper part lit) or give the sprite `LightReceiver2D` `emission 0.2–0.4`.
- Flames, bulbs, neon signs and UI-like world markers get `LightReceiver2D` `emission: 1` so they stay bright inside darkness.
- Soft shadows: `sourceRadius` 0.2–0.6 for a torch or lamp; shadows are sharp at the occluder and blur with distance. They cost about as much as hard ones on desktop.
- Normal maps: tangent space, green up, same atlas layout as the sprite; only sprites and particles use them (custom-shader sprites, tilemaps, terrain and text stay flat). Put the light low (`height` 0.5–1.5) to see the relief.
- Light layers (16): a light reaches a receiver only where `layers` overlap. Use them for "the player's lantern lights only the player layer". Ambient and occluders ignore layers.
- Limits per view: 32 lights and 64 occluders, chosen by distance to the view centre. Every light tests the occluders inside its radius per pixel: on a Pixel 9a, 32 lights × 64 occluders took 11 ms per frame with small radii and ~360 ms when every light reached every occluder. On phones keep shadow-casting lights few and small.

## Recipes (checked in the runtime)

3D night street (moon, lamp, torch, spot), all values seen in a screenshot:

```json
{ "uuid": "10", "name": "Moon", "Transform3D": { "posY": 10, "rotX": -50, "rotY": 30 },
  "DirectionalLight": { "color": {"r":0.6,"g":0.7,"b":1,"a":1}, "intensity": 0.15,
                        "ambient": {"r":0.03,"g":0.035,"b":0.06,"a":1}, "castShadows": true } },
{ "uuid": "20", "name": "StreetLamp", "Transform3D": { "posX": -4 } },
{ "uuid": "21", "name": "Head", "parentUuid": "20", "Transform3D": { "posY": 4.15, "scaleX": 0.45, "scaleY": 0.45, "scaleZ": 0.45 },
  "MeshRenderer": { "mesh": 1, "material": "<emissive lamp glass, emissiveIntensity 3>", "castShadows": false } },
{ "uuid": "22", "name": "Light", "parentUuid": "20", "Transform3D": { "posY": 4.15 },
  "PointLight": { "color": {"r":1,"g":0.82,"b":0.6,"a":1}, "intensity": 12, "range": 10, "castShadows": true, "shadowNearPlane": 0.3 } }
```

- Night camera: `skyTop` (0.01, 0.015, 0.04), `skyHorizon` (0.05, 0.06, 0.1), `skyGround` (0.02, 0.02, 0.03), `sunSize: 0`, `skyAmbient: 0.3`.
- Torch: PointLight (1, 0.55, 0.2), `intensity 3`, `range 5`, 1.45 above the ground, no shadows; flame mesh with emissive intensity 4.
- Spot from 6 units above, pointing down (`rotX -90`): `intensity 20`, `range 10`, `innerAngle 15`, `outerAngle 25`, `castShadows true`.
- Daylight: DirectionalLight `rotX -40, rotY 30`, default colour, intensity 1 and ambient, default sky.

2D dungeon (Funke.Lighting2D), checked in the runtime: `AmbientLight2D` (0.35, 0.4, 0.6) `intensity 0.25`; torch `Light2D` (1, 0.65, 0.3) `intensity 2`, `radius 6`, `falloff 1.5`, shadows on, flame sprite with `LightReceiver2D emission 1`; cool lamp (0.5, 0.7, 1) `intensity 1.5`, `radius 5`.

Day/night: keep one table (Data Asset) of sun colour, intensity, ambient and sky colours per time of day and lerp them in one `SceneSystem`; do not scatter constants across scripts.

## C#

```csharp
public sealed class Flicker : EntityScript
{
    public float Amount = 0.15f;              // Inspector value
    private readonly PerlinNoise2D m_Noise = new();
    private PointLight? m_Light;
    private float m_Base;

    public override void OnStart()
    {
        m_Light = GetComponent<PointLight>();
        if (m_Light != null) m_Base = m_Light.Intensity;   // tuned in the Inspector, not here
    }

    public override void OnUpdate()
    {
        if (m_Light == null) return;
        m_Light.Intensity = m_Base * (1f + Amount * m_Noise.Sample(Time.TimeSinceStartup * 8f, 0f));
    }
}
```

- `DirectionalLight`: `Color`, `Intensity`, `Ambient`, `CastShadows`, `AngularSize`. `PointLight`: `Color`, `Intensity`, `Range`, `CastShadows`, `ShadowBias`, `ShadowNearPlane`. `SpotLight`: same plus `InnerAngle`, `OuterAngle`.
- `RenderSettings.MaxLights`, `ShadowQuality`, `ShadowDistance`, `ShadowCascades`, `Exposure`, `ToneMapping`, `AmbientOcclusion` (`AmbientOcclusionQualityLevel.Off/Low/High`), `AmbientOcclusionRadius`, `AmbientOcclusionIntensity`, `IndirectDiffuse` (`IndirectDiffuseQualityLevel.Off/Low/High`), `IndirectDiffuseIntensity`, `IndirectDiffuseRadius`, `ScreenSpaceReflections` (`ScreenSpaceReflectionsQualityLevel.Off/Low/High`), `SoftShadows` (`SoftShadowsQualityLevel.Off/Low/High`) for an options menu. Bolt and native scripts cannot set these quality levels.
- 2D: `using Funke.Lighting2D;` `Light2D` (`Enabled`, `Color`, `Intensity`, `Radius`, `Falloff`, `CastShadows`, `Layers`, `SourceRadius`, `Height`), `AmbientLight2D` (`Color`, `Intensity`, `ShadowQuality`, `LightBudget`, `OccluderBudget`, `SetBudgets`), `ShadowOccluder2D` (`Size`, `Offset`, `Opacity`, `Shape`, `SetPolygon`, `PolygonStatus`), `LightReceiver2D` (`Layers`, `Emission`, `NormalMap`), `LightingDiagnostics.LastView`. Non-finite values throw.
- Check a member before using it: `funke api show PointLight` (exit 1 = it does not exist). Package types are not in `funke api`; read `Packages/Funke.Lighting2D/Source/Lighting2D.cs`.
- Switching a lamp off: disable the `Light` child entity (and swap the head material), not intensity 0 plus a hidden flag.

## Costs

- 3D forward shading loops over every selected light for every lit pixel. Cost grows with lights × covered pixels: keep `range` tight, keep Max Lights low on phones (8 is a reasonable mobile value; measure).
- Shadows: the sun redraws casters once per cascade; each shadowed spot light redraws casters in its cone, a point light six times. Turn `castShadows` off on small props, particles' meshes and decorative lights.
- 2D: one fullscreen pass, cost = pixels × lights × occluders in reach. Small radii are cheap; huge radii that cover the screen and many occluders are not.

## Common mistakes

- Glow baked into textures or emissive meshes instead of a light; light pools painted on floors.
- One huge PointLight range to "light the level": use the directional light plus ambient, and local lights for accents.
- All torches casting shadows: only 8 local tiles; the rest silently lose shadows.
- Night that stays bright: sky ambient (`skyAmbient`, sky colours) and `DirectionalLight.ambient` still at day values.
- 2D sprite black under its own occluder; flame sprites that darken with the room because they lack `emission`.
- Light child inside a shadow-casting housing mesh: everything around it is in shadow.
- Lights placed by a script at startup instead of in the scene or prefab, so nobody can tune them in the editor.

Exact keys of the engine components: `funke schema scene`. Docs: `Github-Docs/Documentation/Engine-Core/3D.md` (Lights and shading), `Graphics-Settings.md`, `Lighting-2D.md`. Related skills: `funke-component-postprocessing`, `funke-component-particles`, `funke-shader-materials`, `funke-script-visuals`, `game-rendering`.
