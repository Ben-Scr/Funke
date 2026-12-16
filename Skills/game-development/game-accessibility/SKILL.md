---
name: game-accessibility
description: "Make a game accessible and localizable: remapping, readable text, non-colour cues, subtitles, reduced motion, difficulty options, externalized strings, plural rules, font fallback and right-to-left layout. Use when adding settings or options, translating a game, or reviewing a game for accessibility barriers."
---

# Accessibility and localization

## Accessibility

- Input: remappable controls, no required simultaneous or rapid presses without an alternative.
- Vision: text that scales, sufficient contrast, and never colour as the only carrier of meaning (add shape, icon, pattern or label).
- Hearing: subtitles for speech and a visual cue for every sound that matters to play.
- Motion: a setting that reduces or removes shake, flashes, parallax and large movement while keeping the feedback.
- Difficulty: adjustable where the design allows; separate intended challenge from needless barriers.

Test keyboard-only and controller-only navigation, contrast, reduced motion and each alternative cue. Document what is not supported.

## Localization

- No player-facing string in code or baked into art. Every string has a key.
- Use plural rules and locale formatting for numbers, dates and currency. Do not build sentences by concatenation.
- Fonts cover the glyphs of every shipped language, with a fallback font for the rest.
- Layout tolerates text that is 30 to 40% longer. Support right-to-left where a shipped language needs it.

Test pseudo-localization (long, accented strings), the longest real strings, missing glyphs and switching language at runtime.

## Done when

- The game is playable start to finish with each accessibility option on.
- Every shipped language shows no clipped text, missing glyph or untranslated key.

## In Funke

- Strings: `Assets/Localization/<lang>.json`, the `LocalizedText` component and `Localization.Get/Format/SetLanguage`. Guides: `Github-Docs/Documentation/Engine-Core/Localization.md`, `Editor/String-Tables.md`.
- Fonts and scripts: `Assets/Font-Fallbacks.md`, `Assets/Text-Shaping.md` (complex scripts need the optional `Funke.TextShaping` module, which is off in new projects).
- On Android, iOS and Web the culture is invariant: format dates and numbers by hand instead of relying on `CultureInfo`.
- Keyboard and gamepad focus is built into the UI (`focusable`; `Engine-Core/UI-Focus-Order.md`). Settings persist with `PlayerPrefs`; the `GameSettings.cs` template shows the pattern.

## Related skills

`game-ui-ux`, `game-authentic-ui`, `game-ui-animation` (reduced motion), `game-feel`, `game-audio`, `game-onboarding`.
