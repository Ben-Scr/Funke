---
name: game-platforms
description: "Support target platforms and devices: capability differences, fallbacks, and mobile-specific quality such as touch, safe areas, aspect ratios, thermal throttling, memory pressure and suspend and resume. Use when adding a platform, porting to phones or web, or when a game misbehaves on one device class."
---

# Platforms and mobile quality

## Platform support

- Per target, record the graphics API, OS versions, input methods, memory and storage limits.
- Where a capability is missing, implement an explicit fallback and say so in the settings or the notes.
- Build and run every platform the game claims. Hardware that was not available is marked NOT VERIFIED.

## Mobile

1. Touch: target sizes, gestures, no hover dependence. Check safe areas (notch, rounded corners, system bars) and the full range of aspect ratios.
2. Profile on a real device for several minutes: thermal throttling and memory pressure appear late.
3. Exercise suspend, resume and interruptions (call, notification, app switch, screen lock). No state is lost.
4. Test battery use and the quality presets on representative hardware, including a weak device.

Desktop-only effects never make the phone version unusable.

## Done when

- Each claimed target was built and launched, with evidence per device.
- No lost state across lifecycle transitions.
- Device-specific performance numbers are recorded with device model, resolution and preset.

## In Funke

- Platform facts and limits: `Github-Docs/Documentation/Known-Limitations.md`. Current highlights: desktop games export only for the editor's own OS; Android builds arm64-v8a; C# runs on Mono on Android, iOS and Web (interpreted on iOS and, without the export option `precompileScripts`, on the Web; several times slower than desktop JIT); on those platforms the culture is invariant, so `new CultureInfo("de-DE")` and culture-specific formatting do not behave as on desktop.
- Android, iOS and Web come from platform packages: `Github-Docs/Documentation/Editor/Platform-Packages.md`, `Editor/Platform-Export-Testing.md`; building: `funke-build-and-ship`.
- Safe area: `Application.SafeArea` and the `RectTransform` safe-area support (`funke-game-ui`). Phone layouts without a phone: `funke editor play --size 1080x2400`, then `funke editor tap 0.5 0.4` and `funke editor screenshot`.
- Quality presets: `RenderSettings` and **Project Settings → Graphics** (`Engine-Core/Graphics-Settings.md`).
- Phone apps that are not games: `funke-make-a-mobile-app`.

## Related skills

`game-performance`, `game-accessibility`, `game-feel` (input), `game-release`, `game-testing`.
