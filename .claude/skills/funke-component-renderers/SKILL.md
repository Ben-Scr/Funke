---
name: funke-component-renderers
description: "Funke renderer components: SpriteRenderer, world-space TextRenderer, MeshRenderer2D and TerrainRenderer2D for 2D, MeshRenderer and SkinnedMeshRenderer for 3D. Which one to pick, where it sits in the entity tree, the settings that matter (sprites, slices, pixels per unit, sorting, materials and slot overrides, LOD, shadows, clips, culling), the C# API and common mistakes. Use when adding or fixing anything visible that is not UI, particles or a light."
---

# Renderers

## Which renderer

| Need | Component | Needs |
|---|---|---|
| A 2D character, prop, tile, background | `SpriteRenderer` | `Transform2D` |
| A label, damage number or sign in a 2D world | `TextRenderer` (world mode) | `Transform2D`, no `RectTransform2D` |
| Hills, roads, cliffs along a line | `TerrainRenderer2D` | `Transform2D`; a `PolygonCollider2D` for collision |
| Triangles a script builds (ribbons, blobs, destructible shapes) | `MeshRenderer2D` + C# `Mesh2D` | `Transform2D` |
| A static 3D prop, level piece or primitive | `MeshRenderer` | `Transform3D` |
| A rigged or animated glTF model | `SkinnedMeshRenderer` | `Transform3D` |
| Menus and HUD | not a renderer: `funke-component-ui-widgets` | |
| Fire, smoke, sparks | not a renderer: `funke-component-particles` | |

Engine conflicts: `SpriteRenderer` cannot share an entity with `ParticleSystem2D` or `Image`; `SkinnedMeshRenderer` cannot share one with `MeshRenderer`. A `TextRenderer` under a `RectTransform2D` is UI text, not world text.

## Composition

```
Enemy              (root: script, Rigidbody, collider; no renderer)
├── Visual         (SpriteRenderer / MeshRenderer / SkinnedMeshRenderer)
├── HitSparks      (ParticleSystem on its own entity, off until played)
├── Glow           (PointLight / Light2D)
└── Sfx            (AudioSource)
```

- Logic and physics live on the root, the renderer on a `Visual` child. Art can then be swapped, scaled, flipped or offset without touching colliders or scripts. Checked: a `SkinnedMeshRenderer` child under a script-moved root and a `SpriteRenderer` child under a 2D root both follow their parent.
- Effects are their own child entities. Never paint fire, glow or sparks into a sprite sheet or bake particle quads into a mesh: they cannot be turned off, pooled, tuned or replaced.
- One mesh per reusable visual piece (a crate, a wall segment, a tree), placed as prefab instances. Merge meshes only for a measured draw-call problem or a single static collision surface, and keep the source pieces and prefabs.
- 3D models are made in Blender, kept as `.blend` sources and exported to glTF (`.glb`) or OBJ. Do not write giant OBJ files from Python that bake a whole level or many objects into one mesh.
- Anything repeated is a prefab. Colors, sizes and clip names are Inspector values or Data Assets, not code constants.
- Tint per instance with the renderer's `Color`. A `Material` is shared: changing it from C# changes every renderer that uses it. For other per-object values of a custom shader use `InstanceValues` (`funke-shader-materials`).

## SpriteRenderer

| Setting (scene key) | Default | Meaning |
|---|---|---|
| Texture (`textureAsset`) | none | Texture GUID as a string |
| Sprite name (`spriteName`) | whole texture | Slice from the texture's `.meta` |
| Color (`r`,`g`,`b`,`a`) | 1,1,1,1 | Tint |
| Pixels per unit (`pixelsPerUnit`) | 0 | 0: the quad fills the transform scale (1 unit at scale 1). Above 0: native size = slice pixels / PPU x scale, placed on the slice pivot |
| Sorting layer (`sortLayer`) | 0 | 0-255, compared first |
| Sorting order (`sortOrder`) | 0 | int16, compared within a layer; ties keep entity order |
| Flip X/Y (`flipX`, `flipY`) | false | Mirror around the pivot |
| Filter (`filterMode`) | 4 = Default | Point 0, Bilinear 1, Trilinear 2, Anisotropic 3. Leave at Default and set the filter in the texture's `.meta`: a non-default value is applied to the shared texture and the `.meta` still wins on load |
| Material (`materialAsset`) | none | `.material` with a `Sprite2D` shader (`funke-shader-materials`) |

Checked at 1920x1080 with `orthoSize` 5: a 64x32 texture with PPU 0 and scale 1 draws 1x1 unit (stretched); with PPU 32 it draws 2x1 units. A sprite on `sortLayer` 1, `sortOrder` 0 draws over one on layer 0, order 5. Use one PPU for the whole game so sprites keep their relative pixel size.

