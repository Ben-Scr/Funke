---
name: game-visual-critique
description: "Review what a game actually looks like and catch visual regressions: critique runtime screenshots and video, rank findings, compare before and after captures, keep visual baselines and benchmark image quality against frame time. Use when asked to review or improve how a game looks, after a visual change, or to check that a change did not alter rendering."
---

# Visual critique and regression

Review captures from the running game, never the source code or the intended look.

## Critique

1. Collect runtime captures with their camera, game state and platform, plus the approved references.
2. Go through silhouette, composition, asset fidelity, material response, lighting, animation, UI, atmosphere and technical artifacts. Flicker, jitter and sorting pops need video or a frame sequence; a still cannot show them.
3. Per finding: evidence path, location on screen, severity, expected result, suspected cause, the skill that owns the fix, and how to retest. Keep observable defects apart from taste and from guesses.
4. Rank blockers and large perceptual problems above small polish.
5. Compare before and after under the same conditions.

No numeric quality score without a defined basis. Areas that were not looked at are listed as not reviewed.

## Regression

- Capture with fixed camera, seed, resolution, lighting, settings and game time.
- Keep approved baselines. A changed baseline is approved by a person, never automatically.
- Mask only nondeterminism that is documented (particles, animated noise).
- A pixel difference is a diagnostic. It says that something changed, not whether the result is better.

`scripts/compare.py baseline.png candidate.png diff.png --threshold 0` writes a white-on-black mask of changed pixels and prints the changed fraction and mean error (needs Pillow and NumPy). Always open the diff and both images.

## Visual benchmarking

1. Fix scene seed, camera, resolution and hardware settings.
2. Capture the reference and the candidate.
3. Measure the image difference and the frame-time distribution (median and tail) for both.
4. Judge the perceptual change separately from the numbers. Repeat noisy runs.

## Done when

- Every major finding has evidence and a concrete correction.
- Comparisons can be reproduced from the recorded settings.
- Unresolved and unreviewed areas are marked.

## In Funke

- Comparable captures: `funke run --fixed-step=60 --screenshot-at=2s,5s --screenshot-dir=<dir>` with the same input script and `--exec` setup for baseline and candidate. From an open editor: `funke editor play --size 1920x1080`, `funke editor screenshot shot.png` (offscreen).
- Open every screenshot and look at it; a file on disk is not an inspection.
- In projects, compare with `Design/style-sample.png` and `Design/DesignLanguage.md`.
- Engine-level GPU regression tests are separate: `Github-Docs/Documentation/Editor/GPU-Regression-Testing.md`.

## Related skills

`game-visual-quality`, `game-art-direction`, `game-testing`, `game-polish`, `game-performance`, `game-authentic-ui`.
