---
name: game-ui-animation
description: "Design and implement UI motion for menus, HUDs and widgets: motion tokens, state transitions, interruption and retargeting, fills and sliders, and reduced-motion behaviour. Use when animating buttons, panels, bars or screen transitions, or when UI animations get stuck, queue up, block input or distort artwork."
---

# UI animation

## Motion tokens

Define named tokens for duration, easing, delay, distance, opacity and interruption policy, and a reduced-motion alternative for each. Starting ranges to tune per game: feedback 80 to 150 ms, widget transitions 120 to 220 ms, panel transitions 180 to 320 ms. Widgets are built from separate layers (track, fill, thumb, overlays, sliced frames); an interactive animation is never baked into one flat image.

## Workflow

1. Inventory the states that apply: normal, hover, pressed, focus, selected, disabled, loading, error, open, close. Define the transitions and who owns input during them. Keyboard, controller, mouse and touch all stay usable.
2. Animate properties separately: opacity, transform, clip or fill, colour; layout only when needed. Slice corners stay intact, fills are clipped or tiled rather than squeezed, scale has a deliberate anchor and hit targets do not move.
3. A retargeted animation starts from the value currently displayed. Cancel or reverse in-flight transitions deterministically; no queue of tweens, no stale callback, no double activation. Define visibility, focus and hit-testing during enter and exit; modal focus and dismissal stay correct.
4. Real values and presentation are separate. A slider thumb follows input at once; a smoothed fill never delays the value. A damage overlay on a health bar may lag on purpose while the number stays true. Handle zero, full and rapid reversal. Decide which clock the UI uses so it behaves correctly while the game is paused.
5. Reduced motion: instant or short fades, no travel, parallax or shake, with feedback and focus visibility kept. Avoid flashing and motion over text or controls.
6. Test rapid clicks, repeated open and close, drag reversal, focus changes, disabling mid-transition, resize, long localized text, pause and resume, low frame rate and reduced motion. Profile layout rebuilds, allocations and overdraw.

## Do not

Animate every element, hold input until decoration finishes, time by frame count, or restart a tween from its original value on every update.

## Done when

- Tokens and the state transition contract are written; every relevant input method was verified.
- No stuck state, queued animation, stale callback, blocked input or lost focus.
- Fills and sliders are right at the ends and in between, with no stretched texture or broken slice.
- Reduced motion keeps all functions. Evidence comes from the running UI.

## In Funke

- Package `Funke.Tween` (install and API: `funke-package-tween`): `MoveTo`, `ScaleTo`, `FadeTo`, `Punch*`, `Shake*`, `Tween.Sequence()`, `Tween.Delay`. Use `.SetLink(Entity)` on custom tweens so they end with their entity.
- Pause-safe UI motion runs on unscaled time; the `PopIn.cs` and `SceneFlow.cs` templates in `funke-make-a-game` do this.
- Longer authored motion: `Animator` clips on UI entities.
- Motion values belong in the motion section of `Design/DesignLanguage.md`.
- Widget states, fills and slicing: `funke-game-ui`.

## Related skills

`game-ui-ux`, `game-ui-assets`, `game-authentic-ui`, `game-animation`, `game-accessibility`, `game-feel`.
