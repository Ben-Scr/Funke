---
name: funke-component-ui-widgets
description: "Author Funke UI widgets in scene and prefab JSON: Image (9-slice), UI text, Button, Toggle, Slider, CircularSlider, Dropdown, InputField, ScrollRect, Scrollbar, Interactable and Mask. Covers state colours and sprites, onClick/onValueChanged/onSubmitted bindings, child naming, keyboard and gamepad focus, scroll lists and masks. Use when building or fixing menus, HUD controls and lists, or when a widget ignores its settings, does not react or does not scroll."
---

# UI widgets

A widget is an entity with `RectTransform2D` + `Interactable` + the widget component, usually an `Image` for its background, and named child entities for its parts. Nothing is added for you when a scene loads: write every component. Exact keys: `funke schema scene`. `funke validate` warns about keys the engine never reads; your files must pass it without such warnings.

Layout (anchors, layout groups, safe area): `funke-component-ui-layout`. Translated labels: `funke-component-localization`. What to show and how it should look: `funke-game-ui`. Reacting from C#: `funke-script-ui`.

## Which widget

| Need | Component | Named children it finds by itself |
|---|---|---|
| Picture, panel, icon, bar | `Image` | — |
| Label | `TextRenderer` on a child with its own `RectTransform2D` | — |
| Press to act | `Button` | — (label is just a child) |
| On/off | `Toggle` | `Checkmark` (Image; enabled while on) |
| Value in a range | `Slider` | `Background`, `Fill`, `Handle` |
| Dial, radial timer | `CircularSlider` | `Handle` |
| One of N | `Dropdown` | `Label` (TextRenderer showing the selection) |
| Text entry | `InputField` | `Text` (TextRenderer) |
| Scrolling list | `ScrollRect` | `Viewport` (or the masked child) → `Content`; or `Content` directly (below) |
| Scroll position bar | `Scrollbar` | `Handle` |
| Clickable/focusable anything | `Interactable` alone | — |
| Clip children | `Mask` | — |

## Composition

- **A screen is a hierarchy of small entities**: root → panel → layout group → widget instances. Never one giant entity, never widgets positioned by code.
- **Reusable widgets are prefabs** (`Prefabs/UI/Button.prefab`, `LevelRow.prefab`). Style lives once in the prefab; each scene instance only overrides what differs: label text, its `onClick`, a state. Changing the prefab restyles every button.
- **Lists are a row prefab instantiated into a layout group** by a small script; the layout positions the rows.
- **Visual style comes from shared assets**: one rounded 9-slice texture for every panel and button, one font, colours kept in the prefab, or in a theme Data Asset when code needs them (`funke-script-assets-and-saves`). Do not paste the same RGBA literals into every entity or script.
- **Wiring is visible**: `onClick`/`onValueChanged` bindings to public methods in the JSON (shown in the Inspector), not `FindEntityByName` lookups in code.
- **Display scripts only display.** The method a button calls forwards to the owner of the state (see `Skills/funke/game/funke-make-a-game/references/architecture.md`).

Prefab instance with its own label and click target (verified):

```json
{ "Origin": "Prefab", "PrefabGUID": "<Button.prefab GUID>", "uuid": "5000000000000000005", "name": "PlayButton",
  "parentUuid": "<Buttons uuid>",
  "Overrides": { "Button.onClick": [ { "entity": "<MainMenu uuid>", "class": "MainMenu", "method": "Play",
                                       "enabled": true, "argKind": 0, "argValue": "" } ] },
  "EntityOverrides": { "1002": { "TextRenderer.text": "Play" } } }
```

## The button prefab

```json
{ "version": 1, "type": "Prefab", "Entities": [
  { "uuid": "1001", "name": "Button",
    "RectTransform2D": { "sizeX": 420, "sizeY": 96 },
    "Image": { "r": 1, "g": 1, "b": 1, "a": 1, "textureAsset": "<Panel.png GUID>", "imageType": 1 },
    "Interactable": { "interactable": true, "focusable": true },
    "Button": { "transitionMode": 0,
      "normal":   { "r": 0.20, "g": 0.45, "b": 0.90, "a": 1 },
      "hovered":  { "r": 0.30, "g": 0.55, "b": 1.00, "a": 1 },
      "pressed":  { "r": 0.12, "g": 0.30, "b": 0.65, "a": 1 },
      "disabled": { "r": 0.40, "g": 0.40, "b": 0.45, "a": 0.5 },
      "focused":  { "r": 1.00, "g": 0.75, "b": 0.25, "a": 1 },
      "onClick": [] } },
  { "uuid": "1002", "parentUuid": "1001", "name": "Label",
    "RectTransform2D": { "fillParent": true },
    "TextRenderer": { "text": "Button", "fontSize": 40, "alignment": 1, "valign": 1 } } ] }
```

## States and transitions (Button, Toggle, Slider, Dropdown, InputField, Scrollbar, CircularSlider)