## World-space TextRenderer

- Size: `fontSize` pixels / 100 = world units at scale 1 (`fontSize` 64 is about 0.64 units). Keep `fontSize` near the size it is shown at; scale the entity for small changes.
- Checked: world text draws over every sprite, even one on `sortLayer` 2, `sortOrder` 100. Its `sortLayer`/`sortOrder` only order texts among themselves. A label that must sit under a sprite is a UI or sprite problem, not a sort value.
- `alignment` 0/1/2 (Left/Center/Right) around the anchor, `valign` 0/1/2. `outlineWidth` and `shadowX/Y` draw outline and shadow; no duplicate label entities.
- World text is drawn by the 2D camera. In a 3D game use a world-space UI canvas (`RectTransform2D` + `Transform3D`, see `Github-Docs/Documentation/Engine-Core/World-Space-UI.md`) or project a screen-space label with `Camera3D.TryWorldToScreenPoint`.

## TerrainRenderer2D and MeshRenderer2D

- `TerrainRenderer2D`: `points` flat `[x0,y0,x1,y1,...]` left to right in the entity's frame (a segment going left is skipped), `fillTexture`/`edgeTexture` (textures need Wrap Repeat in their `.meta`), `fillTileX/Y` 4, `fillMapping` 0 World / 1 Draped, `fillDepth` 10, `edgeThickness` 0.5, `edgeOffset` 0, `edgeTileLength` 4, `edgeTextureOffset` 0, `sortOrder` 0, `edgeSortOrder` 1. It only draws: add a `PolygonCollider2D` built from the same points. One terrain entity per ground piece; continue the edge pattern with `edgeTextureOffset`.
- `MeshRenderer2D`: the mesh is runtime only, never saved. Build it with `Mesh2D.Create()` + `SetData(positions, indices, colors, uvs)` (UV 0,0 = top-left) and assign `renderer.Mesh`. The scene stores `texture`, `color` `[r,g,b,a]`, `sortLayer`, `sortOrder`. Both windings draw. Several renderers may share one mesh. Doc: `Mesh-Renderer-2D.md`.

## MeshRenderer

| Setting (scene key) | Default | Meaning |
|---|---|---|
| Mesh (`mesh`) | 0 Cube | Cube 0, Sphere 1, Plane 2 (XZ, faces +Y), Cylinder 3; 1 unit; used only without `customMesh` |
| Custom mesh (`customMesh`) | none | `.glb`/`.gltf`/`.obj` GUID string; an unreadable file draws nothing and logs a warning |
| Material (`material`) | none | Whole-model `.material` override; wins over slot overrides |
| Slot overrides (`materialOverrides`) | none | `{"model": "<customMesh GUID>", "slots": [{"slot": "<glTF material name>", "material": "<GUID>"}]}`; ignored when `model` does not match `customMesh` |
| Color (`color {r,g,b,a}`) | white | Tint multiplied into the material |
| Lit (`lit`) | true | Only without a material; a material's own Lit wins |
| Cast shadows (`castShadows`) | true | Needs a shadow-casting light |
| Far mesh (`farMesh`) | none | Low-detail mesh, same pivot, scale and orientation; slot overrides apply to slots with the same glTF material name |
| LOD distance / hysteresis (`lodDistance`, `lodHysteresis`) | 30 / 2 | World units from camera to pivot; switches far at 32, back below 28 |
| Show LOD colors (`debugLod`) | false | Green near, orange far |

- Back faces are culled; OBJ faces wind counter-clockwise seen from outside. The mesh keeps the file's units and origin: fix wrong units or pivots once in Blender and re-export; per-instance size goes on the `Visual` child's transform.
- glTF primitives keep their imported PBR materials. Inspector **Extract Editable Materials** writes `.material` + PNG copies under `Assets/ImportedMaterials/<model-guid>/`.
- A static multi-object glTF: Asset Browser, right-click, **Import Scene as Prefab**. It keeps the hierarchy and makes one mesh asset per distinct mesh, which is the modular layout you want.
- Coplanar faces z-fight at any camera setting: keep stacked surfaces a few centimetres apart (see `funke-component-cameras` for near/far).

## SkinnedMeshRenderer

