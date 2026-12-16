---
name: game-blender-materials
description: "Author materials and textures for game models in Blender: PBR maps and colour spaces, generated or painted textures, baking, opaque, cutout, blended and glass surfaces, mixed-material assets, shader portability and material validation in the engine. Use when texturing a model, baking maps, or when a model shows halos, wrong transparency or sorting, missing textures, seams or materials that differ between Blender and the game."
---

# Blender materials and textures

## PBR basics

- Separate base colour, roughness, metallic, normal, emissive and ambient occlusion as far as the engine supports them. No lighting baked into base colour unless the style wants it.
- Colour spaces: base colour and emissive are sRGB; normal, roughness, metallic, occlusion and masks are non-colour data.
- Confirm the tangent-space normal convention and the channel packing with the engine. glTF packs occlusion in red, roughness in green, metallic in blue.
- Wear and dirt sit where use would put them, not as uniform noise.
- Procedural nodes the exporter cannot carry are baked to textures.
- Render under neutral and game lighting; check seams, reflections, roughness variation and clipped emissive. Then compare with the engine.

## Classify every surface first

| Class | For | Behaviour in the game |
|---|---|---|
| Opaque | solid surfaces | alpha 1, depth test and write on, no blending |
| Cutout (mask) | foliage, fences, grates | binary coverage by an alpha cutoff, writes depth, shadows use the same cutoff |
| Blended | smoke, holograms, tinted glass | fractional opacity, depth test on, depth write normally off, sorted |
| Transmissive | physically refracting glass and liquid | index of refraction, thickness; needs engine support and a fallback |

Opacity and transmission are different things: clear glass can have alpha 1. Transparency never hides a geometry defect, and an image having an alpha channel does not make a material blended.

Details per class, mixed-material assets and the transparency test fixture: `references/alpha-and-transparency.md`.
Texture authoring, generation, baking and compression: `references/textures-and-baking.md`.

## Shader portability

Trace from the active material output back through the shader inputs: image colour spaces, alpha mode, normal-map nodes, procedural dependencies. Bake what cannot be exported, then compare opaque, masked, blended and transmissive surfaces after export and list what was lost.

## Validation

1. `scripts/material_audit.py manifest.json` checks a declared manifest: valid surface and alpha mode per material, a cutoff for masks, depth write for opaque, declared alpha encoding for blended, colour space per texture role, file presence, size and source alpha (needs Pillow; example `references/material-manifest.example.json`). It does not read Blender node graphs or anything on the GPU.
2. In Blender: renders under neutral and game lighting on checker, black and white backgrounds. Check normal direction, roughness, seams, mip behaviour, alpha fringes, missing textures. Compare source and exported appearance.
3. In the engine: opaque occlusion, cutout coverage, blended ordering, the glass fallback, a moving camera, overlapping transparent objects, shadows, and animated mixed-material assets. Still images cannot show sorting flicker; capture motion.
4. Measure material count, texture memory, draw calls and transparent overdraw.

The manifest and the rendered result agree, and every texture, alpha, depth, sorting, shadow and cost check is resolved or explicitly blocked.

## In Funke

Material properties are documented in `Github-Docs/Documentation/Engine-Core/3D.md`:

- **Maps:** Base Color (sRGB, alpha is opacity), Normal (tangent space, linear, with strength), Metallic/Roughness packed map (green × roughness, blue × metallic), Emissive (sRGB × colour × intensity), Occlusion (red channel). That is the glTF layout, so a glTF export from a Principled BSDF maps directly.
- **Surface:** Opaque, **Cutout** (discards below Alpha Cutoff, default 0.5, in colour and shadow passes) or **Transparent** (alpha blended; opacity = base colour alpha × texture alpha × renderer colour alpha).
- **Transparent options:** Transparency = Sorted (default, per object back to front), Sorted Back Faces First with Double Sided for a single convex glass object, or **Weighted Blended** for many overlapping layers, which averages layers and does not reproduce strict ordering. Transparent Shadows: Opaque, None or Dithered. A custom shader ignores these modes and draws sorted.
- **Not supported:** physically based transmission and refraction. Plan glass as a Transparent material and say so in the hand-off.
- Emissive surfaces glow but do not light other objects.
- Imported glTF materials keep their slot names; a slot can be overridden with a `.material` asset per renderer.
- Verification record for the engine's transparency behaviour: `Engine-Core/3D-Transparency-Verification.md`.

## Related skills

`game-blender-pipeline`, `game-blender-modeling`, `game-rendering`, `game-art-direction`, `game-asset-pipeline`, `game-vfx`, `game-performance`.
