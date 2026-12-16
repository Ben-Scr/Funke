---
name: game-ui-assets
description: "Produce modular, sliceable, state-aware UI artwork and wire it up as working widgets: component manifests, independent layers for sliders and bars, 9-slice and 3-slice borders, state registration and resize tests. Use when generating or drawing UI art for panels, buttons, bars, sliders or icons, or when UI art stretches, shows seams or has values baked in."
---

# UI artwork and slicing

A flattened mock-up is never an interactive widget. The engine owns layout, text, focus, values, hit areas, clipping and navigation; the art supplies separate pieces.

## Workflow

1. Inventory widgets, states, target resolutions and display scales, input modes and what the engine's slicing supports. Read `references/widget-contracts.md`.
2. Write the component manifest **before** generating anything: roles, native pixel dimensions, content padding, slice insets, pivots, state variants, clipping and fill direction, minimum and maximum layout size. Example: `references/ui-manifest.example.json`.
3. Generate an assembled style reference as a guide only. Then generate each production layer on its own from that reference. A slider needs track, fill and thumb, each complete and unobstructed on a transparent background; they cannot be cropped out of an assembled slider because the hidden pixels do not exist. No text, numbers, baked progress, cursors or labels.
4. Process (`game-asset-pipeline`): check alpha, remove background, crop to the declared bounds, keep registration across states, record source rectangles. State variants are not trimmed independently, and pixel art is not scaled by a fraction.
5. Slice: 9-slice for panels and buttons, 3-slice for bars. Corners and caps are fixed; only the declared centre and edges stretch or tile. Content padding is separate from the slice border. Decoration that must not stretch is its own overlay. Art whose detail crosses a stretch seam is rejected unless it tiles.
6. Integrate: a fill is a full-size texture clipped by the value, or a separately sliced fill with defined behaviour when short. The decorated bar is never scaled as a whole with the value.
7. Validate: run the manifest check, then look at the real UI at minimum, nominal and maximum size, several display scales and aspect ratios and every state, with each input method.

## Tools

`scripts/ui_assets.py validate manifest.json` checks that required roles exist per widget type, that files match their declared size, have alpha and that slice insets are valid. `scripts/ui_assets.py preview source.png out.png --size W H --slice L T R B` renders a stretch-mode slice preview. Needs Pillow. The preview is not engine verification, and it does not show tiled mode.

## Done when

- Every interactive role is a separate asset; no hidden or baked state.
- Slices keep corners, border thickness and cap proportions: no seam, bleed, clipping or distorted ornament. Stretch and tile modes were both tested where used.
- Sliders and bars are right at 0, 1, 25, 50, 75, 99 and 100 percent. Zero shows no fill, ends and thumb line up, and dragging, keyboard changes and the disabled state work.
- Text is live, localized, legible and inside the content padding. Focus and selection are visible without relying on colour.
- State variants share registration, hit area and layout, so nothing jumps on hover or press.
- Atlas padding and filtering were checked in the running game.

## In Funke

- Slicing is set on the `Image` component (`imageType`) with the border stored on the texture; guide: `Github-Docs/Documentation/Assets/Resizable-UI-Images.md`, behaviour and pitfalls in `funke-game-ui` ("Preserve texture shape when resizing").
- `funke-game-art` → `references/ui-art.md` and `pixelkit.py` produce frame families directly: `pixel_panel`, `pixel_button(pressed=…)`, `bevel_rect`, `rounded_panel` (smooth, supersampled). Derive panels, buttons, wells and tooltips from one frame family.
- Filtering: `Image` defaults to Bilinear; set `Image.filterMode` to Default (4) when it should follow the texture's import setting.
- Write the `.meta` before the PNG and keep GUIDs stable.
- Resize and fill sweeps: a test scene with the widget at three sizes and a `[DevCommand]` that sets the value, captured with `funke editor screenshot` or `--screenshot-at`.

## Related skills

`game-ui-ux`, `game-authentic-ui`, `game-ui-animation`, `game-pixel-art` (pixel UI), `game-asset-pipeline`, `game-art-direction`.
