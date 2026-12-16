---
name: game-design
description: "Design and evaluate game mechanics and systems: the core loop, player decisions, progression and rewards, inventory and crafting, and persistent world simulation. Use when inventing or changing a mechanic, when a loop feels shallow or grindy, or when implementing inventory, crafting, unlocks or simulated world state."
---

# Game design

## Core loop and mechanics

1. Name the audience, the player fantasy, the genre, the constraints and the pillars (`game-creative-direction`). Approved mechanics stay unless a change is justified.
2. Map three loops: moment to moment, one session, long term. For each feature write: player intent, input, rule, feedback, reward, cost, failure and recovery.
3. Prototype the smallest playable version before adding content. Prefer a mechanic with a real trade-off or an interaction with another system over a variant of an existing one.
4. Check onboarding, agency, pacing, mastery, accessibility and replay value.
5. Play representative sessions. Record decisions made, downtime, confusion and dominant strategies, then revise.

Feature count is not depth. A game is not called fun without player evidence (`game-fun-evaluation`).

## Progression and rewards

- Define unlock dependencies, pacing, resource sinks and the difficulty curve as data.
- No required grind without a purpose the player can see.
- Simulate the progression paths and play early, middle and late game. Use measured playtime where it exists.

## Inventory and crafting

- Stable item ids, stack limits, capacity rules and recipe validation live in the authoritative state. The UI only displays it.
- Transfers are atomic: an item is never duplicated or lost when a move fails halfway.
- Test: full inventory, invalid recipe, the same request sent twice, and conservation of items across save and load.

## World simulation

- Define the authoritative state and its update rate. Model resource flows and cap populations.
- Use seeded randomness. Off-screen regions update coarsely but must reach the same result the player would have seen.
- Persist only the state that cannot be regenerated.
- Test long runs, conservation rules, save and load, and off-screen consistency. Measure the simulation cost.

## Done when

- The core loop is playable, decisions matter, rules are understandable and failure is recoverable.
- Observations from actual play are written down.
- The system-specific tests above pass for the systems the task touched.

## In Funke

- Tunable content (items, recipes, unlock tables, enemy stats, curves) belongs in Data Assets, not in constants: `funke-make-a-game` → `references/data-driven.md`, `funke-assets-and-content`.
- Curves use a `Graph` field and `Curve.Evaluate(t)`. Seeded randomness: `new Random(seed)`.
- Many-entity simulation runs in a `SceneSystem` with `Scene.Query<…>()`; app-lifetime state in a `GlobalSystem` (`funke-scripting-guide`).
- Saved state: `SaveData.Save<T>(slot, obj)` / `TryLoad<T>` (`game-persistence`).

## Related skills

`game-genres`, `game-balancing`, `game-combat`, `game-physics`, `game-narrative`, `game-onboarding`, `game-procedural-generation`, `game-creative-direction`, `game-fun-evaluation`.
