---
name: game-rendering
description: "Set up and debug a game's rendering: lighting and shadows, shaders, post-processing, accent lights, and isolating render defects such as flicker, acne, light leaks, banding, ghosting or wrong colours. Use when lighting a scene, writing or changing a shader, adding bloom or colour grading, or when something renders wrong and the cause is unknown."
---

# Rendering, lighting, shaders and post-processing

Start with an inventory of what the renderer does: colour pipeline (linear or sRGB), depth convention, the passes and their order. Capture representative scenes on the target hardware before and after every change, with GPU timings.

## Lighting and shadows

- Define key and fill light, exposure, the ambient contribution, shadow resolution and bias. Know which lights are baked and which dynamic.
- Inspect day and night, contact shadows, shadow acne, shadows detached from their caster (too much bias) and light leaking through walls.
- Measure the GPU cost per shadow-casting light.

## Accent lighting

1. Fix exposure and contrast first. Accent lights do not wash out material colours or gameplay readability.
2. An emissive texture glows but lights nothing. Use a real light, bounded in range and lifetime, where surroundings should react.
3. Transient lights follow their effect with a smooth curve and are removed with it. Few of them cast shadows.
4. Check bright and dark adaptation, clipped colours, bloom and shimmer at several camera distances.

Compare before and after at fixed exposure, with a moving camera. Offer a reduced-flash option.

## Shaders

- Define inputs, coordinate spaces, where linear and sRGB conversion happens, variants, depth state and blend state.
- No undefined math (division by zero, normalizing a zero vector, negative `pow` base) and no feature the target does not have.
- Compile every target variant. Test extreme inputs, transparency, normals and the fallback path.

## Post-processing

- Fix the order: exposure, tone mapping, then grading. Choose anti-aliasing, bloom and grading for the style.
- UI stays readable and pixel art keeps its grid.
- Compare captures with the effect on and off. Look for temporal ghosting, clipped highlights and the GPU cost.

## Diagnosing a render defect

1. Reproduce it with a fixed camera and frame state.
2. Look at depth, normals, UVs and individual passes where the engine can show them.
3. Bisect: disable shader features, swap materials, remove objects, until the defect follows one cause.
4. Check several distances and, where available, a second device.

The root cause is supported by evidence. "No artifacts" is claimed only for the views that were tested.

## In Funke

- Game-side controls: 3D lights (`DirectionalLight`, `PointLight`, `SpotLight`), sky, fog, shadows and materials in `Github-Docs/Documentation/Engine-Core/3D.md`; 2D lights in `Engine-Core/Lighting-2D.md`; `PostProcessing2D` (bloom, vignette, colour grading, pixelated).
- Shadows: the first enabled directional light is the main light and casts within Shadow Distance; point and spot shadows are off by default and share a budget of 8 tiles per view (a spot takes 1, a point 6). **Shadow Bias** per light trades acne against detached shadows. Exceeding the budget logs a warning.
- Quality settings and anti-aliasing (Off, FXAA, MSAA 4x): `RenderSettings` and `Engine-Core/Graphics-Settings.md`. FXAA runs before the camera's post effects; screen-space UI is drawn after and stays sharp.
- Custom shaders are WGSL: `Engine-Core/Custom-Shaders.md`. A material with a custom shader ignores the built-in transparency modes.
- A custom shader that picks atlas tiles by `floor()` needs a margin inside each tile under MSAA, otherwise dotted seams appear at tile edges.
- Changing the renderer itself (passes, WebGPU/Dawn, render targets) is engine work: `funke-rendering`.

## Related skills

`game-visual-quality`, `game-vfx`, `game-environment-art`, `game-blender-materials` (alpha and transparency), `game-performance`, `game-visual-critique`.
