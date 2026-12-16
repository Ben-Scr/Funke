---
name: game-production
description: "Plan and control game production: scope and milestones, the vertical slice, bounded improve-and-measure cycles, acceptance gates and the defect log. Use when planning a game or milestone, when a task says 'keep improving until it is good', or when deciding whether something is done."
---

# Game production

## Scope and milestones

1. Split features into must-have and optional. Optional features have no hidden dependencies on each other.
2. Map dependencies. Estimate from a measured prototype, not from a guess.
3. Keep a risk list: risk, owner, mitigation, the evidence that would retire it.
4. Every milestone ends in something playable with written acceptance checks. Review scope at each milestone and cut before adding.

Never promise a schedule that the prototype data does not support.

## Vertical slice

Prove final quality on a small piece before scaling content.

1. Choose one representative core loop and the riskiest target platform.
2. Set explicit targets for art, input, audio and frame time.
3. Build it start to finish with production assets, playable without developer help.
4. Record what it cost to produce and revise the scope from that number.

Done when the loop plays through unaided, there is evidence from the target hardware, the asset pipeline ran end to end, and features the slice did not prove are listed as unproven.

## Iteration cycles

For "make it better" work without a fixed task list:

1. Record the baseline build and captures, the available tools and the stop conditions. Default budget: three cycles.
2. Each cycle: pick one small coherent change with the highest expected impact, make it, rerun the affected tests, capture the same evidence as the baseline and compare.
3. Keep a change only when the evidence supports it. Revert only your own failed changes. Do not repeat an attempt that already failed.
4. Stop when the gates pass, the budget is used up, progress stalls or a needed tool is missing. Report blockers and the next concrete step.

The log lists per cycle: hypothesis, change, commands, evidence, outcome.

## Acceptance gates

- Declare the required checks before the work starts.
- Each gate gets PASS, FAIL or NOT VERIFIED plus its evidence. Missing evidence is not a pass.
- Rerun affected gates after every later change.
- An approved exception is recorded separately with who approved it and why. It does not turn the gate into a pass.
- Nothing required may be missing or unverified at release.

## Defect log

Each defect has a stable id, severity, reproduction steps, build, evidence path, and the observed behaviour kept apart from the suspected cause. Link the fix and the retest. A defect closes only with passing retest evidence, and a regression reopens the old id instead of creating a new one. Open blockers stay visible in every report.

## In Funke

- The brief and milestone notes live in the project's `Design/` folder (`Design/GameBrief.md`); see `funke-make-a-game` → `references/pre-production.md`.
- Baselines and retests are scripted runs: `funke test` for the core loop, `funke run --screenshot-at=… --fixed-step=60` for comparable captures (`game-testing`).

## Related skills

`game-dev-guide`, `game-testing`, `game-fun-evaluation`, `game-visual-critique`, `game-polish`.
