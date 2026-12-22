---
name: funke-shader-targets
description: "Inputs, outputs and capabilities of each Funke shader target: Mesh3D, Sprite2D, UI, PostProcess, Skybox and Compute (GPU compute with storage textures and buffers dispatched from C#), including lighting, vertex data, screen and depth sampling, sun and shadow helpers and per-target texture budgets. Use when writing a shader for a specific target, when a field such as in.uv or screenColor is needed, or when a post effect, skybox or sprite shader behaves unexpectedly."
---

# Shader targets

Pick the target with `// @target`. The names `SurfaceInput`, `SurfaceOutput` and `VertexData` are the same on every target, but their fields differ.

| Target | Used by | Assigned in |
|---|---|---|
| `Mesh3D` | Mesh Renderer, Skinned Mesh Renderer | the renderer's **Material** |
| `Sprite2D` | Sprite Renderer | the renderer's **Material** |
| `UI` | Image | the Image's **Material** |
| `PostProcess` | Post Processing on Camera 2D or 3D | **Custom Effects → Add Effect** |
| `Skybox` | Camera 3D background | **Skybox Material** |
| `Compute` | C# `ComputeShader.Dispatch` | no material; Mesh3D materials read its `RenderTexture`/`ComputeBuffer` results |

## Mesh3D

```wgsl
struct SurfaceInput {
	worldPosition: vec3<f32>,
	worldNormal: vec3<f32>,     // normalized, facing the camera on back faces
	viewDirection: vec3<f32>,   // surface to camera, normalized
	localPosition: vec3<f32>,
	objectPosition: vec3<f32>,  // object origin in world space
	uv: vec2<f32>,
	screenUV: vec2<f32>,
	color: vec4<f32>,           // the renderer's Color
	frontFacing: bool,
	ambientOcclusion: f32,      // screen-space AO here (0 = occluded); 1 when the project's AO is off
	indirectDiffuse: vec3<f32>, // linear light bounced here from lit surfaces on screen; 0 when Indirect Light is off
};
struct SurfaceOutput {
	baseColor: vec3<f32>,  // sRGB
	alpha: f32,            // with @blend Alpha or Additive
	metallic: f32,
	roughness: f32,
	normal: vec3<f32>,     // world space
	emissive: vec3<f32>,   // linear, added after lighting
	unlit: bool,           // true skips lights, exposure and tone mapping
};
struct VertexData {
	localPosition: vec3<f32>, localNormal: vec3<f32>,
	worldPosition: vec3<f32>, worldNormal: vec3<f32>,
	uv: vec2<f32>, color: vec4<f32>,
	model: mat4x4<f32>,
};
```

- Start from `var out = defaultSurface(in);` and change what you need.
- The result is lit like the standard material: all directional, point and spot lights, shadows, sky ambient, exposure, tone mapping and distance fog. You do not write lighting code. Set the material's `"fog": false` for surfaces that fade on their own.
- With the project's Ambient Occlusion on, ambient and sky light are already scaled by `in.ambientOcclusion`; use it yourself only for `unlit` or self-lit looks (`out.emissive *= in.ambientOcclusion`). Opaque shaders take part in the AO prepass through their `fn vertex`; blended ones read 1. Hand-made bounce light in `emissive` is not occluded unless multiplied by `in.ambientOcclusion`.
- With the project's Indirect Light on, lit surfaces already get `albedo * in.indirectDiffuse` from the template (like the standard material). Use it yourself only for `unlit`/self-lit looks, e.g. `out.emissive += srgbToLinear(out.baseColor) * in.indirectDiffuse`; blended shaders read 0.
- With the camera's `environmentLighting` on, `fnk_shade` lights from the prefiltered environment like the standard material. Hand-lit shaders call `sampleEnvironment(direction, roughness) -> vec3<f32>` (linear radiance from a world direction, GGX-blurred, 0 = mirror) and `environmentIrradiance(normal) -> vec3<f32>` (diffuse = albedo × this). Both are linear and untonemapped (put them in `emissive`), safe in branches and `fn vertex`, and return the camera's sky gradient when environment lighting is off. They are reserved names.
- `@blend Alpha` or `Additive` moves the mesh to the transparent pass (after opaque, sorted back to front) and ignores the built-in transparency modes.
- The shadow pass runs `fn vertex` too, so shadows follow vertex movement. `discard` in `fn surface` also cuts the hole out of the shadow and the ambient occlusion (zero alpha does not). Declare `@displacement` (`funke-shader-authoring`).
- With MSAA 4x, `uv` can run slightly past a triangle's edge. A shader that picks an atlas tile with `floor(uv * n)` then shows dotted seams; keep each face's UVs a few texels inside its tile.
- Reserved bindings: 2 textures, 1 sampler.

