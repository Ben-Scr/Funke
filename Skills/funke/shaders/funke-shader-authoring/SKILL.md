---
name: funke-shader-authoring
description: "Write custom shaders for Funke in WGSL: the surface and vertex functions, the header directives (@target, @blend, @cull, @property), material properties, built-in globals, colour and alpha conventions, hot reload and error messages. Use when creating or editing a .wgsl shader, when a shader draws magenta or fails to compile, or when unsure what a Funke shader may contain."
---

# Writing shaders

A Funke shader is a `.wgsl` file in `Assets/`. You do not write a whole pipeline. You write `fn surface(...)` and optionally `fn vertex(...)`; the engine inserts them into its own template, which owns bind groups, lighting, shadows, tone mapping and sprite masking. A `.material` asset picks the shader and stores its property values, and a renderer references the material.

**Only WGSL.** HLSL, GLSL and ShaderLab do not run. Do not declare `@group`/`@binding` variables, `vs_main` or `fs_main`: the template owns them and the parser rejects them.

## Minimal shaders

```wgsl
// @name Pulse
// @target Sprite2D
// @property color tint = (1, 0.4, 0.2, 1)
// @property float speed = 2 range(0, 10)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	let pulse = 0.75 + 0.25 * sin(globals.time * material.speed);
	out.color = vec4<f32>(in.texColor.rgb * material.tint.rgb * pulse, in.texColor.a) * in.color;
	return out;
}
```

```wgsl
// @name Animated Water
// @target Mesh3D
// @displacement 0.25
// @property color shallow = (0.25, 0.8, 0.95, 1)
// @property color deep = (0.02, 0.18, 0.4, 1)
// @property float speed = 1.5 range(0, 5)
// @property float waveHeight = 0.25 range(0, 1)

fn vertex(v: VertexData) -> VertexData {
	var o = v;
	let t = globals.time * material.speed;
	o.worldPosition.y += sin(v.worldPosition.x + t) * cos(v.worldPosition.z * 0.8 + t * 0.7) * material.waveHeight;
	return o;
}

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let t = globals.time * material.speed;
	let w = 0.5 + 0.5 * sin(in.worldPosition.x * 1.7 + t) * cos(in.worldPosition.z * 1.3 - t * 0.8);
	out.baseColor = mix(material.deep.rgb, material.shallow.rgb, w);
	out.roughness = 0.15;
	return out;
}
```

`SurfaceInput` and `SurfaceOutput` have different fields per target: `funke-shader-targets`.

## Header directives

Directives are `//` comments starting with `@`.

| Directive | Values | Default |
|---|---|---|
| `// @name <text>` | shown in the Inspector | file name |
| `// @target <target>` | `Mesh3D`, `Sprite2D`, `UI`, `PostProcess`, `Skybox`, `Compute` (scripts dispatch it; `funke-shader-targets`) | `Mesh3D` |
| `// @blend <mode>` | `Opaque`, `Alpha`, `Additive` | `Opaque` for Mesh3D, `Alpha` for Sprite2D and UI |
| `// @cull <mode>` | `Back`, `Front`, `None` | `Back` for Mesh3D, `None` otherwise |
| `// @depthWrite <bool>` | `true`, `false` | `true` for Opaque, `false` otherwise |
| `// @displacement <distance>` | farthest `fn vertex` moves a vertex, in local units | `0` |
| `// @sceneInputs` | blended Mesh3D only: read the scene colour and depth behind (`funke-shader-targets`) | off |
| `// @reflection` | Mesh3D only: read the camera's planar reflection (`sampleReflection`, `funke-shader-targets`) | off |
| `// @property ...` | see below | none |

An unknown directive is a warning. `@blend`, `@cull` and `@depthWrite` do not apply to PostProcess and Skybox.

## Properties

```
// @property [instance] <type> <name> [= <default>] [range(<min>, <max>)]
```

`instance` (Mesh3D and UI; `float`, vectors, `color`; 4 floats in total per shader) gives every renderer its own value, read as `instance.<name>` and set with `renderer.InstanceValues.SetFloat("fill", 0.4f)`. Use it instead of one material file per object. See `funke-shader-materials`.

