---
name: game-art-direction
description: "Define a game's visual identity and keep assets consistent with it: the art bible, reference boards, identity across views and generations, coherent variant families and a single world scale. Use when starting a game's art, when assets from different batches or tools do not match in style, palette or size, or when producing variants of an asset."
---

# Art direction and consistency

## Art bible

1. Study the approved concepts and existing assets. Separate the traits that define the style from the composition of one picture.
2. Write the bible: reference paths, palette in hex, projection, pixel density, scale chart, light direction, outline rules, material language, detail density, forbidden motifs, camera zoom and target display size. Template: `references/art-bible-template.md`.
3. Build one representative scene and one asset family before bulk production.
4. Version the bible. Exceptions are recorded with who approved them; the style does not change silently.

Approve a reference board and a scale comparison, then inspect a runtime scene for consistent silhouettes, palette and perspective. Open stylistic questions are listed, not decided by default.

## Consistency across assets

1. Reference board per asset family: canonical scale, perspective, palette, light direction, edge treatment, material response, detail density. Record its version.
2. Produce related assets in batches from shared references. Compare contact sheets at the same logical scale and in context: pivots, silhouettes, shadows, texel density, alpha conventions.
3. Separate intended variation from drift. Quarantine an asset that does not fit and regenerate or repair it; do not bend the canonical style toward it.
4. Per asset keep raw source, processing steps, approved output, dependencies and the reference version. After a style change, recheck what depends on it.

## Identity across views and generations

- Give each reference an id and a version. Record landmarks, proportions, palette and asymmetric features (which hand, which shoulder).
- Feed approved views as image references to the generator.
- Compare silhouettes only between matching viewpoints.
- Where views disagree about hidden geometry, flag it and decide; do not guess.

## Variants

1. Lock palette, camera, scale, material and the silhouette family.
2. State what may change (branch shape, wear, colour accent).
3. Generate small batches from approved references.
4. Compare on a contact sheet, remove near duplicates, then check the variants scattered at gameplay zoom.

## Scale

1. Define world units, a reference figure or tile, camera zoom and pixels per unit.
2. Record dimensions and pivots per asset.
3. Compare assets in one shared line-up, in the engine.
4. Collision bounds and visual bounds are different things.

No unintended scale change across variants or across the frames of an animation.

## In Funke

- The art bible of a Funke project is `Design/DesignLanguage.md` plus `Design/palette.json` (tokens and ramps), agreed in pre-production with a `Design/style-sample.png`: `funke-make-a-game` → `references/pre-production.md`. Extend those files instead of starting a second document.
- Generators read the palette, so a palette change regenerates the art: `funke-game-art` and its `pixelkit.py` (`Palette.load`, `ramp`, `check` for colours outside the palette).
- One density by construction: `SpriteRenderer.pixelsPerUnit` = art pixels per tile × upscale, `Transform2D` scale 1.
- Show one sample of a family to the user before producing the rest.

## Related skills

`game-creative-direction`, `game-visual-quality`, `game-character-design`, `game-asset-pipeline`, `game-pixel-art`, `game-blender-materials`, `game-visual-critique`.