### Reading the scene behind: `// @sceneInputs`

For water, glass, ice: add `// @sceneInputs` to a Mesh3D shader with `@blend Alpha` or `Additive` (an error otherwise). `fn surface` may then call:

- `sampleSceneColor(uv) -> vec3<f32>`: the scene behind at `uv` (`in.screenUV` + a refraction offset), display sRGB after tone mapping; `srgbToLinear` before adding it to `emissive`.
- `sampleSceneDepth(uv) -> f32`: opaque depth, 0 near .. 1 far (1 = nothing drawn).
- `sceneWorldPosition(uv, depth) -> vec3<f32>`: world position seen there; `in.worldPosition.y - ground.y` is the water depth in front of the ground.
- `hasSceneInputs() -> bool`: false when nothing could be captured; then colour is black and depth 1.

Such surfaces draw after all other meshes, far to near, write no depth unless the header has `// @depthWrite true` (use it for water that can overlap itself, and `discard` its transparent fragments), and do not see each other. Capturing needs an offscreen camera target (MSAA 4x, any post-processing, render scale < 1, editor views); a camera drawing straight into the window gets `hasSceneInputs() == false`, so keep a fallback look.

### Planar reflection: `// @reflection`

For water, mirrors and wet floors (opaque or blended, also with `@sceneInputs`): the scene needs a **Planar Reflection** component on an entity lying on the surface (plane through its position, facing +Y; `PlanarReflection` in scene JSON). Add `// @reflection` and `fn surface` may call:

- `sampleReflection(uv) -> vec3<f32>`: the scene mirrored at that plane, seen at `uv` (`in.screenUV` + a ripple offset from the wave normal, smaller with distance); display sRGB after tone mapping like `sampleSceneColor`, so `srgbToLinear` it first. It includes the sky (Skybox material too), so it can replace an analytic sky reflection.
- `hasReflection() -> bool`: false without an enabled Planar Reflection, for a camera on or below the plane, and in outline/pick passes; keep a fallback.

Weight it with a Fresnel term yourself; the standard material never reads it. `@reflection` surfaces are left out of the mirror image. Calling the helpers without the directive is a header error.

## Sprite2D

```wgsl
struct SurfaceInput {
	worldPosition: vec2<f32>,
	uv: vec2<f32>,          // texture UV (the slice when one is set)
	quadUV: vec2<f32>,      // 0..1 across the sprite, (0,0) = top left
	screenUV: vec2<f32>,
	color: vec4<f32>,       // the renderer's Color
	texColor: vec4<f32>,    // the sprite texture sampled at uv
};
struct SurfaceOutput { color: vec4<f32> };
```

- `mainTexture` and `mainSampler` are the sprite's texture, for sampling at other UVs (outlines, distortion).
- Use `quadUV` for effects across the sprite and `uv` for texture lookups; with a sprite sheet `uv` covers only the slice.
- Optional `fn vertex` gets `worldPosition` (vec2), `uv`, `quadUV`, `color`.
- Multiply by `in.color` to keep the renderer's tint, and keep `in.texColor.a` unless the effect changes the shape.
- UI masks still apply.
- Reserved bindings: 2 textures, 2 samplers.

## UI

Same inputs and output as Sprite2D, in an Image's Material slot. `quadUV` spans the whole image; with Image Type Sliced or Tiled, each 9-slice part or tile is its own quad and `quadUV` spans that part. A Sprite2D shader also works in the slot.

## PostProcess

```wgsl
struct SurfaceInput {
	uv: vec2<f32>,          // 0..1, (0,0) = top left
	pixel: vec2<f32>,       // fragment position in pixels
	screenColor: vec4<f32>, // the image so far, at uv
};
struct SurfaceOutput { color: vec4<f32> };
```

```wgsl
// @name Wobble
// @target PostProcess
// @property float strength = 0.01 range(0, 0.1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	let offset = vec2<f32>(sin(in.uv.y * 30.0 + globals.time * 3.0), cos(in.uv.x * 30.0 + globals.time * 2.0)) * material.strength;
	var out: SurfaceOutput;
	out.color = textureSample(screenTexture, screenSampler, in.uv + offset);
	return out;
}
```

- Sample other positions with `textureSample(screenTexture, screenSampler, uv)`.
- `screenColor` and `out.color` are display (sRGB) colours and already tone mapped.
- Up to 16 effects per camera, run in list order after the built-in effects. A missing material or one without a shader is skipped.
- On a Camera 3D the effects process the 3D image only. Screen-space UI and 2D overlays are drawn afterwards and are not affected.
- Camera 3D only, for depth-aware effects:

