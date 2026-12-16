---
name: game-asset-pipeline
description: "Produce 2D game assets from image generation or source art through to the running game: asset inventory, generation briefs, non-destructive processing, splitting concept art into layers, validation, engine import and regression checks. Use when generating or importing sprites, tiles, sprite sheets, icons or backgrounds, or when generated art arrives with halos, wrong sizes, misaligned frames or inconsistent style."
---

# 2D asset pipeline

Stages: plan → generate → process → validate → integrate → verify in the game. Track each asset's stage separately; "generated" is not "in the game".

## 1. Plan

- Start from the art direction (`game-art-direction`).
- Inventory: stable id, use, dimensions, pivot, variants, source, status, dependencies. Example: `references/asset-manifest.example.json`. Reuse approved assets first.
- Produce a small representative batch before the full set.
- If image generation is required and not available, say so. Do not substitute procedural placeholders without disclosing it.

## 2. Generate

1. Confirm the image tool is available and its use is authorized.
2. Write the brief from the art bible and the asset entry: subject, gameplay role, projection, silhouette, scale, palette, lighting, layout, background, exclusions, reference images. Templates: `references/imagegen-prompts.md`.
3. Ask for isolated assets or a regular sheet, never a mock screenshot.
4. Pass approved references through the tool's real inputs. Do not invent seed or reference controls the tool does not have.
5. Generate small batches, select by gameplay readability and style, and record prompt, tool, references and raw output paths. Keep rejects apart.
6. A prompt never guarantees exact pixels, dimensions or transparency. Check the result.

Specifics for sprites, tile sets and animation sheets: `references/2d-assets.md`.

## 3. Process

- Raw files are immutable. Derived files are written elsewhere.
- Remove a background only with a proper mask or an explicit key colour. Look at the edges on both a light and a dark background.
- Crop with recorded offsets, pad to the target canvas, keep the pivot. Never trim frames or state variants independently.
- Pixel art: nearest neighbour only after the grid is confirmed. Downsampling arbitrary art does not make pixel art (`game-pixel-art`).
- Palette mapping only when specified; check what shading it removed.
- Cut sheets by exact cell size; reject an ambiguous layout.
- Atlases get padding or edge extrusion suited to the filter mode, with rectangles recorded.

`scripts/assets.py` does the deterministic steps and refuses to overwrite a file: `key`, `resize` (nearest), `palette`, `extract`, `tile` (edge difference and 3×3 preview), `animation` (frame bounds and GIF preview), `atlas` (one row, extruded), `validate` (size and alpha against a manifest). It needs Pillow and NumPy.

## 4. Splitting a concept or mock-up into layers

1. List foreground, background, occluders, shadows and interactive parts.
2. Define bounds, pivots and masks before cutting.
3. Keep the raw image. Surfaces hidden behind something are generated separately, not invented by the cut.
4. Use explicit crop boxes and masks.

Recompose the layers at reference scale and check alpha on light and dark. Each layer has its own bounds and no baked-in neighbour. A flattened mock-up never becomes a functional widget.

## 5. Validate

1. Automated: file readable, dimensions, mode, alpha, palette, frame layout, atlas bounds, expected counts.
2. Tiles: tiled preview. A numeric edge difference is a hint, not proof of a seamless tile.
3. Animations: frame bounds and a playback preview. Motion in the bounds is not a defect by itself.
4. By eye: consistency, anatomy, silhouette, perspective, stray text, readability at target size.

Automated checks cannot certify artistic quality. A failure goes back to the stage that caused it.

## 6. Integrate

- Map asset ids to engine resources. Set filtering, mipmaps, colour space, compression, atlas regions, pivots, sorting, animation timing.
- Collision and gameplay metadata stay separate from artwork. No duplicate textures.
- Texture compression: classify colour, normal, mask and alpha textures, choose a format per target, compare the decoded result with the source and measure memory. No block artifacts and no lost alpha.
- Put the asset in a representative scene with the real camera, lighting and resolution, and take a screenshot.

Check: the resource loads without a fallback texture, scale and orientation are right, no atlas bleeding or alpha halo, animation and sorting are correct.

## 7. Regression

Keep a manifest with hashes for approved assets. Compare dimensions, pivots, palette, material settings and reference renders on change; classify intended changes; update a baseline only with approval; rerun the import test. Structural checks (manifest, dimensions, references) suit CI. Artistic review stays with a person.

## In Funke

- Prefer `funke-game-art` and its `pixelkit.py` for anything it covers: palette tokens and ramps, text-grid sprites, panels and buttons, `pack_sheet` with named slices, `save_texture` (writes the `.meta` first, atomically, keeps the GUID) and the `check` lint. `assets.py` here is the engine-neutral fallback for keying, cell extraction and previews.
- Files go to `Assets/Textures/<Family>/`; one generator per family in `Tools/`; raw generator output and briefs stay outside `Assets/` (for example `ArtSource/`).
- Write the `.meta` before the PNG. An open editor imports a new file at once with a random GUID, and a scene that references the planned GUID then renders magenta with no error.
- Filtering lives in the `.meta`: `Point` for integer-scaled pixel art, otherwise 4× nearest-upscaled art with `Bilinear`. Sheets: `funke sprite slice <png> --grid 64x64`, referenced by `spriteName`.
- After adding files: `funke assets refresh`, then `funke validate --project <root>`, then an in-game screenshot.

## Related skills

`game-art-direction`, `game-pixel-art`, `game-ui-assets`, `game-animation-2d`, `game-vfx`, `game-blender-materials` (textures for 3D), `game-visual-critique`, `game-release` (asset rights).
