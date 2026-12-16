---
name: funke-shader-targets
description: "Inputs, outputs and capabilities of each Funke shader target: Mesh3D, Sprite2D, UI, PostProcess and Skybox, including lighting, vertex data, screen and depth sampling, sun and shadow helpers and per-target texture budgets. Use when writing a shader for a specific target, when a field such as in.uv or screenColor is needed, or when a post effect, skybox or sprite shader behaves unexpectedly."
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
- `@blend Alpha` or `Additive` moves the mesh to the transparent pass (after opaque, sorted back to front) and ignores the built-in transparency modes.
- The shadow pass runs `fn vertex` too, so shadows follow vertex movement. Declare `@displacement` (`funke-shader-authoring`).
- With MSAA 4x, `uv` can run slightly past a triangle's edge. A shader that picks an atlas tile with `floor(uv * n)` then shows dotted seams; keep each face's UVs a few texels inside its tile.
- Reserved bindings: 2 textures, 1 sampler.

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

## What no target offers

- No geometry, tessellation or compute stage, and no custom render passes or render targets from a shader.
- No access to other objects' data, the previous frame, or the depth buffer outside Camera 3D post effects.
- No per-instance properties: values belong to the material. Per-renderer variation comes from the renderer's `Color`, from vertex data, or from separate materials.
- No custom lighting model on Mesh3D beyond what `SurfaceOutput` exposes (`unlit` plus your own colour is the escape hatch).
- No 3D, cube or array textures as properties; a property texture is 2D.

Reference: `Github-Docs/Documentation/Engine-Core/Custom-Shaders.md`, `Engine-Core/3D.md`, `Engine-Core/Graphics-Settings.md`.