| Type | In WGSL | Default syntax |
|---|---|---|
| `float` | `material.<name>`: `f32` | `1.5` |
| `vec2`, `vec3`, `vec4` | `material.<name>`: `vec2<f32>` … | `(1, 2)` or one number for all components |
| `color` | `material.<name>`: `vec4<f32>` | `(r, g, b[, a])` or `#RRGGBB[AA]` |
| `texture` | `texture_2d<f32>` named `<name>` plus sampler `<name>Sampler` | `white`, `black`, `gray`, `normal` |
| `storageTexture <format> [access]` | Mesh3D: sampled `texture_2d<f32>` + `<name>Sampler`; Compute: `texture_storage_2d` | none: a script assigns a `RenderTexture` |
| `buffer <wgsl type> [access]` | `array<type>` storage buffer (read-only in Mesh3D) | none: a script assigns a `ComputeBuffer` |

- Sample a texture property with `textureSample(noise, noiseSampler, uv)`. It uses the texture's own import settings for filter and wrap.
- At most **6 texture properties** per shader; a seventh is rejected with its name and line.
- `range` clamps in the Inspector and at runtime, including values set from scripts.
- Names must be valid WGSL identifiers, must not start with `fnk_` and must not reuse template names (`globals`, `material`, `surface`, …).
- There are no `int`, `bool` or matrix properties. Use a `float` and compare it.
- `storageTexture` formats: `r32float`, `rgba16float`, `rgba32float`; access `read`, `write` (default in Compute), `read_write` (`r32float` only). `buffer` access: `read`, `read_write` (default in Compute). Only Mesh3D (always read) and Compute shaders accept them; they are runtime-only and never saved in the `.material`.

## Built-ins on every target

| Value | Meaning |
|---|---|
| `globals.time` | seconds since engine start; real time, not affected by `Time.TimeScale`, also runs in Edit mode |
| `globals.deltaTime` | last frame's duration, unscaled |
| `globals.frame` | frame counter |
| `globals.view`, `projection`, `viewProj`, `invViewProj` | camera matrices |
| `globals.cameraPosition` | camera world position (`xyz`) |
| `globals.screenSize` | size in pixels (`xy`) and its inverse (`zw`) |

Helpers: `srgbToLinear(vec3)`, `linearToSrgb(vec3)`, `defaultSurface(in)` (what the target would draw without your shader).

Game time that should pause with the game must be passed in as a property from a script, because `globals.time` does not stop.

## Conventions

- **Colours are sRGB (display encoded)** in properties, in `baseColor`, and in what sprite, UI and post shaders read and write. Lighting on Mesh3D runs in linear space inside the template. In a post effect, decode with `srgbToLinear` before linear math and encode again.
- **Straight alpha**, not premultiplied: return unpremultiplied `rgb` with `alpha`.
- **UV origin is the top left**, V grows downwards.
- `emissive` on Mesh3D is linear light added after lighting: `srgbToLinear(color) * intensity`.
- WGSL is strict: no implicit conversion between `f32` and `i32` (`1.0`, not `1`, in float math), every `let` and `var` typed or inferred, and plain `textureSample` only outside non-uniform branches (use `textureSampleLevel(tex, sampler, uv, 0.0)` inside them).

## Vertex stage and `@displacement`

`fn vertex` receives and returns `VertexData`. The CPU never runs it, so culling, shadows, framing and editor picking do not know how far vertices move. Declare `// @displacement <distance>` as the largest movement in local units:

- A Mesh3D shader with `fn vertex` and no `@displacement` is never culled, and `funke validate` warns.
- A value that is too small lets culling drop a mesh that is still visible or still casts a shadow.
- Built-in primitives are coarse (a Plane is two triangles). Vertex animation needs a subdivided custom mesh.

## Errors and hot reload

- Saving a `.wgsl` reloads it within half a second in every view.
- Errors go to the Log panel with file and line, and into the material's Inspector. A broken edit keeps the last version that compiled.
- **Magenta** means the shader never compiled, or the material's shader has the wrong target for where it is used (a Mesh3D shader on a sprite).
- A wrong `fn surface` or `fn vertex` signature is reported against the template with a hint.
- Check without the editor: `funke validate --project <root>` parses and compiles every `.wgsl` on a headless GPU device and checks every material's shader reference.

## Workflow

1. Write the `.wgsl` with header and properties.
2. Create a `.material` (**Create → Material**) and pick the shader in its **Shader** field; the Inspector then shows the declared properties.
3. Assign the material to the renderer, Image, Post Processing effect list or Camera 3D skybox slot.
4. `funke validate`, then look at it in the running game (`funke editor screenshot` or a `--screenshot-at` run).

Materials, script access and batching: `funke-shader-materials`. Changing the engine's renderer or its template is engine work: `funke-rendering`. Reference: `Github-Docs/Documentation/Engine-Core/Custom-Shaders.md`.
