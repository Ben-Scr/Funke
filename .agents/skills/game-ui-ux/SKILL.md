---
name: game-ui-ux
description: "Design and implement game menus, HUDs and interaction flows: screen inventory, layout across resolutions, focus and controller navigation, touch, typography, and finishing details such as states and micro-interactions. Use when building or reviewing any game screen, when navigation dead-ends or focus gets lost, or when text clips or is hard to read."
---

# Game UI and UX

Decide what the UI shows with `game-authentic-ui` first. This skill covers how screens are structured and behave.

## Workflow

1. Inventory screens, the paths between them, input modes and information priority. Define typography, spacing, colours, components and their states.
2. Lay out at the target resolutions, aspect ratios and safe areas. HUD information that matters stays legible during play and does not cover the action.
3. Implement focus order, keyboard and controller navigation, touch targets, back behaviour, and the loading, empty, error and confirmation states of each screen.
4. Support text scaling, contrast, cues beyond colour, remapping and reduced motion (`game-accessibility`). Leave room for longer translated text.
5. Test whole flows: launch to gameplay, pause, settings, exit. Capture screenshots at representative sizes and verify focus and touch.

Decoration never outranks readability. No dead-end screen and no invisible focus.

## Typography

1. Define the hierarchy (title, heading, body, label, number), sizes and fallback glyphs. Check the font's licence.
2. Text is live, never baked into images.
3. Choose a bitmap or distance-field font atlas to match the style.
4. Test the longest localized strings and contrast.

Check glyph coverage, clipping and readability at the smallest supported resolution, and what the fallback does for a missing glyph.

## Finishing

1. Hover, press, focus, selection and notifications share one set of motion tokens and animate separate layers (`game-ui-animation`).
2. Text and real values update at once. A decorative fill may ease, clipped rather than stretched; nine-slice borders and hit areas stay fixed.
3. An interrupted transition reverses from where it is. No doubled sound and no queued animation.
4. Check focus, touch, controller, long labels, scaling and reduced motion.

Test rapid toggling, fills at 0 and 100 percent, resizing, long labels and every input mode: no stale overlay, lost focus, delayed command or clipped text.

## Done when

- Layouts read at every supported size, components are consistent and navigation works with each input mode.
- Each screen's states (loading, empty, error, disabled) exist.
- Screenshots of the real UI at representative sizes are attached.

## In Funke

- `funke-game-ui` is the reference: `RectTransform` anchors and layout groups, `Image` with 9-slice (`imageType`), `Button`, `Slider`, `Toggle`, `Dropdown`, `InputField`, `ScrollRect`, `onClick` bindings in JSON, wiring from C#, pitfalls.
- Keyboard and gamepad focus is built in (`focusable`); order rules in `Github-Docs/Documentation/Engine-Core/UI-Focus-Order.md`. Safe area: `Application.SafeArea`. World-space canvases: `Engine-Core/World-Space-UI.md`.
- Fonts in `Assets/Fonts/` with their licence; fallbacks and shaping in `Assets/Font-Fallbacks.md` and `Assets/Text-Shaping.md`.
- UI entities use `RectTransform2D`, never a world transform as well.
- Several sizes without resizing a window: `funke editor play --size 1080x2400`, `funke editor screenshot`; input: `funke editor tap`, `key`.
- Templates for pause menu, level select and pop-in panels ship with `funke-make-a-game`.

## Related skills

`game-authentic-ui`, `game-ui-animation`, `game-ui-assets`, `game-onboarding`, `game-accessibility`, `game-async-loading` (loading screens), `game-feel` (input).
