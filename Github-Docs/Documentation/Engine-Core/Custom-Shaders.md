# Custom Shaders

You can write your own shaders in WGSL and use them on meshes, sprites and as full-screen post effects. You don't write a whole pipeline shader. You write one function, `fn surface(...)`, and optionally `fn vertex(...)`. The engine inserts them into its own template, which handles bind groups, lighting, shadows, tone mapping and sprite masking. Your shader keeps working when the renderer changes underneath it.

A shader is a `.wgsl` file in `Assets/`. A `.material` asset picks it and stores the values of its properties. Renderers reference the material:

| Shader target | Used by | Where to assign the material |
|---|---|---|
| `Mesh3D` | Mesh Renderer | **Material** slot of the Mesh Renderer |
| `Sprite2D` | Sprite Renderer | **Material** slot of the Sprite Renderer |
| `UI` | Image | **Material** slot of the Image (same inputs as `Sprite2D`) |
| `PostProcess` | Post Processing (Camera 2D or Camera 3D) | **Custom Effects → Add Effect** of the camera's Post Processing component |
| `Skybox` | Camera 3D background | **Skybox Material** of the Camera 3D (see [Skybox](#skybox)) |
| `Compute` | Scripts (`ComputeShader.Dispatch`) | no material: loaded by a script (see [Compute shaders](#compute-shaders)) |

## Quick start: animated water

1. Create `Assets/Shaders/Water.wgsl`:

```wgsl
// @name Animated Water
// @target Mesh3D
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

2. Create a material (**Create → Material**), select it, and pick `Water.wgsl` in its **Shader** field. The Inspector now shows **Shallow**, **Deep**, **Speed** and **Wave Height** instead of the standard PBR fields.
3. Assign the material to a Mesh Renderer. The surface animates in the Editor View, in Play mode and in the built game.

If the editor cannot save a material, the Inspector reports the material name and restores the saved shader, parameter or texture. Resolve the file error and repeat the edit.

The same idea for a sprite (`@target Sprite2D`):

```wgsl
// @name Water Sprite
// @target Sprite2D
// @property color shallow = (0.25, 0.8, 0.95, 1)
// @property color deep = (0.02, 0.18, 0.4, 1)
// @property float speed = 2 range(0, 10)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	let t = globals.time * material.speed;
	let w = 0.5 + 0.5 * sin(in.quadUV.x * 12.0 + t) * cos(in.quadUV.y * 9.0 - t);
	out.color = vec4<f32>(mix(material.deep, material.shallow, w).rgb, in.texColor.a) * in.color;
	return out;
}
```

## The header

Directives are `//` comments that start with `@`, so the file stays plain WGSL. They can appear anywhere, but by convention they sit at the top.

| Directive | Values | Default |
|---|---|---|
| `// @name <text>` | Any text, shown in the Inspector | file name |
| `// @target <target>` | `Mesh3D`, `Sprite2D`, `UI`, `PostProcess`, `Skybox`, `Compute` | `Mesh3D` |
| `// @blend <mode>` | `Opaque`, `Alpha`, `Additive` | `Opaque` for Mesh3D, `Alpha` for Sprite2D/UI |
| `// @cull <mode>` | `Back`, `Front`, `None` | `Back` for Mesh3D, `None` otherwise |
| `// @depthWrite <bool>` | `true`, `false` | `true` for Opaque, `false` otherwise |
| `// @displacement <distance>` | farthest `fn vertex` moves a vertex, in local units | `0` |
| `// @sceneInputs` | Mesh3D with `@blend Alpha`/`Additive` only: read the scene behind ([Reading the scene behind](#reading-the-scene-behind-sceneinputs)) | off |
| `// @reflection` | Mesh3D only: read the camera's planar reflection ([Planar reflection](#planar-reflection-reflection)) | off |
| `// @property ...` | see below | — |

A Mesh3D shader with `@blend Alpha` or `Additive` is drawn with the transparent meshes: after the opaque ones, sorted back to front. Its alpha comes from `SurfaceOutput.alpha`. An unknown directive is a warning, so ordinary comments such as `// @todo` don't break a shader.

## Properties

```
// @property [instance] <type> <name> [= <default>] [range(<min>, <max>)]
```

| Type | WGSL type in `material.<name>` | Default syntax | Inspector |
|---|---|---|---|
| `float` | `f32` | `1.5` | drag field, or slider with `range` |
| `vec2`, `vec3`, `vec4` | `vec2<f32>` … `vec4<f32>` | `(1, 2)` or a single number for every component | vector field |
| `color` | `vec4<f32>` | `(r, g, b[, a])` or `#RRGGBB[AA]` | color picker |
| `texture` | `texture_2d<f32>` named `<name>`, plus a sampler `<name>Sampler` | `white`, `black`, `gray` or `normal` | texture picker |
| `storageTexture <format> [access]` | Mesh3D: `texture_2d<f32>` + `<name>Sampler`; Compute: `texture_storage_2d<format, access>` | — (a script assigns a `RenderTexture`) | read-only note |
| `buffer <wgsl type> [access]` | `array<type>` in `var<storage, read>` (Mesh3D) or `var<storage, access>` (Compute) | — (a script assigns a `ComputeBuffer`) | read-only note |

Values are read in WGSL as `material.speed`, `material.deep` and so on. Textures are sampled with `textureSample(noise, noiseSampler, uv)`. A texture uses its own import settings (filter, wrap); while the material assigns none, the default from the declaration is used. Colors are sRGB, like every other color in the editor. `range` clamps the value both in the Inspector and at runtime. A shader can have up to 6 texture properties. Property names must be valid WGSL identifiers, must not start with `fnk_`, and must not repeat a name the template uses (`globals`, `material`, `surface`, …).

`instance` lets every renderer have its own value; see [Values per renderer](#values-per-renderer-instance).

The material stores its values under `"properties"`. Properties the shader doesn't declare (anymore) are kept, so switching between shaders loses nothing. A missing value, or one of the wrong type, falls back to the shader's default.

The six-property layout limit applies to every target. Before GPU compilation the device's per-stage sampled-texture and sampler limits are checked as well. The effective budget is `min(6, texture limit - reserved textures, sampler limit - reserved samplers)`:

| Target | Reserved textures | Reserved samplers |
|---|---:|---:|
| Mesh3D | 6 (directional and point/spot shadow maps, ambient occlusion, indirect light, environment specular and irradiance cubes) | 2 |
| Sprite2D / UI | 2 (image and mask) | 2 |
| PostProcess | 4 (screen, two depth representations, shadow) | 2 |
| Skybox | 0 | 0 |

An over-budget property reports its name, source line, target and available budget. A seventh property is rejected even on a device that could bind more; it is never silently dropped. A device unable to hold the target's own bindings is rejected before compiling. Invalid edits retain the last successfully compiled shader, and fixing the file resumes normal hot reload. These checks do not alter material serialization or discard undeclared property values.

```json
{
  "type": "Material",
  "version": 1,
  "shader": "7200000000000000001",
  "properties": {
    "speed": 1.5,
    "scale": [4, 2],
    "deep": { "r": 0.02, "g": 0.18, "b": 0.4, "a": 1 },
    "noise": "7300000000000000005"
  }
}
```

A number is a `float`, an array of 2–4 numbers a `vec`, an `{r,g,b,a}` object a `color`, a string a texture GUID. `storageTexture` and `buffer` values are runtime objects and are never written to the file. A material without `"shader"` (or `"0"`) uses the standard PBR shader and its usual fields.

The whole file format, including the standard PBR fields, is described by a JSON Schema: `funke schema material` ([material.schema.json](../../../Funke-CLI/schemas/material.schema.json)).

### Values per renderer (`instance`)

A material is shared: changing it changes every renderer that uses it. Put `instance` before the type when single renderers need their own value, for example a health bar's fill or a hit flash. The shader reads that value as `instance.<name>`:

```wgsl
// @target UI
// @property instance float fill = 1 range(0, 1)
// @property color bar = (0.2, 0.9, 0.3, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	if (in.quadUV.x > instance.fill) { discard; }
	out.color *= material.bar;
	return out;
}
```

```csharp
[SerializeField] private Image m_Health;

void OnHit(float health) => m_Health.InstanceValues.SetFloat("fill", health);
```

`InstanceValues` exists on `MeshRenderer`, `SkinnedMeshRenderer` and `Image`, with `SetFloat`, `SetVector`, `SetColor`, `TryGetFloat`, `TryGetVector`, `TryGetColor`, `Reset(name)` and `ResetAll()`.

- Allowed in `Mesh3D` and `UI` shaders, for `float`, `vec2`, `vec3`, `vec4` and `color`. All instance properties of a shader share 4 floats: one color, or a `vec3` and a `float`. Anything else is an error at the property's line.
- A renderer without its own value uses the material's, which is also what `material.<name>` still reads. `range` clamps both.
- The material asset never changes, so a script has nothing to restore when the game stops.
- The values belong to the entity: its renderers share them, and they last until the entity is destroyed. They are not saved in scenes or prefabs, not copied by `Instantiate` and not shown in the Inspector. Set them in `OnStart` or when they change. Setting a name the shader does not declare as `instance` has no effect.
- Renderers with the same mesh and material stay in one draw. 10,000 cubes took 1.17 ms of CPU time in 1 draw with one shared value, 1.16 ms in 1 draw with a value per cube, and 2.58 ms in 256 draws with 256 materials (Release, Radeon RX 7800 XT, one `RenderScene`).
- Shaders without the keyword compile to the same WGSL as before.
- There is no Bolt API for these values yet. Native code uses `MaterialInstanceValuesComponent`.

## What your functions get

### Built-ins (every target)

`globals` holds per-frame values:

| Field | Meaning |
|---|---|
| `globals.time` | Seconds since the engine started (real time, not affected by `Time.TimeScale`; also runs in the editor outside Play mode) |
| `globals.deltaTime` | Last frame's duration in seconds (unscaled) |
| `globals.frame` | Frame counter |
| `globals.view`, `globals.projection`, `globals.viewProj`, `globals.invViewProj` | Camera matrices (2D: `view` is the identity, `projection` the camera's view-projection) |
| `globals.cameraPosition` | Camera world position (`xyz`) |
| `globals.screenSize` | Target size in pixels (`xy`) and its inverse (`zw`) |

Helper functions: `srgbToLinear(vec3)`, `linearToSrgb(vec3)`, and `defaultSurface(in)`, which returns what the target draws without your shader.

### Mesh3D

```wgsl
struct SurfaceInput {
	worldPosition: vec3<f32>,
	worldNormal: vec3<f32>,     // normalized, facing the camera on back faces
	viewDirection: vec3<f32>,   // from the surface to the camera, normalized
	localPosition: vec3<f32>,   // object space
	objectPosition: vec3<f32>,  // the object's origin in world space
	uv: vec2<f32>,
	screenUV: vec2<f32>,
	color: vec4<f32>,           // the Mesh Renderer's Color
	frontFacing: bool,
	ambientOcclusion: f32,      // screen-space ambient occlusion here, 0 = fully occluded; 1 when the project's AO is off
	indirectDiffuse: vec3<f32>, // linear light bounced here from lit surfaces on screen; diffuse light = albedo * this.
	                            // 0 when the project's Indirect Light is off
};

struct SurfaceOutput {
	baseColor: vec3<f32>,  // sRGB, like a material color
	alpha: f32,            // used with @blend Alpha / Additive
	metallic: f32,
	roughness: f32,
	normal: vec3<f32>,     // world space
	emissive: vec3<f32>,   // linear light added after lighting; srgbToLinear(color) * intensity for a color
	unlit: bool,           // true skips lights, exposure and tone mapping
};
```

The result is lit like the standard material: every directional, point and spot light, the shadow of the main directional light and of point/spot lights with Cast Shadows, sky ambient, exposure, tone mapping and the camera's distance fog. With [Ambient Occlusion](3D.md#ambient-occlusion) on, the ambient and sky light are scaled by `in.ambientOcclusion` like the standard material's; an `unlit` surface or your own lighting can use the value directly, for example `out.emissive *= in.ambientOcclusion`. Opaque shaders take part in the occlusion prepass through their own `fn vertex`; blended ones (`@blend Alpha`/`Additive`) do not and get 1. Light you add as `emissive` is not occluded unless you multiply it by `in.ambientOcclusion` yourself. Set the material's `"fog": false` for surfaces that fade on their own (clouds, a sky dome).

With [Indirect Light](3D.md#indirect-light) on, the template adds `linear(baseColor) × (1 − metallic) × in.indirectDiffuse` to lit surfaces, exactly as for the standard material; nothing to do in `surface`. Shaders with their own lighting (`unlit`, a hand-made bounce in `emissive`) can use the value themselves, for example `out.emissive += srgbToLinear(color) * in.indirectDiffuse` in an unlit sand shader. Opaque shaders bounce light through the prepass like for ambient occlusion; blended ones neither bounce nor receive it (they get 0).

With the camera's [Environment Lighting](3D.md#environment-lighting) on, the ambient and reflected light come from the prefiltered environment, exactly as for the standard material. Shaders that light by hand (water, an unlit reflective surface) can read the environment directly; both helpers are safe in branches and in `fn vertex`:

| Helper | Returns |
|---|---|
| `sampleEnvironment(direction: vec3<f32>, roughness: f32) -> vec3<f32>` | Linear radiance arriving from the world-space `direction`, blurred like a GGX lobe of `roughness` (0 = mirror, 1 = fully rough). Times the camera's Environment Intensity, turned by its Environment Rotation. |
| `environmentIrradiance(normal: vec3<f32>) -> vec3<f32>` | Cosine-weighted mean radiance over the hemisphere around `normal` (linear): diffuse light is `albedo * environmentIrradiance(n)`. |

Both are linear and not tone mapped: put them into `emissive`, or through `linearToSrgb` into `baseColor` of an `unlit` surface. Without Environment Lighting they return the camera's sky gradient (Sky Top / Horizon / Ground, linear) in that direction, so a shader can call them unconditionally. A reflection for water:

```wgsl
let r = reflect(-in.viewDirection, n);
out.emissive = sampleEnvironment(r, 0.05) * fresnel;
```

**Atlases and MSAA 4x.** With [MSAA 4x](Graphics-Settings.md#anti-aliasing) a pixel on a triangle's edge is shaded at its center, which can lie just outside the triangle, so `uv` runs a little past the edge there. A shader that derives an atlas tile from `uv` with `floor()` then picks the neighbouring tile on those pixels and draws dotted seams along the edges. Keep each face's UVs a few texels inside its tile (padded atlas cells) so the tile pick has a margin. Sampling a texture needs nothing extra: texels inside a surface stay exactly as without anti-aliasing.

Optional vertex stage. Change any field and return it:

```wgsl
struct VertexData {
	localPosition: vec3<f32>,
	localNormal: vec3<f32>,
	worldPosition: vec3<f32>,
	worldNormal: vec3<f32>,
	uv: vec2<f32>,
	color: vec4<f32>,
	model: mat4x4<f32>,    // object-to-world matrix
};
fn vertex(v: VertexData) -> VertexData
```

The shadow moves with the vertex offset: the shadow pass runs `fn vertex` too. Built-in primitives are coarse (a Plane is two triangles), so use a subdivided custom mesh for waves you want to see.

#### Reading the scene behind (@sceneInputs)

Water, glass, ice and heat haze need what lies behind them: refraction bends it, depth fades it. Add `// @sceneInputs` to a blended Mesh3D shader and its `fn surface` can call:

| Helper | Returns |
|---|---|
| `sampleSceneColor(uv: vec2<f32>) -> vec3<f32>` | The scene behind at `uv` (pass `in.screenUV`, plus an offset for refraction): display (sRGB) colour after tone mapping, like a PostProcess shader's `screenColor` (above 1 for light brighter than white when [HDR scene color](3D.md#hdr-scene-color) is on). Use `srgbToLinear` before mixing it into `emissive`. Safe in branches. |
| `sampleSceneDepth(uv: vec2<f32>) -> f32` | Raw depth of the opaque scene, 0 near and 1 far; 1 where nothing was drawn. With MSAA the nearest sample. |
| `sceneWorldPosition(uv: vec2<f32>, depth: f32) -> vec3<f32>` | The world position seen at `uv` with that depth: compare it with `in.worldPosition` for the thickness of water in front of the ground. |
| `sceneDepthDifference(uv: vec2<f32>, fragmentWorldPosition: vec3<f32>) -> f32` | Metres from this fragment to the scene surface behind it along the view ray (pass `in.worldPosition`): depth fade, shore foam, soft intersections. `1e6` where nothing is behind. |
| `hasSceneInputs() -> bool` | `false` when the scene could not be captured (see below); the helpers then return black and depth 1. |

```wgsl
// @name Clear Water
// @target Mesh3D
// @blend Alpha
// @sceneInputs

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let n = normalize(in.worldNormal);
	let behind = srgbToLinear(sampleSceneColor(in.screenUV + n.xz * 0.03));
	let ground = sceneWorldPosition(in.screenUV, sampleSceneDepth(in.screenUV));
	let depth = max(in.worldPosition.y - ground.y, 0.0);
	let t = exp(-vec3<f32>(0.45, 0.1, 0.08) * depth);
	out.unlit = true;
	out.baseColor = vec3<f32>(0.0);
	out.emissive = behind * t + vec3<f32>(0.0, 0.05, 0.06) * (1.0 - t);
	out.alpha = 1.0;
	return out;
}
```

- Such surfaces draw after every other mesh, far to near, and write no depth by default. Add `// @depthWrite true` for a surface that can hide itself, such as an ocean with wave crests: its triangles then occlude each other correctly in any order (the engine copies the scene depth once per camera for this, and `discard` transparent fragments so they do not write depth). The scene they read contains the opaque meshes and the blended surfaces without `@sceneInputs`, not each other.
- Capturing needs the camera to render offscreen: MSAA 4x, any post-processing (FXAA, bloom, colour grading, custom effects), a render scale below 1 and the editor's views all do. A camera that draws straight into the window (no anti-aliasing, no post-processing) has nothing to read: `hasSceneInputs()` is `false` there, so give the shader a fallback (for example the old alpha-only look).
- Costs one copy of the colour target per frame (a resolve with MSAA) while such a surface is visible; nothing otherwise.

#### Planar reflection (@reflection)

Add `// @reflection` to a Mesh3D shader (opaque or blended, with or without `@sceneInputs`) to read the mirror image a [Planar Reflection](3D.md#reflections) component renders for the camera:

| Helper | Returns |
|---|---|
| `sampleReflection(uv: vec2<f32>) -> vec3<f32>` | The scene mirrored at the Planar Reflection plane, seen at screen `uv` (pass `in.screenUV`, plus an offset from your wave normal for ripples): display (sRGB) colour after tone mapping, like `sampleSceneColor`. Use `srgbToLinear` before mixing it into `emissive`. Black without a reflection. Safe in branches. |
| `hasReflection() -> bool` | `false` when the scene has no enabled Planar Reflection, the camera is on or below its plane, or in the editor's outline and picking passes; keep a fallback (for example your sky colour). |

```wgsl
// @name Mirror Water
// @target Mesh3D
// @blend Alpha
// @sceneInputs
// @reflection

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let n = normalize(in.worldNormal);
	let fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(n, in.viewDirection), 0.0), 5.0);
	var reflected = vec3<f32>(0.55, 0.7, 0.85);
	if (hasReflection()) {
		reflected = srgbToLinear(sampleReflection(in.screenUV + n.xz * 0.04));
	}
	let behind = srgbToLinear(sampleSceneColor(in.screenUV));
	out.unlit = true;
	out.baseColor = vec3<f32>(0.0);
	out.emissive = mix(behind, reflected, fresnel);
	out.alpha = 1.0;
	return out;
}
```

- The reflection is mirrored at the plane only; for a displaced wave surface offset the lookup by the wave normal (scaled down with distance) instead of reflecting per vertex. The sky in the image already includes the camera's Skybox material, so it can replace an analytic sky reflection.
- Surfaces with `@reflection` are not drawn into the mirror image themselves. The image is rendered once per camera and frame when the scene has an enabled Planar Reflection, whether or not such a surface is visible.
- Calling `sampleReflection` or `hasReflection` without the directive is a compile error naming the missing `@reflection`. The helpers use bind group 3.

#### Picking and culling with fn vertex

The engine cannot tell from WGSL how far `fn vertex` moves a vertex, so the CPU never runs it. Declare `// @displacement 0.5`, the farthest your `fn vertex` moves any vertex in local units. That value is a contract:

- **Culling.** Camera and shadow culling test the mesh bounds grown by `@displacement` on every side. A mesh whose shader has `fn vertex` but no `@displacement` is never culled. A value that is too small lets culling drop a mesh whose moved surface is still on screen or still casts a shadow.
- **Shadows of cut-out shapes.** Where `fn surface` calls `discard`, the mesh casts no shadow and no ambient occlusion either: leaves cast leaf-shaped shadows. Only shaders that contain `discard` pay for it, because their shadow pass has to run `fn surface`. Zero alpha alone is not a hole.
- **Selection and bounds picking.** The orange outline follows the visible surface after vertex displacement and fragment discard. **F** and the bounds picker use the expanded bounds. A diagnostic box shows the undeformed mesh bounds in light blue when `@displacement` is declared and red when it is missing.
- **Editor View clicks.** A click in the 3D Editor View on a scene with such meshes draws those meshes once more, for the clicked pixel only, through their own `fn vertex` and `fn surface`, and reads the depth back. The selection follows the surface you see: clicking the moved surface selects the mesh, and clicking where the mesh would be without the shader does not. Fragments that `discard` or return zero alpha are not a surface. The pixel is the one the view itself renders under the cursor, so a scaled or resized Editor View picks the same surface. The selection is applied a few frames after the click, once the GPU result arrives. The editor never waits for it.
- **Fallback.** Bounds picking with the grown box remains the fallback: for meshes the pick could not draw, if the readback takes longer than 500 ms or fails, in the Triangle draw mode, with lighting off in the view, and beyond 256 such meshes in one pick. The Log then says `Selected '<name>' by its bounds grown by @displacement (<reason>)`, because the box can miss the visible surface or claim empty space.
- **Diagnostics.** A Mesh3D shader with `fn vertex` and no `@displacement` gets a warning in the material's Inspector and in `funke validate` (`--strict` counts it). When a surface pick finds the moved surface farther outside the mesh bounds than the declared `@displacement`, the Log warns with the measured distance: `<shader>: fn vertex moves the surface at least 1.500 units outside the mesh bounds, more than its @displacement 0.250`. The measurement is one point under the cursor, so it only proves a value too small. It never proves that a declared value is large enough; the true maximum of your `fn vertex` can be larger.

The surface pick runs `fn vertex` with the same time, material values and camera as the frame that drew the view. `in.screenUV` in `fn surface` does not match the view during the pick, so a `discard` that depends on it decides differently there. Games are not affected: the pick exists only in the Editor View. For gameplay picking use colliders ([C# mouse picking](3D.md#c-mouse-picking)).

### Sprite2D

```wgsl
struct SurfaceInput {
	worldPosition: vec2<f32>,
	uv: vec2<f32>,          // texture UV (the sprite-sheet slice when one is set)
	quadUV: vec2<f32>,      // 0..1 across the sprite, (0,0) = top left
	screenUV: vec2<f32>,
	color: vec4<f32>,       // the Sprite Renderer's Color
	texColor: vec4<f32>,    // the sprite's texture sampled at uv
};
struct SurfaceOutput { color: vec4<f32> };
```

`mainTexture` / `mainSampler` are the sprite's texture, for sampling at other UVs. An optional `fn vertex(v: VertexData) -> VertexData` gets `worldPosition` (vec2), `uv`, `quadUV` and `color`. UI masks still apply. In the filled sprite pass, consecutive visible sprites batch only while material GUID, texture and mask remain equal. Sorting layer, order and draw index take precedence. A material can therefore appear in several draw calls: an A/B/A sequence is three runs even when A and B use the same shader.

Reuse one `.material` asset when sprites need the same live properties. Repeated references to its GUID already share the library entry and GPU bindings; unchanged packed uniform bytes are not uploaded again. Separate assets with identical values still have separate identities and runs. Sharing a material also shares later edits, so retain separate assets for independently changing states. Shader names or shader identity alone cannot establish equivalent material properties, textures or samplers. Do not reorder transparent sprites merely to group their materials.

The [material batching harness](../../../scripts/benchmarks/material-batching/README.md) compares 10,000 visible sprites at 1280×720 with 1/10/100/1,000 referenced materials, plus shared-asset and interleaved controls. It records actual draw calls, isolated CPU-submit and GPU-pass distributions, raw samples, screenshots and build/device identity using the [benchmark result contract](../Editor/Benchmark-Results.md). It also checks transparent A/B/A compositing and later material mutation. The generated measurement report states the observed limit of the captured device/workload; neither the fixture nor a single device result supplies a general FPS guarantee.

In the [3 November 2026 RX 7800 XT / Direct3D12 measurement](Material-Batching-Measurements.md), 1,000 grouped material instances produced 1,000 draws and **1.764 ms CPU-submit P95**; the shared-material control produced one draw and **0.308 ms P95**, with identical pixels. Interleaving 1,000 instances produced 10,000 draws and **17.201 ms P95**. GPU timestamps had **65.536 µs quantization**, preventing fine comparisons among the small grouped/shared GPU intervals. These are isolated pass measurements, not application FPS.

### UI

`@target UI` shaders use exactly the Sprite2D inputs above and go into an Image's **Material** slot (C#: `Image.Material`). `quadUV` spans the whole image; with Image Type Sliced or Tiled each 9-slice part or tile is its own quad, so it spans that part. Masks and the UI's draw order still apply, and images batch only with images of the same material. A Sprite2D shader works in the slot as well.

### PostProcess

```wgsl
struct SurfaceInput {
	uv: vec2<f32>,          // 0..1, (0,0) = top left
	pixel: vec2<f32>,       // fragment position in pixels
	screenColor: vec4<f32>, // the image so far, at uv
};
struct SurfaceOutput { color: vec4<f32> };
```

Sample other positions with `textureSample(screenTexture, screenSampler, uv)`:

```wgsl
// @name Wobble
// @target PostProcess
// @property float strength = 0.01 range(0, 0.1)
// @property color tint = (1.0, 0.85, 0.7, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	let offset = vec2<f32>(sin(in.uv.y * 30.0 + globals.time * 3.0), cos(in.uv.x * 30.0 + globals.time * 2.0)) * material.strength;
	let c = textureSample(screenTexture, screenSampler, in.uv + offset);
	var out: SurfaceOutput;
	out.color = vec4<f32>(c.rgb * material.tint.rgb, c.a);
	return out;
}
```

Add a **Post Processing** component to the main camera or to each [explicit camera view](3D.md#split-screen-and-camera-outputs) (Camera 2D or Camera 3D) and use **Custom Effects → Add Effect** to build a list of up to 16 materials. Use **Up**, **Down**, **Enabled** and **Remove** to edit individual passes. The Inspector flags materials without a valid PostProcess shader. In C# read the array from `PostProcessing2D.CustomEffects`, edit it and assign it back. Each entry holds a 64-bit material ID and an enabled flag.

The serializer reads the old four GUIDs in their original order, including empty slots. Extended lists use `customEffectsVersion` 1 and `disabledEffects` as a bit mask. Invalid versions, malformed IDs and oversized lists log an error and leave the prior chain intact. The managed setter rejects more than 16 entries. Intermediate passes alternate between two reusable targets. The GPU regression draws five passes, then a different view with one pass disabled.

On a Camera 3D the effects process the 3D image; UI and 2D overlays are drawn on top afterwards. They run in slot order after the built-in effects (bloom, color grading, …). A slot whose material is missing or has no shader is skipped. A shader targeting another pass produces the diagnostic fallback color. `@blend`, `@cull` and `@depthWrite` don't apply to post effects.

Camera 3D post effects receive the camera matrices in `globals` and these scene helpers:

| Input | Meaning |
|---|---|
| `sampleSceneDepth(uv)` | Opaque scene depth: 0 near, 1 far. With MSAA, returns the nearest covered sample. |
| `sceneWorldPosition(uv, depth)` | Reconstructs world position from that depth and the current camera. |
| `sampleSunVisibility(worldPosition)` | Filtered visibility in the main directional light's shadow map; returns 0 outside its coverage or without shadows. With [shadow cascades](Graphics-Settings.md#shadow-cascades) it picks and blends the cascades for the position itself. |
| `scene.sunDirection.xyz`, `scene.sunRadiance.rgb` | Direction towards the shadowed sun and its linear radiance. |
| `scene.flags.x`, `scene.flags.z` | 1 when scene depth / sun shadows are available. Both are 0 for Camera 2D. |
| `scene.shadowParams.w` | Shadow coverage distance in world units. |
| `scene.shadowParams.z` | Number of shadow cascades (1 = one map). |

These support ray-marched single scattering: integrate from the camera to the visible surface, sample sun visibility at every step, and attenuate with `exp(-density * stepLength)`. Transparency without depth writes is absent from the depth buffer. Depth coordinates refer to the original image, so put geometric effects before any custom UV distortion; built-in lens distortion also changes their correspondence. The scene color has already been tone mapped; use `srgbToLinear` / `linearToSrgb` when combining it with linear scattering. For sky pixels, bound the integration distance instead of marching to the far plane.

`screenColor` and `out.color` are display (sRGB-encoded) colors on every platform. When the last effect writes straight to a window whose swap chain encodes to sRGB itself, the engine converts `out.color` so the screen shows the same value as the editor; the shader needs no platform check. (Funke chooses a Unorm swap chain whenever the driver offers one; `RenderSettings.PresentsSrgb` reports the rare exception.)

### Skybox

```
struct SurfaceInput {
	direction: vec3<f32>,    // world-space view direction through the pixel (normalized)
	panoramaUv: vec2<f32>,   // equirectangular UV of direction (u around the horizon, v top to bottom)
	sunDirection: vec3<f32>, // towards the main Directional Light
	sunColor: vec3<f32>,     // its color, pulled towards white
	hasSun: f32,             // 1 when the scene has one
	sunCosRadius: f32,       // cos of the camera's Sun Size
};

struct SurfaceOutput {
	color: vec3<f32>,        // display (sRGB) color; the engine converts it for the screen
};
```

Helpers: `rotateY(direction, degrees)`, `directionToPanoramaUv(direction)` and `addSun(color, in)` (the sun disc and glow of the built-in sky). Sample textures with `textureSampleLevel(tex, texSampler, uv, 0.0)`: the sky picks a texture per direction, and WGSL only allows plain `textureSample` outside such branches. The sky is drawn behind everything as one full-screen pass, so `@blend`, `@cull` and `@depthWrite` don't apply. **Create → Skybox Shader** writes the Gradient, 6-Sided and Panoramic shaders into the project as starting points.

```wgsl
// @name Night Sky
// @target Skybox
// @property color zenith = (0.02, 0.03, 0.10, 1)
// @property color horizon = (0.12, 0.10, 0.25, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	let t = clamp(in.direction.y, 0.0, 1.0);
	let stars = step(0.9985, fract(sin(dot(floor(in.direction * 400.0), vec3<f32>(12.9898, 78.233, 37.719))) * 43758.5453));
	out.color = mix(material.horizon.rgb, material.zenith.rgb, sqrt(t)) + vec3<f32>(stars) * t;
	return out;
}
```

## Compute shaders

A `// @target Compute` shader runs general GPU work: simulations, FFTs, heightfields, procedural textures. Scripts dispatch it; Mesh3D shaders read its results through a material in the same frame.

```wgsl
// @name Ripple Heights
// @target Compute
// @property float speed = 2
// @property storageTexture heights r32float

@compute @workgroup_size(8, 8, 1)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = textureDimensions(heights);
	if (id.x >= size.x || id.y >= size.y) { return; }
	let uv = vec2<f32>(id.xy) / vec2<f32>(size);
	let h = 0.3 * sin(length(uv - 0.5) * 40.0 - globals.time * params.speed);
	textureStore(heights, vec2<i32>(id.xy), vec4<f32>(h, 0.0, 0.0, 1.0));
}
```

- **Entry points.** Every `@compute @workgroup_size(x[, y[, z]]) fn <name>(...)` is a kernel; the attributes may come in either order. The sizes must be integer literals (`8`, `64u`) so the engine can check them. Without a kernel the shader is rejected. `fn surface`/`fn vertex` are not used.
- **Values.** Number properties are read as `params.<name>` (not `material`); `globals.time`, `globals.deltaTime` and `globals.frame` are available. `params` is reserved.
- **Resources.** `// @property storageTexture <name> <format> [read|write|read_write]` (default `write`) and `// @property buffer <name> <wgsl type> [read|read_write]` (default `read_write`). `// @property texture <name>` samples an imported texture (`textureSampleLevel`). All kernels of one file share these bindings, and every `storageTexture`/`buffer` property needs a resource before any of its kernels is dispatched.
- **Formats.** `r32float`, `rgba16float` and `rgba32float`: the float formats every WebGPU device (desktop, Android, Web) can write from a compute shader. `read_write` access needs `r32float`; for the others read one texture and write another (ping-pong). Any other format is an error on its line.
- **Buffer types.** Any WGSL type, e.g. `vec4<f32>`, `f32`, `u32`, `mat4x4<f32>` or a struct declared in the file. For the built-in types the `ComputeBuffer` stride is checked against the element size (`vec3<f32>` elements are 16 bytes in an array); structs are not checked.

### Reading results in Mesh3D shaders

A Mesh3D shader declares the same resources read-only. Its `fn vertex` and `fn surface` read them like textures:

```wgsl
// @target Mesh3D
// @property storageTexture heights r32float
// @displacement 0.3
fn vertex(v: VertexData) -> VertexData {
	var o = v;
	o.positionOffset.y = textureSampleLevel(heights, heightsSampler, v.uv, 0.0).r;
	return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }
```

`storageTexture` properties are bound as `texture_2d<f32>` with a sampler that repeats: bilinear for `rgba16float`, nearest for the 32-bit formats (WebGPU cannot filter those without an optional feature, so interpolate yourself or use `rgba16float`). Vertex stages must use `textureSampleLevel`. `buffer` properties are `var<storage, read>` arrays (`heights[i]`). Asking for `write` or `read_write` in a Mesh3D shader is an error. Storage properties are only allowed in Mesh3D and Compute shaders. While a material has no resource for a property the shader reads zeros.

### C# API

```csharp
ComputeShader waves = ComputeShader.Load("Shaders/RippleHeights.wgsl")!;   // or a ComputeShader field (asset picker)
var heights = new RenderTexture(256, 256, RenderTextureFormat.R32Float);    // R32Float, RGBA16Float, RGBA32Float
var points = new ComputeBuffer(1024, 16);                                    // count, stride in bytes
points.SetData(myVector4Array);

waves.SetFloat("speed", 3f);                     // SetInt, SetVector, SetColor as well
waves.SetTexture("heights", heights);            // storageTexture: RenderTexture; texture: an imported Texture
waves.SetBuffer("points", points);
waves.Dispatch(256 / 8, 256 / 8);                // first kernel, workgroup counts x, y[, z]
waves.Dispatch("main", 32, 32);                  // a named kernel
waves.DispatchThreads("main", 256, 256);         // rounds up by the kernel's @workgroup_size
Vector3Int size = waves.GetWorkgroupSize("main");

Material water = GetComponent<MeshRenderer>()!.Material!;
water.SetTexture("heights", heights);            // read by the Mesh3D shader
water.SetBuffer("points", points);
```

- **Order in the frame.** `Dispatch` queues the kernel with the property values and resources set *at that call*, so one `ComputeShader` object can run a sequence of passes with different parameters (the FFT recipe below does 18 per frame). The engine records every queued dispatch, in call order, into one compute pass after the scene update (`OnFixedUpdate`, `OnUpdate`, coroutines, scene systems) and before any camera renders, in the editor as in players. WebGPU orders the dispatches and the draws that follow; no barrier calls are needed. Dispatches queued later in a frame run before the next frame's cameras.
- **Errors.** A dispatch that cannot run (shader not compiled, unknown kernel, a storage property without a resource, a format or stride that doesn't match, more than 65535 workgroups per dimension, one resource written by two bindings) returns `false`, logs one clear message per problem and is skipped; it never breaks the frame. `RenderTexture` and `ComputeBuffer` constructors throw when the size, format or stride is not supported.
- **Lifetime.** `RenderTexture` and `ComputeBuffer` live until `Destroy()`/`Dispose()` or the end of Play mode, like runtime meshes. Destroying one that a material still references makes the material read zeros. Material assignments of these objects are runtime-only.
- **Not provided:** reading results back to the CPU in the same frame, async compute, 3D or array storage textures.

Bolt has no compute API yet.

### Limits

Checked when the shader is parsed (portable WebGPU limits) and again against the device when it compiles:

| Limit | Value (portable default) |
|---|---|
| Workgroup size | x, y ≤ 256, z ≤ 64, x·y·z ≤ 256 invocations |
| Workgroups per dispatch dimension | 65535 |
| Storage textures per Compute shader | 4 |
| Storage buffers per shader stage | 8 |
| `storageTexture`/`buffer` properties per shader | 8 |
| Mesh3D: textures + storage textures | 16 sampled textures and 16 samplers per stage minus the engine's own (2 shadow maps; 3 more with `@sceneInputs`) |
| RenderTexture side / ComputeBuffer size | device `maxTextureDimension2D` / `maxStorageBufferBindingSize` (128 MiB) |

`funke validate` compiles Compute shaders and creates every kernel's pipeline on a headless device, so wrong bindings, unsupported formats, workgroup sizes and too much `var<workgroup>` memory are reported with their line before the game runs.

### Recipe: FFT ocean

A Tessendorf ocean on a 256 × 256 grid, as in the example project `bin-int/_agent/FftOcean` (shaders in `Assets/Shaders`, script `Assets/Scripts/FftOcean.cs`):

1. **Spectrum** (`OceanSpectrum.wgsl`, `rgba32float` write): per texel, a Phillips spectrum `h0(k)` with Gaussian random numbers from a hash, advanced to `h(k,t) = h0(k)e^{-iωt} + conj(h0(-k))e^{iωt}` (with the `e^{+ikx}` transform below, waves travel along `k`) with `ω = √(g|k|)`. The texel stores two complex values: `rg` = height `h`, `ba` = `Dx + i·Dz` with `D = i k/|k| h` (sharp crests, flat troughs) (two real signals in one complex transform).
2. **Inverse FFT** (`OceanFft.wgsl`, `source` read, `destination` write): one radix-2 Stockham pass per dispatch, twiddles computed in the shader. 8 horizontal passes (`stage` = 1, 2, … 128), then 8 vertical, swapping two `RenderTexture`s after each `Dispatch`.
3. **Finalize** (`OceanFinalize.wgsl`): undoes the spectrum centring with `(-1)^(x+y)` and writes the displacement (`rgba16float`, metres; horizontal part times `choppiness`) and the normal texture (`rgba16float`, `w` = Jacobian; below 1 the surface folds and foam forms) from central differences.
4. **Water surface** (`OceanSurface.wgsl`, Mesh3D): `fn vertex` adds the displacement (`positionOffset`), `fn surface` uses the normals, view-dependent water colour and foam from the Jacobian. The grid mesh's UVs are world x/z divided by the patch size, so the 80 m patch tiles.

The script queues 1 + 16 + 1 dispatches in `OnUpdate`. Measured with `FUNKE_FRAME_TRACE` (GPU pass timestamps, Radeon RX 7800 XT, D3D12): the compute pass takes 0.078 ms per frame, the ocean's mesh pass (65k vertices) 0.16 ms; the script's `OnUpdate` 0.026 ms CPU. On a Pixel 9a (Mali-G715, Vulkan, Development build with the `AndroidBench` profile, which logs `[Bench]` lines) the scene holds 60 fps with 1 and with 8 simulations per frame; the GPU clock rises from 300–420 MHz (1) to up to 940 MHz (8). With 32 and 64 simulations per frame the frame takes 27.0 and 51.3 ms, so one simulation (18 dispatches at 256²) costs about 0.76 ms of GPU-bound frame time at full clock. There is no per-pass GPU timer on Android, so these are frame-time slopes.

## Rendering conventions

What shaders can rely on, on every platform and in the editor:

| Convention | Consequence for your shader |
|---|---|
| Colors are stored display-encoded (sRGB) between passes, also in the 3D pass's floating-point intermediate. Lighting runs in linear space and is tone mapped and encoded at the end of the Mesh3D pass. | A PostProcess effect reads and writes display colors. Decode with `srgbToLinear` before doing linear math, encode again with `linearToSrgb`. |
| Blending is in display space: sprites, UI and alpha-blended materials composite like the editor's RGBA8 Unorm Game View. | Results match between editor and players; don't compensate per platform. |
| Sprite2D, UI and blended Mesh3D output use straight (non-premultiplied) alpha: `src.rgb * src.a + dst.rgb * (1 - src.a)`. | Return unpremultiplied `rgb`. If you composite several layers in premultiplied form, divide by alpha once at the end. |
| UVs have their origin at the top left (V grows downwards). glTF already does; the OBJ importer flips V (`v' = 1 - v`) on import. | Atlas coordinates authored bottom-up in an OBJ arrive flipped; use `1.0 - uv.y` only when you need the file's original value. |
| On a Camera 3D, post-processing (built-in effects such as Pixelated and custom effects alike) applies to the 3D image. Screen-space UI and 2D overlays are drawn afterwards and stay sharp. | Pixelate or tint the world without affecting the HUD; for a pixelated HUD, render it into the world or a texture. |
| `.material` assets are shared, live objects (see [C# API](#c-api)). | Script changes reach every user of the material and outlive the scene; reset them when your script ends. |

## Hot reload and errors

In the editor, a shader file is re-read within half a second of being saved, and the change shows immediately in every view. Materials pick up changes the same way.

Errors go to the Log panel with file and line:

```
[Shader] Assets/Shaders/WaterSprite.wgsl(11): error: unable to parse right side of + expression
[Shader] Assets/Shaders/WaterSprite.wgsl: keeping the last version that compiled
```

- A broken edit keeps the last version that compiled, so the game keeps drawing while you fix it.
- A shader that never compiled draws **magenta** (meshes and sprites) or tints the screen magenta (post effects). The same happens when a material's shader targets something else, for example a Mesh3D shader on a sprite. A warning in the Log panel says so.
- The material's Inspector lists the current errors and warnings under the Shader field.
- Nothing crashes: header mistakes, WGSL errors and pipeline errors are all caught and reported once per change.

Errors in the template part of the generated shader, usually a wrong signature of `fn surface` or `fn vertex`, are reported on the shader file with a hint and the template line. Don't declare `@group`/`@binding` variables or `vs_main`/`fs_main` yourself: the template owns them, and the parser rejects them with a clear message. A UTF-8 byte-order mark (saved by some Windows editors) is fine.

## C# API

Materials are shared, live assets. Changes made from scripts affect every renderer that uses the material on the next frame and are not written to the file.

```csharp
SpriteRenderer sprite = GetComponent<SpriteRenderer>()!;
Material water = sprite.Material!;                  // or AssetManager.Load<Material>("Materials/Water.material")

water.SetFloat("speed", 3.0f);
water.SetColor("shallow", new Color(1.0f, 0.9f, 0.2f, 1.0f));
water.SetVector("scale", new Vector2(4, 2));        // Vector2, Vector3 or Vector4
water.SetTexture("noise", AssetManager.Load<Texture>("Textures/Noise.png"));

float speed = water.GetFloat("speed");              // the shader's default while the material has no value
bool hasDeep = water.HasProperty("deep");
ulong shader = water.ShaderUUID;                    // 0 = standard PBR shader; settable

sprite.Material = otherMaterial;                    // null = the standard sprite shader
```

`range` limits apply to scripted values too. Setting a value whose type doesn't fit the declaration (for example `SetFloat` on a color, or `SetTexture` on a float) changes nothing and logs a warning.

A material asset exists once per process, not once per scene: every scene instance, prefab copy and loaded scene that references it sees the same values. In the editor, values a script set during Play mode remain after Play mode stops (until the file changes on disk), and the next Play session starts with them. Scripts that animate material properties should restore the defaults in `OnDestroy`, or give each user its own `.material` asset.

## Builds and `funke validate`

Game builds include every shader that a shipped material references, and every texture its properties use (the build's asset pruning follows the GUIDs). Shaders are compiled when first drawn, on the player's GPU.

`funke validate` parses and compiles every `.wgsl` file under `Assets/` (with a headless GPU device, no window), reports errors with line numbers, and checks that each material's `"shader"` GUID points at a `.wgsl` file:

```
error: Assets/Shaders/Typo.wgsl: line 3: unresolved value 'undefinedThing'
error: Assets/Materials/Lava.material: shader: GUID 123 matches no .meta; the material draws with the fallback shader
```

## Limits

- Culling, framing and bounds picking use the mesh bounds expanded by the `@displacement` you declare. Editor View clicks use a GPU surface pick for meshes moved by `fn vertex`, with the bounds as fallback ([Picking and culling](#picking-and-culling-with-fn-vertex)).
- Shaders and their render pipelines compile on first use; a large shader can cause a short hitch the first time it appears. Call `Renderer3D.Prewarm(entity)` on a loading or title screen to compile them (and upload meshes and textures) for an entity tree that is not visible yet, disabled entities included. `Renderer3D.Prewarm(scene)` does the same for every renderer of a loaded scene. Spread big sets over several frames: the work runs synchronously during the scene's next rendered frames, and the log reports what it created and how long it took ([3D](3D.md#rendering)). Pipelines a frame needs at the same time compile in parallel (not on Web). Compiled results are kept on disk, so only the first launch on a machine, or the first after a driver or shader change, pays for them ([Startup processes](Startup-Processes.md)).
- Compute shaders are covered in [Compute shaders → Limits](#limits-1).
- Only `.wgsl` files are selectable shaders. Legacy `.vs`, `.fs`, `.vert`, `.frag`, `.glsl`, `.hlsl` and `.shader` files remain editable source files, marked **Source only** in the Project panel. Dropping them into a shader slot explains that they must be ported to WGSL; Funke does not modify or convert them automatically.

### Hardware texture budget verification

The rebuilt Windows Release suite used the Radeon RX 7800 XT D3D12 backend. Mesh3D, Sprite2D, UI, PostProcess and Skybox all accepted 0 and 6 textures and rejected 7 and 16. In the sprite render test, adding a seventh texture named `image6` produced the expected diagnostic and preserved the previous framebuffer pixels. Restoring the shader updated both shared material references.