| Helper | Meaning |
|---|---|
| `sampleSceneDepth(uv)` | opaque scene depth, 0 near, 1 far |
| `sceneWorldPosition(uv, depth)` | world position from that depth |
| `sampleSunVisibility(worldPosition)` | 0..1 visibility in the main light's shadow map |
| `scene.sunDirection.xyz`, `scene.sunRadiance.rgb` | main light |
| `scene.flags.x`, `scene.flags.z` | 1 when depth, or sun shadows, are available (both 0 on Camera 2D) |
| `scene.shadowParams.w`, `.z` | shadow distance, cascade count |

- Transparent surfaces that do not write depth are missing from the depth buffer.
- Put depth-based effects before any effect that distorts UVs.
- Reserved bindings: 4 textures, 2 samplers.

## Skybox

```wgsl
struct SurfaceInput {
	direction: vec3<f32>,    // world-space view direction, normalized
	panoramaUv: vec2<f32>,   // equirectangular UV of direction
	sunDirection: vec3<f32>,
	sunColor: vec3<f32>,
	hasSun: f32,
	sunCosRadius: f32,
};
struct SurfaceOutput { color: vec3<f32> };   // display (sRGB) colour
```

- Helpers: `rotateY(direction, degrees)`, `directionToPanoramaUv(direction)`, `addSun(color, in)`.
- Sample textures with `textureSampleLevel(tex, texSampler, uv, 0.0)`; plain `textureSample` is not allowed there.
- Drawn as one full-screen pass behind everything. **Create → Skybox Shader** writes Gradient, 6-Sided and Panoramic starting points into the project.

## Compute

```wgsl
// @target Compute
// @property float speed = 2
// @property storageTexture heights r32float
// @property buffer points vec4<f32> read

@compute @workgroup_size(8, 8, 1)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = textureDimensions(heights);
	if (id.x >= size.x || id.y >= size.y) { return; }
	let h = points[0].x * sin(globals.time * params.speed + f32(id.x) * 0.1);
	textureStore(heights, vec2<i32>(id.xy), vec4<f32>(h, 0.0, 0.0, 1.0));
}
```

- Every `@compute @workgroup_size(<integer literals>) fn <name>` is a kernel (several per file share the bindings). Portable limits, checked on parse: x, y ≤ 256, z ≤ 64, x·y·z ≤ 256; 4 storage textures, 8 storage buffers.
- Number properties are `params.<name>`; `globals` has only `time`, `deltaTime`, `frame`. No `@group`/`@binding` of your own.
- Formats: `r32float`, `rgba16float`, `rgba32float`. `read_write` only with `r32float`; otherwise ping-pong two textures (one `read`, one `write`). One resource bound twice while one binding writes it is refused.
- C#: `var cs = ComputeShader.Load("Shaders/X.wgsl")` (path relative to `Assets/`, or a `ComputeShader` field); `new RenderTexture(w, h, RenderTextureFormat.R32Float)`, `new ComputeBuffer(count, stride)` + `SetData`; `cs.SetFloat/SetVector/SetTexture/SetBuffer`, `cs.Dispatch(x, y, z)` or `cs.Dispatch("kernel", x, y, z)` / `DispatchThreads`. Each dispatch keeps the values set before it. Every storage property needs a resource before dispatching.
- Frame order: queued dispatches run in call order after the scene update and before any camera renders, so a Mesh3D material reading the result (`material.SetTexture("heights", rt)`) sees this frame's data. No CPU readback, no async compute.
- In Mesh3D the same declarations are read-only: a `storageTexture` is a sampled `texture_2d<f32>` with `<name>Sampler` (bilinear for `rgba16float`, nearest for 32-bit formats; `textureSampleLevel` in `fn vertex`), a `buffer` is `var<storage, read>`. Unassigned resources read zeros.
- Recipe and full reference (FFT ocean): `Github-Docs/Documentation/Engine-Core/Custom-Shaders.md#compute-shaders`.

## What no target offers

- No geometry or tessellation stage, and no custom render passes or render targets from a shader (compute writes `RenderTexture`s, see Compute).
- No access to other objects' data or the previous frame; the scene colour and depth only in Camera 3D post effects and `@sceneInputs` Mesh3D shaders, the mirrored scene only in `@reflection` Mesh3D shaders.
- Per-renderer values: `// @property instance <type> <name>` in Mesh3D and UI shaders only, 4 floats in total, read as `instance.<name>`. Sprite2D, PostProcess, Skybox and Compute have none: vary sprites through the renderer's `Color` or separate materials.
- No custom lighting model on Mesh3D beyond what `SurfaceOutput` exposes (`unlit` plus your own colour is the escape hatch).
- No 3D, cube or array textures as properties; property and storage textures are 2D.

Reference: `Github-Docs/Documentation/Engine-Core/Custom-Shaders.md`, `Engine-Core/3D.md`, `Engine-Core/Graphics-Settings.md`.
