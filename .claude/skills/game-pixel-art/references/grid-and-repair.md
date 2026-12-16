# Grid recovery, palette and repair

Inputs: the raw PNG (never modified), intended logical width and height, approved reference, palette, alpha policy, the asset's role, and which holes and separate parts are intended. Topology alone does not reveal artistic intent.

## 1. Find the grid

- Known integer enlargement: record target size, source crop, scale and grid origin. Look at the source at high nearest-neighbour zoom; matching dimensions do not prove a correct grid.
- Unknown scale or offset: `pixel_repair.py detect raw.png --width 32 --height 32` searches integer scales near the largest that fits and offsets up to 64 px (`--scales 16 32`, `--max-offset 128` to change). The score is a heuristic. Look at the alternatives it lists and reject an ambiguous result.
- Irregular pseudo-pixels with no coherent lattice: align and crop by hand or regenerate. Never stretch an arbitrary image to fit.

## 2. Reconstruct

`pixel_repair.py reconstruct raw.png --width 32 --height 32 --scale 32 --x 0 --y 0 --coverage 0.5 --output native.png`

- Each cell takes the most common visible colour. RGB under zero alpha is ignored.
- `--coverage` is the fraction of a cell that must be visible for the pixel to exist. Compare 0.5 with 0.15: the low value keeps thin weapons, branches and outlines that the majority rule erases. Review every cell the tool flags (partial coverage, colour ties).
- Neither candidate is approved automatically. Opacity is never forced and intended transparency is never erased silently.

`pixel_audit.py image.png --width W --height H --scale S [--palette palette.json] [--output native.png]` measures how much the pixels inside each cell disagree (`--max-disagreement`, default 0), partial alpha and colours outside the palette. The palette file is a JSON array of `[r, g, b, a]`.

## 3. Palette

Apply the approved palette only after the grid is reconstructed. Keep the alpha policy. No uncontrolled dithering and no automatic remap that erases a colour with meaning. Check isolated pixels, banding, jagged outlines and cluster readability by eye.

## 4. Topology audit

`pixel_repair.py audit native.png [--reference approved-mask.png] [--opaque]` reports, at native resolution:

- enclosed transparent holes (four-neighbour flood fill from the border),
- separate opaque components,
- one-pixel gaps between opposing opaque neighbours,
- pixels missing or extra against a reference silhouette mask,
- with `--opaque`: any transparent or partial-alpha pixel, for solid terrain (exit code 1).

A reported gap is a candidate, not proof of a broken outline. Diagonal contacts, open outlines and detached effects need a human look. Classify each hole, component and gap as intended or defective, with coordinates and reason. Never fill all holes, dilate the silhouette or delete isolated pixels automatically.

## 5. Repair

`pixel_repair.py patch native.png --edits edits.json --output repaired.png` applies listed pixels only:

```json
[{"x": 4, "y": 5, "rgba": [30, 80, 40, 255], "reason": "approved solid leaf interior"}]
```

Each edit needs a reason and uses a palette colour. Afterwards rerun the audits, then inspect native and integer-zoom previews, the animation sequence, the tile repeat and the engine rendering as relevant.

## Acceptance

Exact native dimensions; a coherent grid with the ambiguity and disagreement reported; no unresolved loss of thin features, unintended void, detached cluster or outline break; intended holes documented.

The scripts need Pillow and NumPy, never write over their input, and report partial alpha instead of thresholding it. Grid search is slow on large padded images; narrow the scales and offsets.
