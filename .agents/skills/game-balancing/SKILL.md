---
name: game-balancing
description: "Tune difficulty, progression pacing, combat numbers, crafting costs and resource economies. Use when a game is too easy, too hard or grindy, when one strategy dominates, or when adding content that needs numbers."
---

# Game balancing

1. Write the intended difficulty curve, the player types to support, the progression milestones and the target session length.
2. List the numeric parameters and how they depend on each other. Model what matters for the game: damage and time to kill, resource income and spending, crafting costs, reward rates.
3. Look for dominant strategies, choices nobody would take, grind, bottlenecks and feedback loops that run away. A small simulation or a sensitivity check (change one input, watch the output) finds these faster than play.
4. Keep the numbers in data, not in code. Change a few variables at a time and keep versioned baselines to compare against.
5. Test early, middle and late game with different strategies and skill levels. Label each result as simulated or from human play.

Equal stats are not fairness. Do not invent telemetry or satisfaction scores.

## Done when

- Assumptions are written down and pacing is measured against the target.
- More than one viable strategy exists where the design intends a choice.
- A balance comparison can be reproduced from the baseline and the changed values.

## In Funke

- Balancing values are Data Assets (`.dataasset`), edited in the Inspector or by a generator that only creates missing files: `funke-make-a-game` → `references/data-driven.md`. Curves: `Graph` fields.
- A `[DevCommand]` such as `game.state` plus `funke run --fixed-step=60 --input-script=…` gives repeatable measurements of time to kill, income and level duration. An autoplay probe that logs the numbers is cheaper than guessing.

## Related skills

`game-design`, `game-combat`, `game-genres`, `game-fun-evaluation`, `game-testing`.
