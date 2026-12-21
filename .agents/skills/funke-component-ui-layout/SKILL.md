---
name: funke-component-ui-layout
description: "Lay out Funke screen UI in scene and prefab JSON: RectTransform2D anchors, pivot, size, fillParent/fillWidth/fillHeight and ignoreSafeArea, HorizontalLayoutGroup, VerticalLayoutGroup, GridLayoutGroup, ContentSizeFitter, WidthConstraint and the project's UI scale mode. Use when building responsive menus and HUDs for landscape and portrait, lists and grids, safe areas, or when UI piles up in the centre, overlaps, collapses or ignores its position."
---

# UI layout

Funke's `RectTransform2D` looks like Unity's but **does not stretch**: the size is always `sizeX`/`sizeY` (times scale), anchors only choose the reference point, and spanning the parent is an explicit flag. Exact keys: `funke schema scene`; `funke validate` warns about keys the engine never reads.

Widgets (buttons, sliders, scroll lists): `funke-component-ui-widgets`. Visual design: `funke-game-ui`. World-space canvases: `Github-Docs/Documentation/Engine-Core/World-Space-UI.md`.

## RectTransform2D

| Key | Default | Meaning |
|---|---|---|
| `anchorMinX/Y`, `anchorMaxX/Y` | 0.5 | Point in the parent (0..1). With min ≠ max the reference point is the centre of that anchor box; it never stretches |
| `pivotX/Y` | 0.5 | Point of this rect placed on the reference point (0 = left/bottom) |
| `posX/Y` | 0 | Offset from the reference point in UI units, **y up** (negative `posY` moves down from a top anchor) |
| `sizeX/Y` | 100 | Absolute size in UI units. A parent's size never propagates |
| `fillWidth`, `fillHeight` | false | Span the parent on that axis (`posX`/`posY` of that axis is ignored, pivot still places it) |
| `fillParent` | false | Both fill flags |
| `ignoreSafeArea` | false | Edges that stop at the device safe area reach the screen edge instead |
| `rotation` | 0 | **Radians** (C# `RectTransform.LocalRotation` too, unlike `Transform2D`, which uses degrees) |
| `scaleX/Y` | 1 | Scales this rect and propagates to children |

There are no `sizeDelta`, `size`, `margin*`, `left/right/top/bottom` or `offsetMin/Max` keys. `width`/`height` are only read from old files when `sizeX`/`sizeY` are missing; do not write them.

**Margins** come from a parent: a container with a `VerticalLayoutGroup` (or Horizontal) with `padding*` and `controlChildWidth/Height` + `childForceExpandWidth/Height` makes its single child fill it minus the padding. Text has its own `marginL/T/R/B` on the `TextRenderer`.

### Placement recipes

| Want | Keys |
|---|---|
| Screen root | `"fillParent": true` (spans the safe area, grows with wide and tall screens) |
| Full-bleed background | `"fillParent": true, "ignoreSafeArea": true` |
| Top bar | `"anchorMinY": 1, "anchorMaxY": 1, "pivotY": 1, "fillWidth": true, "sizeY": 150` (+ `ignoreSafeArea` for its background) |
| Bottom bar | same with `anchorMinY/MaxY` 0, `pivotY` 0 |
| Top-left label | `anchorMin/Max` (0,1), `pivot` (0,1), `posX: 40, posY: -30` |
| Centred panel | defaults + `sizeX/sizeY` |
| Label filling a button | `"fillParent": true` on the label child |

## How the screen scales

The root rects are laid out in the **safe area** (notch, cutout, rounded corners, home bar) and scaled by `project.json`:

| Key | Default | Meaning |
|---|---|---|
| `uiReferenceWidth`, `uiReferenceHeight` | 1920, 1080 | The canvas you design in |
| `uiScaleMode` | `"MatchWidthOrHeight"` | Blend of width and height ratio by `uiScaleMatch` (0 width, 1 height, 0.5 geometric mean) |
| | `"Fit"` | The whole reference area stays visible on every aspect ratio |
| | `"Fill"` | Covers the screen; edges of the reference area can fall off |

Pick the reference in the main orientation of the game (1080×1920 for a portrait phone game). A screen that must work in both orientations, or on 2:1 phones, uses `"Fit"` and anchors its edge elements to the screen edges with a `fillParent` root. Verified: a 1080×1920 portrait layout in a 1280×720 window overlapped under `MatchWidthOrHeight` 0.5 and fitted cleanly under `Fit`, with the `fillWidth` bars still spanning the whole width.

## Layout groups

A layout group rewrites its children's anchors, pivot and position every frame (to the top-left of their slot); authored `posX/posY`/anchors on those children are ignored. Disabled children are skipped. Only direct children with a `RectTransform2D` are laid out.

| Key (Horizontal / Vertical) | Default | Meaning |
|---|---|---|
| `paddingLeft/Right/Top/Bottom` | 0 | Inset inside this rect |
| `spacing` | 0 | Gap between children |
| `childAlignment` | H: 3 MiddleLeft, V: 0 UpperLeft | 0 UpperLeft, 1 UpperCenter, 2 UpperRight, 3 MiddleLeft … 8 LowerRight; aligns the whole block |
| `controlChildWidth` / `controlChildHeight` | false | Cross axis: child gets the full inner height (H) / width (V). Main axis: only together with force-expand |
| `childForceExpandWidth` / `childForceExpandHeight` | true | With control on the main axis: equal slots that fill the row/column. Without control: no effect |
| `reverseArrangement` | false | Last child first |
| `useChildScaleWidth/Height` | false | Reserve space for a child's `scaleX/Y` |

Equal-width button row (verified): `"HorizontalLayoutGroup": { "paddingLeft": 40, "paddingRight": 40, "paddingTop": 30, "paddingBottom": 30, "spacing": 30, "controlChildWidth": true, "controlChildHeight": true, "childForceExpandWidth": true, "childForceExpandHeight": true }` on a `fillWidth` bottom bar.

Stack of fixed-size children (menu column, list content): all four control/expand flags `false`; each child keeps its `sizeX/sizeY`.

### GridLayoutGroup

`cellSize {x,y}` 100×100 (every child is set to it), `spacing {x,y}`, `constraint` 0 Flexible (as many as fit) / 1 FixedColumnCount / 2 FixedRowCount with `constraintCount`, `startCorner` 0 UpperLeft … 3 LowerRight, `startAxis` 0 Horizontal / 1 Vertical, `childAlignment` (default 0), `reverse`, padding keys. Alignment places the occupied block; a short last row still starts at the left of that block.

```json
{ "uuid": "6000000000000000010", "name": "LevelGrid", "parentUuid": "<Canvas uuid>",
  "RectTransform2D": { "posY": -60, "sizeX": 1000, "sizeY": 860 },
  "GridLayoutGroup": { "cellSize": { "x": 300, "y": 260 }, "spacing": { "x": 30, "y": 30 },
                       "constraint": 1, "constraintCount": 3, "childAlignment": 1 } }
```

Fill it with `LevelCard.prefab` instances (authored) or `Instantiate(cardPrefab, grid)` (data-driven); never compute cell positions in code.

## Sizing to content

- `ContentSizeFitter` `{ "horizontalFit", "verticalFit", "paddingLeft/Right/Top/Bottom" }` sets this rect's `sizeX`/`sizeY` to the extent of its enabled children plus padding. Main use: list content under a `ScrollRect` (`VerticalLayoutGroup` + `verticalFit`), chips and badges.
- `TextRenderer` `"autoSize": true` (with `wrapMode` 0) sizes its own rect to the text each frame. Wrapped text (`wrapMode` 1 Word, 2 Character) wraps at the rect width minus `marginL/R`.
- `WidthConstraint` `{ "minWidth", "maxWidth" }` (−1 = off) clamps `sizeX` after the fitter: a paragraph with a wide `sizeX` and `maxWidth` 900 wraps at 900.
- Fitters run inner first, so nested fits work. Verified chip row: `Chips` (HorizontalLayoutGroup spacing 16, `ContentSizeFitter` horizontalFit, anchored top-right) → `Chip` (Image, `ContentSizeFitter` horizontalFit, paddingLeft/Right 24, sizeY 64) → `Text` (`TextRenderer` autoSize).

## A responsive screen

```text
Canvas            fillParent                          ← root, safe area
├─ Background     fillParent, ignoreSafeArea, Image
├─ TopBar         top anchor, fillWidth, sizeY 150, ignoreSafeArea, Image
│  └─ Title       fillParent, TextRenderer, LocalizedText
├─ Score          top-left anchor+pivot, posX 40, posY -180
├─ Body           top anchor, sizeX 2000, WidthConstraint maxWidth 900, wrapMode 1
├─ LevelGrid      centred, GridLayoutGroup         ← LevelCard prefab instances
└─ BottomBar      bottom anchor, fillWidth, sizeY 170, HorizontalLayoutGroup (equal slots)
   ├─ German      Button.prefab instance
   └─ English     Button.prefab instance
```

Composition rules:

- Every visible block is its own entity; groups of blocks are a parent with a layout group. Reusable pieces (button, card, row, chip) are prefabs.
- Positions come from anchors and layout groups. Scripts never write `AnchoredPosition` for layout; they only set content (text, sprite, enabled). Exceptions: tracking a world object (`RectTransformUtility.TryWorldToAnchoredPosition`) and animation.
- Sizes come from the design grid (multiples of 8 or 10 UI units) and shared prefabs, not per-entity guesses.

## C# (`using Funke.UI;`)

`RectTransform`: `AnchorMin`, `AnchorMax`, `Pivot`, `AnchoredPosition`, `SizeDelta` (the `sizeX/Y` keys), `Size` (resolved, read-only), `LocalRotation` (radians), `LocalScale`. The fill and safe-area flags are scene-only. Layout components: `HorizontalLayoutGroup`, `VerticalLayoutGroup`, `GridLayoutGroup`, `ContentSizeFitter`, `WidthConstraint` with the same names in PascalCase (`funke api show Funke.UI.GridLayoutGroup`). Safe-area pixels: `Application.SafeArea`. Pointer and world mapping: `RectTransformUtility`.

The optional **Funke.UI package** has a separate retained widget tree (`WidgetCanvas`, own layout rules). A scene can mount several screen canvases as layers, so a HUD and a pause menu can be two views from two scripts: give the menu a higher `SortOrder` and set `Modal` while it shows (section "Screen layers" of the doc). It is not the built-in entity UI described here; read `Github-Docs/Documentation/Packages/Funke-UI.md` before mixing the two.

Funke.UI widget keys must be unique per tree. Give separately built parts named keys (`var hud = new Ids("hud"); hud["crosshair"]`) instead of small hand-written numbers; a duplicate drops the later widget and logs `[Funke.UI] Widget key ... is used twice` once (`funke editor logs --level warning`). To see what a running canvas holds, `funke editor exec "ui.inspect"`, then `funke editor exec "ui.inspect pick <x> <y>"` prints the widget's kind, key, path, rectangle, style and events, and `funke editor screenshot` shows the inspector panel (Ctrl+Shift+I in the editor).

## Common mistakes

| Wrong | Right |
|---|---|
| Stretch anchors (0,0)-(1,1) with `sizeX: 0` for a full-screen panel | `"fillParent": true` (else it is a zero-size point and children pile up in the centre) |
| `sizeDelta`, `margin`, `offsetMin`, `width` keys | `sizeX/sizeY`, padding on a parent layout group |
| Setting `posY` on children of a layout group | they are overwritten; change order, spacing or padding |
| `controlChildWidth: true` alone to stretch children in a row | add `childForceExpandWidth: true` |
| Content of a scroll list without a fitter | `ContentSizeFitter` `verticalFit`, top anchor and pivot |
| Root at a fixed 1920×1080 size on phones | `fillParent` root and edge anchors; `"uiScaleMode": "Fit"` for mixed orientations |
| Degrees in `rotation` | radians |
| Background stopping under the notch | `ignoreSafeArea` on backgrounds only; keep controls inside the safe area |

## Verify

1. `funke validate` (no "keys the engine never reads" warnings).
2. Landscape: `scripts\dev\Run.ps1 -App Runtime -Project <dir> -ScreenshotAt 1s`.
3. Portrait or another aspect: Run.ps1 has no window-size option. In a copy of the project set `"buildFullscreen": false, "buildWidth": 540, "buildHeight": 960` in `project.json` and run again (or `funke editor play --size 1080x2400` in an editor you launched yourself).
4. Desktop runs have zero safe-area insets; check notches on a device (`funke-make-a-mobile-app`).
