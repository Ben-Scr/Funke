# Lighting 2D

`Funke.Lighting2D` is an optional external package for world lighting. It adds colored point lights, ambient illumination and rectangular or polygon shadow occluders to sprites, tilemaps, terrain, particles and world text. Screen-space UI stays unaffected.

Use an engine build with `Renderer2D::RegisterSceneEffect`, `FullscreenEffect` and the scene surface targets (`SceneSurface2D`, light layers and emission); older beta binaries need updating. In **Package Manager > Search Packages**, click **Refresh registry**, search for `Funke.Lighting2D` and click **Install**. The editor enables the required `Funke.2D` module and compiles the package against your engine. A native C++ toolchain and matching Native SDK or source checkout are required. For manual installation, use the release linked by the [package registry](https://github.com/Ben-Scr/Funke-PackageRegistry/blob/main/index.json).

**Release status (2026-12-16):** the registry release **0.1.1** contains ambient light, colored point lights and *rectangular* shadow occluders. **Polygon occluders, light layers, Light Receiver 2D, emission, soft shadows and normal maps** are in the package source in [Funke-PackageRegistry](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Lighting2D) but not yet in a published release; install the package from a source checkout to use them. The sections below describe the source version and mark these parts.

## Add lighting

Use **Create > 2D Entity > Lighting** or **Add Component > Lighting 2D**:

| Component | Purpose |
|---|---|
| Light 2D | Color, intensity, radius in world units, falloff, shadow casting, source radius (soft shadows) and height (normal maps). |
| Ambient Light 2D | Base illumination; enabled ambient components add together. Also sets the budgets and the shadow quality of the view. |
| Shadow Occluder 2D | A local rectangle (Shape Box) or outline of 3-16 points (Shape Polygon) with offset and opacity, transformed by its entity. |
| Light Receiver 2D | On a renderer's entity: its light layers, emission and normal map. Without it a renderer is in every layer and fully lit. |

Lights use their entity's world position; their radius does not inherit transform scale. Occluders follow position, rotation and scale. Add a sprite separately to make an occluder visible. Selecting a component shows its radius or outline in the Editor View.

With point lights and no ambient component, base illumination is 10%. Add an ambient component with zero intensity for complete darkness. Without any enabled point or ambient light, rendering bypasses the lighting pass. Disabled entities and components do not contribute.

## Light layers and emission

*Not in release 0.1.1; package source only.*

There are 16 light layers. **Light 2D > Light Layers** chooses the layers a light reaches (default: all). Add **Light Receiver 2D** to an entity with a sprite, tilemap, terrain, world text, particle system or 2D mesh to choose its **Light Layers** and **Emission**. A light affects a pixel only where its layers overlap the receiver's layers. Ambient light affects every receiver. A receiver with no layers gets ambient light only.

**Emission** is the share of the color that ignores lighting: 0 is fully lit and 1 is unlit, so the color stays visible in complete darkness. 0.5 keeps half of the color unlit and lights the other half. Emission is exact for semi-transparent and additive renderers: only the renderer's own contribution stays unlit, and anything drawn over it covers it normally. A fragment takes over the pixel's light layers when it is at least half opaque. Fainter fragments, such as soft particle edges, keep the layers of whatever is below them, and additive custom shaders never take them over. Changing the draw order of overlapping receivers of the same kind does not change their lighting.

Scenes, prefabs and C# scripts keep working unchanged: without receivers every pixel is in every layer and fully lit, and no extra render targets are allocated. Only receivers that differ from the default make the 2D pass write two extra targets: emission (RGBA16F) and layers (RGBA8). Additive scenes share a single set of targets, so a light in one scene reaches matching receivers in every rendered scene.

C#: `Light2D.Layers` and `LightReceiver2D.Layers` are `LightLayers` flags (`Layer1` … `Layer16`, `All`, `None`), `LightReceiver2D.Emission` is a float clamped to [0, 1].

## Soft shadows

*Not in release 0.1.1; package source only.*

**Light 2D > Source Radius** is the size of the glowing source in world units. 0 (default) casts hard shadows exactly as before. A larger source gives shadows that are sharp at the occluder and blur with distance. **Ambient Light 2D > Shadow Quality** (Hard, Low, Medium, High; default Medium) sets the accuracy of the view; the lowest setting of all enabled ambient lights wins. Hard ignores the source radius. The result has no noise and does not flicker while the camera or light moves. On the measured desktop GPU soft shadows cost about as much as hard ones; the package README lists errors and times per quality.

## Normal maps

*Not in release 0.1.1; package source only.*

**Light Receiver 2D > Normal Map** gives the sprite or particles on the same entity a relief. **Light 2D > Height** is the light's distance in front of the sprites: low lights bring the relief out, high ones flatten it. The map is a tangent-space texture with green pointing up. It uses the sprite's own UVs, so a normal atlas must have the same layout as the color atlas. Normals turn with rotation, flips and scale.

Everything without a map is flat and keeps exactly its previous brightness: other receivers, missing textures, terrain, tilemaps, world text, 2D meshes and sprites with a custom shader. Ambient light and emission ignore normals. While a map is loaded, the 2D pass writes one more render target (RG16F).

C#: `Light2D.SourceRadius`, `Light2D.Height`, `AmbientLight2D.ShadowQuality` and `LightReceiver2D.NormalMap` (a `Texture`, or `null`).

## Polygon occluders

*Not in release 0.1.1; package source only.*

Set **Shape** to **Polygon** and edit **Points** (local, relative to **Offset**, in order; switching starts from the current rectangle). Supported are simple polygons with 3 to 16 points, convex or concave, in either winding; rotation and negative scale are applied like for rectangles. Self-intersecting or touching edges, repeated consecutive points, zero area, non-finite points and more than 16 points are rejected: the occluder casts no shadow, the Inspector's **Polygon Status** names the problem and the offending edges, the gizmo turns red and the log gets one warning per edit. The points are kept so the outline can be fixed.

Occluders are solid: a ray is blocked when it crosses the outline or either end lies inside it. Pixels inside an occluder are therefore shadowed, and a light placed inside an occluder is blocked in every direction; a light in a concave notch (outside the polygon) lights the notch. Rectangle data keeps the original layout, so existing scenes and prefabs load and save unchanged; polygons are stored with `"version": 2`, `"shape": "polygon"` and a `"points"` array.

## Script access

The wrappers are in `Funke.Lighting2D`: `Light2D`, `AmbientLight2D`, `ShadowOccluder2D` and `LightReceiver2D`. Obtain them through `GetComponent<T>()` or `Entity.AddComponent<T>()`. Their properties match the Inspector and update native state directly. For example, a `Light2D` exposes `Color`, `Intensity`, `Radius`, `Falloff` and `CastShadows`. `ShadowOccluder2D` adds `Shape`, `GetPoints()`, `SetPoints()`, `SetPolygon()` and the read-only `PolygonStatus`; `SetPoints` throws above 16 points or for non-finite values. Non-finite numeric values throw; finite values clamp to the Inspector ranges. Access after removal throws `InvalidOperationException`.

The package owns component registration, serialization, C# bindings, gizmos and shaders. Scene/prefab saving, duplication and Play/Stop use the ordinary component workflow. See the package's `README.md` for a complete script example and reproducible showcase tests.

## Current limits

Each view supports 32 visible point lights and 64 occluders; excess components are selected by distance to the view center and produce a warning. Lighting affects one shared 2D plane before FXAA and camera effects. It leaves alpha unchanged and uses nearest filtering at the scene resolution. Wireframe mode bypasses lighting.

Release 0.1.1 has hard shadows from rectangles; the package source adds simple polygons (up to 16 points), 16 light layers, per-renderer emission, soft shadows and normal maps for sprites and particles. Shadow occluders block every layer, and ambient light ignores layers. It does not light 3D geometry. Keep light and occluder counts modest: the shader tests their intersections per pixel. Windows Editor and Runtime rendering are tested; Android/iOS/Web device validation and performance measurements remain outstanding.
