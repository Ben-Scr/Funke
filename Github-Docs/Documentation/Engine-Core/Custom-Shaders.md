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
| `// @target <target>` | `Mesh3D`, `Sprite2D`, `UI`, `PostProcess`, `Skybox` | `Mesh3D` |
| `// @blend <mode>` | `Opaque`, `Alpha`, `Additive` | `Opaque` for Mesh3D, `Alpha` for Sprite2D/UI |
| `// @cull <mode>` | `Back`, `Front`, `None` | `Back` for Mesh3D, `None` otherwise |
| `// @depthWrite <bool>` | `true`, `false` | `true` for Opaque, `false` otherwise |
| `// @displacement <distance>` | farthest `fn vertex` moves a vertex, in local units | `0` |
| `// @property ...` | see below | — |

A Mesh3D shader with `@blend Alpha` or `Additive` is drawn with the transparent meshes: after the opaque ones, sorted back to front. Its alpha comes from `SurfaceOutput.alpha`. An unknown directive is a warning, so ordinary comments such as `// @todo` don't break a shader.

## Properties

```
// @property <type> <name> [= <default>] [range(<min>, <max>)]
```

| Type | WGSL type in `material.<name>` | Default syntax | Inspector |
|---|---|---|---|
| `float` | `f32` | `1.5` | drag field, or slider with `range` |
| `vec2`, `vec3`, `vec4` | `vec2<f32>` … `vec4<f32>` | `(1, 2)` or a single number for every component | vector field |
| `color` | `vec4<f32>` | `(r, g, b[, a])` or `#RRGGBB[AA]` | color picker |
| `texture` | `texture_2d<f32>` named `<name>`, plus a sampler `<name>Sampler` | `white`, `black`, `gray` or `normal` | texture picker |

Values are read in WGSL as `material.speed`, `material.deep` and so on. Textures are sampled with `textureSample(noise, noiseSampler, uv)`. A texture uses its own import settings (filter, wrap); while the material assigns none, the default from the declaration is used. Colors are sRGB, like every other color in the editor. `range` clamps the value both in the Inspector and at runtime. A shader can have up to 6 texture properties. Property names must be valid WGSL identifiers, must not start with `fnk_`, and must not repeat a name the template uses (`globals`, `material`, `surface`, …).

The material stores its values under `"properties"`. Properties the shader doesn't declare (anymore) are kept, so switching between shaders loses nothing. A missing value, or one of the wrong type, falls back to the shader's default.

The six-property layout limit applies to every target. Before GPU compilation the device's per-stage sampled-texture and sampler limits are checked as well. The effective budget is `min(6, texture limit - reserved textures, sampler limit - reserved samplers)`:

| Target | Reserved textures | Reserved samplers |
|---|---:|---:|
| Mesh3D | 2 (directional and point/spot shadow maps) | 1 |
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

A number is a `float`, an array of 2–4 numbers a `vec`, an `{r,g,b,a}` object a `color`, a string a texture GUID. A material without `"shader"` (or `"0"`) uses the standard PBR shader and its usual fields.

The whole file format, including the standard PBR fields, is described by a JSON Schema: `funke schema material` ([material.schema.json](../../../Funke-CLI/schemas/material.schema.json)).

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

The result is lit like the standard material: every directional, point and spot light, the shadow of the main directional light and of point/spot lights with Cast Shadows, sky ambient, exposure, tone mapping and the camera's distance fog. Set the material's `"fog": false` for surfaces that fade on their own (clouds, a sky dome).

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

#### Picking and culling with fn vertex

The engine cannot tell from WGSL how far `fn vertex` moves a vertex, so the CPU never runs it. Declare `// @displacement 0.5`, the farthest your `fn vertex` moves any vertex in local units. That value is a contract:

- **Culling.** Camera and shadow culling test the mesh bounds grown by `@displacement` on every side. A mesh whose shader has `fn vertex` but no `@displacement` is never culled. A value that is too small lets culling drop a mesh whose moved surface is still on screen or still casts a shadow.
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

Errors go to the Console with file and line:

```
[Shader] Assets/Shaders/WaterSprite.wgsl(11): error: unable to parse right side of + expression
[Shader] Assets/Shaders/WaterSprite.wgsl: keeping the last version that compiled
```

- A broken edit keeps the last version that compiled, so the game keeps drawing while you fix it.
- A shader that never compiled draws **magenta** (meshes and sprites) or tints the screen magenta (post effects). The same happens when a material's shader targets something else, for example a Mesh3D shader on a sprite. A warning in the Console says so.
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
- Shaders and their render pipelines compile on first use; a large shader can cause a short hitch the first time it appears. Call `Renderer3D.Prewarm(entity)` on a loading or title screen to compile them (and upload meshes and textures) for an entity tree that is not visible yet, disabled entities included. `Renderer3D.Prewarm(scene)` does the same for every renderer of a loaded scene. Spread big sets over several frames: the work runs synchronously during the scene's next rendered frames, and the log reports what it created and how long it took ([3D](3D.md#rendering)). Programs and pipelines are kept in memory for the current GPU device only; nothing is cached on disk between runs, and no compiled result is reused across devices or drivers.
- Only `.wgsl` files are selectable shaders. Legacy `.vs`, `.fs`, `.vert`, `.frag`, `.glsl`, `.hlsl` and `.shader` files remain editable source files, marked **Source only** in the Asset Browser. Dropping them into a shader slot explains that they must be ported to WGSL; Funke does not modify or convert them automatically.

### Hardware texture budget verification

The rebuilt Windows Release suite used the Radeon RX 7800 XT D3D12 backend. Mesh3D, Sprite2D, UI, PostProcess and Skybox all accepted 0 and 6 textures and rejected 7 and 16. In the sprite render test, adding a seventh texture named `image6` produced the expected diagnostic and preserved the previous framebuffer pixels. Restoring the shader updated both shared material references.
