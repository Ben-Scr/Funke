# Modular widget contracts

| Widget | Independent visual roles | Runtime behaviour |
|---|---|---|
| Slider | track, fill, thumb, optional ticks and focus ring | normalized value, drag, step, clipped fill, thumb travel |
| Progress or health bar | frame, empty track, fill, optional damage overlay | separate current and delayed values, masked inside the frame |
| Button | background, optional icon, focus overlay | normal, hover, pressed, disabled; live label |
| Panel or window | frame, background, optional corner ornaments | 9-slice, live title, content padding |
| Scrollbar | track, thumb, optional arrows | thumb size from the viewport-to-content ratio, with a minimum |
| Checkbox | box, check, optional indeterminate mark | checked, unchecked, mixed; disabled and focus |
| Radio | ring, selected dot | exclusive selection |
| Toggle | track, knob | on and off state, knob motion |
| Dropdown | field, arrow, popup panel, row highlight | open and close, live options, focus, scrolling |
| Text input | field, focus and error overlay | live text, caret, selection, placeholder |
| Inventory slot | frame, item icon, selection, rarity, cooldown overlay | live count, drag and drop, clipping, empty state |
| Tab | background, active indicator, optional icon | selection, live label |
| Tooltip | panel, optional pointer | dynamic content, placement at screen edges |

## Slicing

Insets are `[left, top, right, bottom]` in source pixels, not counting atlas gutters. A 9-slice divides the source into fixed corners, edges that scale on one axis and a centre that scales on both. A horizontal 3-slice has zero top and bottom insets; a vertical one has zero left and right. The destination must be larger than the sum of the fixed borders. Tile the centre only when the engine repeats it without seams; otherwise the art must be safe to stretch. Corners are never stretched. Content padding is a separate value. Atlas UVs exclude extrusion and gutters. Alpha is straight or premultiplied as the renderer expects, consistently.

## Slider geometry

For a horizontal slider whose thumb centre travels from `a` to `b`: `t = clamp((value - min) / (max - min), 0, 1)` and `x = a + t * (b - a)`. Fill bounds are defined on their own, with the fill's end at the thumb centre where intended. At `t = 0` no fill is drawn. A very short fill is the full-size fill clipped, not a fill with squeezed caps. Vertical and right-to-left variants reverse direction explicitly. `max == min` is handled without a division by zero. Hit areas may be larger than the art; focus and pointer capture are the engine's job.
