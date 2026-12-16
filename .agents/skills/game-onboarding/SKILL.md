---
name: game-onboarding
description: "Teach controls and mechanics through progressive, in-context guidance: the first-session path, tutorials, contextual prompts, skip and replay. Use when designing the first minutes of a game, adding a tutorial or hints, or when new players get lost."
---

# Onboarding

Inputs: target audience, input devices, the core loop, accessibility and localization needs.

1. Map the first session from launch to the first real success. Mark what the player must already know at each step and where they are likely to fail.
2. Introduce one mechanic at a time, in context, with safe practice and immediate feedback. Prompts show the player's actual bindings on the device in use. No long required text.
3. A hint disappears once the action succeeded or the player dismissed it, and its completion is saved. Offer replay through a help or controls screen.
4. Support skipping and recovery. Guidance never covers a hazard or locks the player into a state they cannot leave.
5. Watch first-time players without coaching where possible. Record time to first success and where they got confused or quit. Do not invent these numbers.

Permanent control legends are not onboarding; see `game-authentic-ui`.

## Done when

- The first-session path was played from a fresh save.
- Prompts match the bindings on every supported device.
- Skip, replay and recovery work; tutorial progress survives a restart.
- Accessibility and localization were checked. Player comprehension that no human tested is marked NOT VERIFIED.

## In Funke

- Tutorial progress: `PlayerPrefs` for flags, or the save object. Test from a clean state with `--prefs-profile=<fresh name>` so the real save stays untouched.
- Hint text goes through `Localization`; pop-in and fade with `Funke.Tween`.
- A scripted first session (`funke test` or `funke run --input-script=…`) proves the path can be completed. It does not prove that a person understands it.

## Related skills

`game-authentic-ui`, `game-ui-ux`, `game-feel` (input), `game-accessibility`, `game-fun-evaluation`.