| Setting (scene key) | Default | Meaning |
|---|---|---|
| Model (`model`) | none | `.glb`/`.gltf`/`.fbx` with a skin, morph targets or node animation; without a skeleton it draws static |
| Material, slot overrides, Color, Lit, Cast shadows | as MeshRenderer | same keys |
| Clip (`clip`) | "" = first clip | Clip name from the model |
| Speed (`speed`), Loop (`loop`), Play on awake (`playOnAwake`) | 1, true, true | Negative speed plays backwards |
| Culling mode (`cullingMode`) | 0 AlwaysAnimate | 1 CullPose, 2 CullCompletely, while outside the camera view |
| Distance rate (`distanceRate`) | 0 ProjectSetting | 1 Off, 2 Custom with `halfRateDistance` 20 / `quarterRateDistance` 40 |
| Root motion (`rootMotion`) | 0 Off | 1 Apply (moves a CharacterController3D or Rigidbody3D on the entity or a parent), 2 Script, 3 InPlace; axes `rootMotionXZ` true, `rootMotionY` false, `rootMotionYaw` false |
| Morph Targets (`morphWeights`) | none | `{"smile": 0.8}`: overrides the model's blend shapes by name; beats the clip's weights. Not clamped |

Checked: `idle.glb` on a `Visual` child with `clip` "" plays its first clip and follows the moving root. Put the controller and physics on the root; root motion Apply reaches a body on a parent. For state machines and blend trees add an `Animator` (`funke-component-animation`); the renderer's own playback then pauses. Crowds: `cullingMode` 1 and `distanceRate` on; keep the player on the defaults.

## C#

```csharp
using Funke;

public class EnemyLook : EntityScript       // on the root; renderers are on children
{
    public SpriteRenderer? Body;            // wired in the Inspector, not found by name
    public SkinnedMeshRenderer? Model;
    public Color HurtTint = new Color(1f, 0.4f, 0.4f, 1f);

    public void OnHurt()
    {
        if (Body != null) Body.Color = new Vector4(HurtTint.R, HurtTint.G, HurtTint.B, 1f);
        Model?.Play("Hit", crossFade: 0.1f);  // replaying the running clip is a no-op
    }
}
```

- `SpriteRenderer`: `Texture`, `SpriteName`, `Color` (`Vector4`), `PixelsPerUnit`, `FlipX/Y`, `SortingLayer`, `SortingOrder`, `FilterMode`, `Material`.
- `TextRenderer`: `Text`, `Font`, `FontSize`, `Color` (`Vector4`), `Alignment`, `VerticalAlignment`, `OutlineWidth/Color`, `ShadowOffset/Color`, sorting.
- `TerrainRenderer2D`: `SetPoints(ReadOnlySpan<Vector2>)`, `GetPoints()`, all fill/edge fields. `MeshRenderer2D`: `Mesh`, `Texture`, `Color`, sorting.
- `MeshRenderer`: `Mesh` (`PrimitiveMesh`), `CustomMesh`, `Material`, `Color`, `Lit`, `CastShadows`, `MaterialSlotCount`, `GetMaterialSlotName`, `Get/SetMaterialOverride(slot, material)`. Far mesh and LOD are scene/Inspector only.
- `SkinnedMeshRenderer`: `Play(clip, crossFade = 0.2f)`, `Pause`, `Resume`, `Stop`, `ClipNames`, `GetClipLength`, `Time`, `IsPlaying`, `TryGetBone(name, out pos, out fwd, out up)` for attachments, root-motion and culling properties. Blend shapes: `MorphNames`, `SetMorphWeight(name, weight)`, `GetMorphWeight(name)`, `ClearMorphWeight(name)` (the clip plays it again).
- Check anything else with `funke api show <Type>`; exit code 1 means it does not exist.

## Common mistakes

- Renderer, collider and script on one entity, then scaling the art scales the collider too.
- Particles, glow or light baked into a mesh or texture instead of a child `ParticleSystem*` or light.
- One giant generated OBJ for a level, or a model generated in Python instead of Blender.
- Changing `Material` properties at runtime to tint one enemy: every user of the material changes. Use `Color`.
- Expecting `sortOrder` to beat a higher `sortLayer`, or expecting a sprite to cover world text.
- Mixing PPU 0 and PPU > 0 sprites, so sizes come from scale on some and from pixels on others.
- `filterMode` set per renderer for pixel art instead of `Point` in the texture `.meta`.
- `materialOverrides` written with a `model` GUID that is not the renderer's model: silently ignored.
- `SkinnedMeshRenderer` and `MeshRenderer` on the same entity (rejected), or the clip name misspelled (check `ClipNames`).
- Text for a 3D world on a `TextRenderer` with `Transform2D`: no 2D camera draws it there.

Exact keys and types: `funke schema scene`. Docs: `Github-Docs/Documentation/Engine-Core/3D.md`, `Mesh-Renderer-2D.md`, `Terrain-2D.md`, `Animation.md`.
