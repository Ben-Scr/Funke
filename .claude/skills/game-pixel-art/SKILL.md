---
name: game-pixel-art
description: "Produce and repair pixel art on a true native grid: the pixel bible, generating candidates, recovering the logical grid from enlarged or generated images, palette mapping, fixing holes and broken outlines, and validating sprites, tile sets and UI at native size. Use for any pixel-art asset work, and when generated pixel art has fake pixels, off-grid offsets, anti-aliasing, voids or blurry scaling."
---

# Pixel art

## Pixel bible

Before any asset: logical resolution, pixels per world unit, projection, palette, alpha policy (hard edges or not), light direction, outline rules, anchors and the integer display scale. Do not assume a tile size the project has not chosen. Approve one small representative scene at native size and at integer zoom before batch production.

## Rules

- The native-size PNG is the source of truth. Previews are whole-number nearest-neighbour enlargements of it.
- Resizing never creates a grid. Recover the grid of an enlarged or generated image per element, then reconstruct (see below).
- One grid, one light direction, hard alpha edges, readable silhouettes. Texture is placed in clusters; shading follows palette ramps.
- In the game: nearest filtering, one world scale, a pixel-aligned camera where the style needs it, padded atlases. Decide how fractional window sizes are handled (letterbox or a stated scaling policy) instead of letting pixels distort.

## Workflow

1. **Generate or draw** candidates: `references/generation.md`.
2. **Recover the grid and map the palette:** `references/grid-and-repair.md`, with `scripts/pixel_repair.py` and `scripts/pixel_audit.py`.
3. **Apply the family rules:** `references/sprites-tiles-ui.md` for characters and props, terrain tiles and UI.
4. **Validate** (below).
5. **Integrate** and check in the running game with camera movement.

Raw images are never overwritten; processed versions are stored separately with the crop, scale, disagreement and repairs recorded.

## Validation

1. Run the audit on native assets, and on known integer-enlarged sources with their scale. Set the thresholds before looking at the result.
2. Check exact dimensions, allowed palette, alpha policy, cell agreement and transparent bounds.
3. By eye, at native size and integer zoom: fake pixels, anti-aliasing, orphan pixels, noisy clusters, inconsistent outlines, projection, lighting, silhouette. Compare the line-up with approved references.
4. Tiles: adjacency previews. Sprites: anchors and animation playback. UI: resize and fill sweeps.
5. In the engine: sampling, camera motion, atlas bleeding.

Each hard requirement is PASS, FAIL or NOT VERIFIED. A failed requirement is not averaged away by a subjective score, and checks are rerun after a repair. The audit is a diagnostic; it does not judge whether the art is good.

## In Funke

- `funke-game-art` is the production path: `pixelkit.from_grid` builds sprites from text grids with palette letters, which places every pixel deliberately and avoids grid recovery altogether. Use the recovery tools here for AI-generated or imported art.
- `pixelkit.py check <png…> --project . --scale 4` lints palette, soft alpha and grid on the project's stored textures.
- Storage and filtering: `Point` with integer screen scaling and an aligned camera for hard pixels; for fractional UI or camera scales the helper stores native art 4× nearest-upscaled with `Bilinear`. `SpriteRenderer.pixelsPerUnit` = art pixels per tile × upscale.
- Pixel-perfect 2D camera: `funke-make-a-game` → `references/2d-games.md`. Post effect `PostProcessing2D` has a pixelated mode.
- Judge the result in a game screenshot at the target resolution, at native size and at an integer enlargement.

## Related skills

`game-art-direction`, `game-asset-pipeline`, `game-animation-2d`, `game-ui-assets`, `game-camera`, `game-visual-critique`.