| Key | Meaning |
|---|---|
| `transitionMode` | 0 ColorSwap (default), 1 SpriteSwap, 2 None |
| `normal`, `hovered`, `pressed`, `disabled`, `focused` | `{r,g,b,a}` objects. Button defaults: white, 0.85 grey, 0.65 grey, 0.5 grey at alpha 0.5. `focused` alpha 0 (default) = use `hovered` |
| `normalSprite` … `focusedSprite` | texture GUID **strings** for SpriteSwap, `"0"` = none. Unset focus sprite → hovered, then normal; other unset states → normal |
| `targetGraphic` (Button only) | entity uuid string whose Image gets the tint; `"0"`/absent = the button's own Image |

- **ColorSwap overwrites the Image colour every frame.** The Image's own `r,g,b` is ignored; put the resting colour in `normal`. A Scrollbar or Toggle left at the default `normal` turns white.
- What gets tinted: Button → target graphic or itself; Toggle, Dropdown, InputField → own Image; Slider → the `Handle` Image (its own Image without a handle); Scrollbar → the `Handle` Image when the handle has an Interactable, else its own Image (the track).
- Disable a control: `"interactable": false` on its `Interactable` (shows `disabled`). Hide it: `"disabled": true` on the entity.

## Values and events

| Widget | Keys (defaults) | Event key → method parameter |
|---|---|---|
| `Slider` | `value` 0.5, `min` 0, `max` 1, `wholeNumbers`, `direction` 0 LeftToRight / 1 RightToLeft / 2 BottomToTop / 3 TopToBottom, `isReadOnly`, `labelEntity` (text set to the percentage) | `onValueChanged`, `argKind` 3 → `float` |
| `Toggle` | `isOn`, `isReadOnly`, `checkmarkEntity` | `onValueChanged`, `argKind` 1 → `bool` |
| `Dropdown` | `options` `["Easy","Hard"]`, `selectedIndex`, `rowHeight` 28, `popupBackground`, `optionTextColor`, `optionHoverColor` | `onValueChanged`, `argKind` 2 → `int` |
| `InputField` | `text`, `placeholder` ("Enter text..."), `characterLimit` 0, `contentType` 0 Standard / 1 AlphaNumeric / 2 Alpha / 3 Integer / 4 Decimal, `isSecret`, `multiline`, `lineLimit`, `textColor`, `placeholderColor`, `caretColor`, `selectionColor` | `onValueChanged`, `onSubmitted` (Enter), `argKind` 5 → `string` |
| `CircularSlider` | `value`, `min`, `max`, `startAngle` 90 (degrees, top), `sweep` 360, `clockwise`, `ringThickness` 20, `ringSegments` 64, `background`/`fill` colours | no JSON event: C# `ValueChanged` |
| `Scrollbar` | `value` 0..1, `size` 0.2, `numberOfSteps` 0, `direction` (as Slider) | C# `ValueChanged` |

A binding: `{ "entity": "<uuid string>", "class": "MainMenu", "method": "SetVolume", "enabled": true, "argKind": 3, "argValue": "" }`. `entity` `"0"` = this entity (use that inside prefabs: a row's button calling the row's own script). `argKind`: 0 Void, 1 Bool, 2 Int, 3 Float, 4 Double, 5 String, 6 Vec2, 7 Color, 8 EntityRef. When `argKind` matches the widget's value type the method receives the live value; otherwise it gets `argValue` (a fixed argument: `"argKind": 5, "argValue": "de"` calls `SetLanguage("de")`). The method must be public on a script attached to the target entity, or the log says `has no live instance on the target entity`.

Slider parts: the slider's own rect is the track. `Fill` is resized by the engine every frame (style it only through its Image); `Handle` keeps its `sizeX/sizeY` and is moved along the track. Make the slider rect the inner track and draw a decorated frame as a larger sibling or parent.

## Focus, keyboard and gamepad

- `"focusable": true` on each `Interactable` that should take part (default false). Tab/Shift+Tab walk them in **hierarchy order** (child order in the file), Enter/Space activates. There is no tab index: reorder entities instead.
- Arrow keys move linearly; `"spatialNavigation": true` (on all participants) picks the nearest control in the arrow's direction; `navigationLeft/Right/Up/Down` (uuid strings) force a neighbour; `navigationWrap` wraps at edges.
- Sliders take Left/Right (1 % of the range, or 1 for `wholeNumbers`), Home/End; open dropdowns take Up/Down and Enter; input fields keep the arrows for the caret.
- Show focus: give `focused` a colour or a `focusedSprite`. No outline is drawn by itself.
- A full-screen dim layer behind a popup needs its own `Interactable` (`focusable` false), or clicks fall through to the menu below.

## Scroll lists

```text
LevelList  RectTransform2D, Image (frame), Interactable, ScrollRect
├─ Viewport  RectTransform2D (inner size), Image (plain or rounded 9-slice), Mask
│  └─ Content  RectTransform2D {anchorMinY 1, anchorMaxY 1, pivotY 1}, VerticalLayoutGroup, ContentSizeFitter {verticalFit}
│     └─ rows instantiated from LevelRow.prefab
└─ Scrollbar Vertical  RectTransform2D, Image, Interactable, Scrollbar {direction 3}
   └─ Handle  RectTransform2D, Image, Interactable
```

