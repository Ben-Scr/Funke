---
name: funke-shader-materials
description: "Use Funke materials with custom shaders: the .material file format, assigning materials, driving shader properties from C#, shared-material behaviour, sprite batching and draw calls, shader prewarming, and what builds and funke validate do with shaders. Use when creating or editing a .material, animating shader values from a script, or when materials cause extra draw calls, hitches or values that leak between objects."
---

# Materials

A `.material` asset selects a shader and stores the values of its properties. Renderers reference the material by GUID.

## File format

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

- `"shader"` is the GUID of a `.wgsl` asset as a decimal string. Without it (or `"0"`) the material uses the standard PBR shader and its usual fields.
- In `"properties"`: a number is a `float`, an array of 2 to 4 numbers a vector, an `{r,g,b,a}` object a colour, a string a texture GUID.
- A missing value or one of the wrong type falls back to the shader's declared default. Values for properties the shader no longer declares are kept.
- Like every asset it needs a `.meta` with a GUID, written before the file when an editor is open.
- `funke validate` reports a `"shader"` GUID that matches no `.wgsl`.

## Assigning

| Where | Field |
|---|---|
| Mesh Renderer, Skinned Mesh Renderer | Material; per-slot overrides with `SetMaterialOverride(slot, material)` |
| Sprite Renderer | Material (`null` restores the standard sprite shader) |
| Image | Material |
| Post Processing | Custom Effects list |
| Camera 3D | Skybox Material |

The shader's `@target` must match where the material is used, or it draws the magenta fallback.

## From C#

```csharp
using Funke;

public class WaterTuning : EntityScript
{
    public Material? Water;                    // assign the .material in the Inspector
    private float m_OriginalSpeed;

    public override void OnStart()
    {
        if (Water == null) return;
        m_OriginalSpeed = Water.GetFloat("speed");
        Water.SetFloat("speed", 3f);
        Water.SetColor("shallow", new Color(1f, 0.9f, 0.2f, 1f));
        Water.SetVector("scale", new Vector2(4f, 2f));
        if (!Water.HasProperty("deep")) Log.Warn("shader has no 'deep' property");
    }

    public override void OnDestroy()
    {
        if (Water != null) Water.SetFloat("speed", m_OriginalSpeed);   // the asset is shared: restore it
    }
}
```

- `SetFloat`, `SetVector` (`Vector2`, `Vector3`, `Vector4`), `SetColor`, `SetTexture`; `GetFloat`, `GetVector`, `GetColor`, `GetTexture`; `HasProperty`; `ShaderUUID`.
- A value of the wrong type for its declaration changes nothing and logs a warning. `range` limits apply to scripted values.
- The standard PBR fields are properties of `Material` too: `BaseColor`, `Metallic`, `Roughness`, `EmissiveColor`, `EmissiveIntensity`, the texture slots, `Surface`, `Transparency`, `DoubleSided`, `Tiling`, `Offset`.
- Get a material from a renderer (`sprite.Material`), a typed field, or `AssetManager.Load<Material>("Materials/Water.material")`.

## A material is one shared, live object

A material exists once per process. Every renderer, prefab instance and loaded scene that references it sees the same values, and script changes are not written to the file.

- Changing a property changes it for **all** users on the next frame.
- In the editor, values set during Play remain after Stop until the file changes on disk; the next Play starts with them.
- For independent behaviour (one enemy flashing, not all), give each state its own `.material` asset and swap `renderer.Material`, or use the renderer's `Color` for per-object tint.
- A script that animates a material restores the defaults in `OnDestroy`.
- There is no API to create a material at runtime or to clone one.

## Draw calls and batching

- Consecutive visible sprites batch only while material, texture and mask stay equal; sorting layer and order come first. An A/B/A sequence in draw order is three draws even when A and B use the same shader.
- Reuse **one** `.material` for sprites that share values. Separate assets with identical values are separate identities and separate draws.
- Measured on one desktop GPU: 10,000 sprites with one shared material drew in 1 call; with 1,000 grouped material instances in 1,000 calls; with 1,000 interleaved instances in 10,000 calls and many times the CPU cost. Treat the ratio, not the absolute numbers, as the lesson.
- Do not reorder transparent sprites just to group materials; the order decides the picture.
- Images batch with images of the same material.
- One value per object (health bar fill, hit flash, dissolve): declare `// @property instance float fill = 1` and call `image.InstanceValues.SetFloat("fill", 0.4f)`; also on `MeshRenderer` and `SkinnedMeshRenderer`. The material stays unchanged, nothing has to be restored, and objects still draw together. The values are runtime only: not saved, not in the Inspector, not copied by `Instantiate`. `Reset(name)` goes back to the material's value.

## First-use hitches

Shaders and their pipelines compile when first drawn, on the player's GPU. Nothing is cached on disk between runs. A large shader can hitch the first time it appears.

```csharp
using Funke;

public class Warmup : EntityScript
{
    public Entity? EffectsRoot;      // a disabled tree containing the effects used later

    public override void OnStart()
    {
        int prepared = Renderer3D.Prewarm(EffectsRoot);     // compiles shaders, uploads meshes and textures
        Print($"prewarmed {prepared}");
    }
}
```

`Renderer3D.Prewarm(entity)` covers an entity tree, disabled entities included; `Renderer3D.Prewarm(scene)` covers a loaded scene. The work runs during the next rendered frames, so call it on a loading or title screen and spread large sets over several frames.

## Builds

A game build includes every shader that a shipped material references and every texture its properties use. A shader or material reached only through a path built at runtime may be pruned; reference materials through fields or scene data.

## Checklist for a material problem

| Symptom | Check |
|---|---|
| Magenta | shader failed to compile, or wrong `@target` for the slot |
| Standard look instead of the shader | `"shader"` missing, `"0"`, or GUID not found |
| Property ignored | name not declared in the shader, or value has the wrong JSON type |
| All objects change together | they share the material asset |
| Values persist after Stop | the live asset keeps script changes; restore in `OnDestroy` |
| Many draw calls | several material assets, or interleaved draw order |
| Hitch on first appearance | no prewarm |

Reference: `Github-Docs/Documentation/Engine-Core/Custom-Shaders.md` (C# API, Sprite2D batching, Limits), `Engine-Core/Material-Batching-Measurements.md`, `Engine-Core/3D.md` (materials).
