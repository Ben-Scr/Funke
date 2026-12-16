---
name: game-animation-2d
description: "Create and integrate 2D animation: frame-by-frame sprites, sprite sheets, directional characters and cut-out rigs, with fixed canvases, anchors, timing and events. Use when animating sprites, importing or generating a sprite sheet, or when a 2D character jitters, drifts, slides or pops between frames or directions."
---

# 2D animation

Shared rules (motion bible, transitions, events) are in `game-animation`.

## Asset contract

Fix per character: canvas size, pixels per unit, pivot or foot anchor, facing convention, number of directions, palette, lighting, frame count, duration per frame, loop mode and event markers. All clips use the same character reference and equipment layers. This metadata is stored apart from the images. Pixel art uses nearest sampling on whole source pixels, with a deliberate choice about camera snapping.

## Workflow

1. Inventory the states: idle, walk or run, attack, hit, death, interactions. Define key poses and timing before in-between frames.
2. For generated sheets follow `game-asset-pipeline` → `references/2d-assets.md`: equal cells, fixed canvas, one silhouette, no text or background. Generated cells are not exact until measured.
3. Cut cells by an explicit grid or rectangles. Keep the transparent padding and the anchor. A frame is never trimmed on its own unless its offset is stored. Check alpha, dimensions, palette and atlas padding, and look at every frame for extra limbs, drifting equipment and broken pixels.
4. Build clips with explicit durations and loop or one-shot behaviour. Cut-out rigs: check hierarchy, joint pivots, draw order and deformation. Directional sprites: state where mirroring is not allowed (asymmetric weapons, text, handedness).
5. Walk cadence matches movement speed and foot contacts. Collision and damage come from authored shapes, not from opaque pixels. A direction change keeps the animation phase where the clips are compatible.
6. Review a contact sheet and a preview, then the game at native scale and target zoom: direction changes, diagonals, repeated attacks, transitions, different frame rates.

## Do not

Stretch images to fit, re-centre each frame automatically, interpolate pixel art, or treat a generated sheet as ready without looking at it.

## Done when

- Every frame fits the canvas and anchor contract or carries a correct offset. No atlas bleeding.
- Identity, palette and pixel grid hold across clips, with no flicker or drift.
- Loops and direction changes are coherent, and events fire as specified.
- Playback was checked in the running game at target scale, speed and frame rates. Missing directions are listed.

## In Funke

- Pack frames with `pixelkit.pack_sheet` and save with named slices, or slice an existing sheet: `funke sprite slice <png> --grid 64x64` (`funke-game-art`).
- A clip is an `Animator` `.anim` with discrete `SpriteRenderer.Texture` keys; reference a slice by `spriteName`. States and transitions go in an `.animctrl`.
- One density for the whole game: `SpriteRenderer.pixelsPerUnit` = art pixels per tile × upscale, `Transform2D` scale 1. Every slice keeps its native size and pivot.
- Flip by negative X scale only where mirroring is allowed.
- Engine guide: `Github-Docs/Documentation/Engine-Core/Animation.md`.

## Related skills

`game-animation`, `game-pixel-art`, `game-asset-pipeline`, `game-character-design`, `game-feel`.
