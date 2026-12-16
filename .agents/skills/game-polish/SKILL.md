---
name: game-polish
description: "Run a final cross-discipline quality pass over a game: play representative routes, log visible and experiential defects, fix by priority and retest. Use before a release or demo, or when asked to polish a game or make it feel finished."
---

# Polish pass

1. Choose representative routes through the game and capture a baseline: first launch, onboarding, the core actions, transitions, failure, exit.
2. Review visuals, animation, audio, input, UI, pacing and performance together, since defects often sit between disciplines. Log each defect with severity, location and reproduction steps (`game-production` → Defect log).
3. Fix blockers and frequent issues before cosmetic additions. Fix causes, and reuse the game's existing style and systems.
4. Check the edges: repeated actions, interrupted animations, loading, low frame rates, window resizing, each accessibility setting.
5. Replay the same routes, compare with the baseline and run the regression tests. Keep the list of what remains open.

Effects do not hide defects. The pass has an end: when the list is empty or the budget is spent, report.

## Where to look

| Symptom | Skill |
|---|---|
| Actions lack weight, feedback is missing or doubled | `game-feel` |
| Camera jitter, harsh cuts, leftover shake | `game-camera` |
| Snapping or sliding animation, loop seams | `game-animation` |
| Effects pop, linger or accumulate | `game-vfx` |
| Flat or flickering lighting, blown-out bloom | `game-rendering` |
| Lifeless or repetitive environments | `game-environment-art` |
| HUD clutter, debug text, generic panels | `game-authentic-ui` |
| Stuck or sluggish UI transitions, clipped text | `game-ui-animation`, `game-ui-ux` |
| Repetitive, clipping or missing sound | `game-audio` |
| Hitches and frame drops | `game-performance`, `game-async-loading` |
| Art that drifts in style or scale | `game-art-direction` |

## Done when

- No known critical defect remains in the verified scope.
- Presentation is consistent across the routes played.
- Release readiness is stated with evidence, and the open list is attached.
- For player-facing changes, the `game-fun-evaluation` verdict is carried into the report.

## In Funke

Baseline and retest use the same scripted run so captures are comparable: an input script per route with `--screenshot-at` at fixed game times and `--fixed-step=60` (`game-testing`). `funke-make-a-game` lists what counts as juice for a finished game: hit flash, small shake, particles on impact and pickup, pop-in panels, a sound on every action.

## Related skills

`game-visual-critique`, `game-testing`, `game-production` (iteration cycles), `game-fun-evaluation`, `game-release`.
