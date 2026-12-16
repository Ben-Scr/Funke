---
name: game-genres
description: "Genre checklists for survival, first-person shooter, roguelike, platformer, RPG, strategy, sandbox and simulation games: what each genre must define and what to test. Use at the start of a game in one of these genres or when reviewing whether a genre's basics are covered."
---

# Genre checklists

Each entry lists what to define and what to test. Mechanics detail is in `game-design`; tuning in `game-balancing`.

## Survival

- Define: renewable and finite resources; hunger and recovery rates set against the time exploration takes; early tools; a safe way back after a mistake.
- Test: the first day, scarcity, recovery after death, long-term progression.
- Fun probe: is gathering a trade-off or repetitive clicking? Does exploring lead to discovery?

## First-person shooter

- Define: weapon roles, recoil, hit feedback, encounter distances. Keep the viewmodel separate from world geometry.
- Test: mouse, controller and touch where supported; measured input response; hit registration; readability; fair encounters.
- Fun probe: are movement, aiming and weapon choice satisfying beyond the damage numbers?

## Roguelike

- Define: the run loop, the seed, reward choices, risk against synergy. Separate permanent unlocks from run state.
- Test: several seeds, more than one viable build, clean reset between runs.

## Platformer

- Define: jump arc, acceleration, coyote time, input buffering. Build every challenge inside the measured movement envelope.
- Test: jump reach against level geometry, checkpoints, identical behaviour at different frame rates.

## RPG

- Define: quest state graphs, build roles, the reward economy, branching choices, save migration.
- Test: every quest reachable, each build viable, state persists.

## Strategy

- Define: resource flows, counters, command semantics, a budget for unit navigation and AI, information the player can read.
- Test: economy stays bounded, commands are reliable, each strategy has a counter.

## Sandbox

- Define: rules that compose, ownership, undo or recovery. Limit exploits without removing creativity.
- Test: interacting systems, persistence, recovery from unusual actions.
- Fun probe: do the systems produce interesting outcomes the player chose?

## Simulation

- Define: state variables with units, causal rules, time scale. Bound the off-screen simulation.
- Test: invariants, stability over long runs, reproducibility, behaviour against the reference.

## In Funke

`funke-make-a-game` → `references/2d-games.md` has recipes for platformer, top-down and tile levels with a pixel-perfect camera; `references/3d-games.md` covers 3D level generators, Jolt physics recipes and feel.

## Related skills

`game-design`, `game-balancing`, `game-feel`, `game-combat`, `game-procedural-generation`, `game-fun-evaluation`.