```json
"ScrollRect": { "horizontal": false, "vertical": true, "movementType": 2, "verticalScrollbarVisibility": 1 }
```

- `content`, `viewport` and the scrollbars may stay unset when the children follow this structure (verified 2026-12-16 with wheel and touch drag). The engine looks for: viewport = the child named `Viewport`, else the first child with a `Mask`, else the ScrollRect itself; content = the viewport's child named `Content`, else its first RectTransform child. Short form: `Mask` on the ScrollRect and `Content` as its direct child. Setting `content` and `viewport` (uuid strings) still works and wins; with only `content` set, its holder under the ScrollRect becomes the viewport.
- The `Handle` needs its own `Interactable`, or it cannot be dragged. `direction` 3 (TopToBottom) gives `value` 0 at the top of the list; 2 (BottomToTop) looks the same on screen and counts from the end.
- Content never resolves to the ScrollRect or the viewport; such refs (also old saved ones) are cleared and resolved again. C# `ScrollRect.Content`/`Viewport` return the resolved entities, already in `OnStart`.
- Content is top-anchored with pivot top; its `sizeY` must be the list height: `ContentSizeFitter` `verticalFit` over a `VerticalLayoutGroup` does that. Scrolling moves its `posY` from 0 down to `height − viewport height`.
- `movementType` 0 Unrestricted / 1 Elastic (default) / 2 Clamped; `inertia` true; `scrollSensitivity` 5 (wheel). Mouse drag, touch drag and the wheel all scroll; a drag that starts on a row button cancels that button's click.
- Clip with a `Mask` on the `Viewport`. A Mask on a sliced or tiled Image clips by the Image as drawn, so a rounded 9-slice panel keeps its corner size and the rows reach into the corners (verified 2026-12-16). A Simple Image clips with its texture stretched over the rect.
- Hundreds of rows: keep a fixed pool of row entities and change their contents while scrolling (`funke-script-ui`).

## Images

`Image`: `r,g,b,a` (flat keys), `textureAsset` (GUID string; omit for a solid colour), `spriteName` (slice from the `.meta`), `sortOrder`, `sortLayer`, `materialAsset`, `filterMode` 1. 9-slice: `"imageType": 1` (Sliced) or `2` (Tiled), `"border": [left, bottom, right, top]` in texture pixels, `"borderScale"` 1. Store the border once in the texture's `.meta` (`funke sprite border Assets/Textures/UI/Panel.png --border 16`) and leave the Image's `border` out or all 0; every Image then slices alike. Art rules for slicing: `funke-game-ui`, `funke-game-art`.

## C# pointers (`using Funke.UI;`)

`Button.Clicked`, `Slider.ValueChanged` / `SetValue(v, notifyEvent)` / `MinValue` / `MaxValue`, `Toggle.ValueChanged`, `Dropdown.SelectedIndexChange` / `SetOptions`, `InputField.ValueChanged` / `SubmittedThisFrame` / `PlaceholderText`, `ScrollRect.ValueChanged` / `SetNormalizedPosition`, `Interactable.IsInteractable` / `Focusable` / `IsFocused`, `Image.Type` / `Border`. C# names differ from JSON keys (`MinValue` vs `min`). Check with `funke api show Funke.UI.Slider`.

## Common mistakes

| Wrong | Right | Effect of the wrong key |
|---|---|---|
| Slider `minValue`, `maxValue` | `min`, `max` | ignored, range stays 0..1 |
| InputField `placeholderText` | `placeholder` | ignored, shows "Enter text..." |
| Button `normalColor`, `hoverColor` | `normal`, `hovered` | ignored, stays white |
| Image `color: {…}` | flat `r,g,b,a` | ignored |
| `"targetGraphic": 5000…` (number) | `"5000…"` (string) | entity refs must be strings, a number is dropped silently (no validate warning) |
| ScrollRect whose rows sit directly under it next to a `Viewport` child | rows under `Viewport/Content` | content resolves inside the viewport only |
| Content not top-anchored or `sizeY` 0 | top anchor, pivot top, ContentSizeFitter | nothing to scroll |
| Image colour set, Button `normal` left white | colour in `normal` | widget turns white |
| `onValueChanged` with `argKind` 0 to a `SetVolume(float)` | `argKind` 3 | method not found, no value |
| Rows positioned with `posY` from code | layout group + prefab | breaks on resize and on every new row |

Check every scene with `funke validate`, then look at it: `scripts\dev\Run.ps1 -App Runtime -Project <dir> -ScreenshotAt 1s`, and drive it with `-InputScript` (mouse, `scroll`, `touch`, `key`, `text`) to prove clicks, Tab focus, typing and scrolling (`funke-cli-testing`).
