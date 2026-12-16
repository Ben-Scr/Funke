---
name: game-ai
description: "Implement NPC behaviour and navigation: perception, decision making (state machines, behaviour trees, utility), pathfinding on grids or navmeshes, local avoidance and AI budgets. Use when adding enemies or NPCs, when agents get stuck, cheat, feel dumb or unfair, or when AI costs too much frame time."
---

# Game AI and navigation

## Behaviour

1. Define each NPC's goals, senses, abilities, attack telegraphs, counterplay and difficulty parameters.
2. Choose the simplest structure that fits: a state machine, a behaviour tree or utility scoring. Keep sensing, deciding, navigating and acting separate, with rules for interruption and recovery.
3. NPCs know only what their senses give them, unless omniscience is a design decision.
4. Variety comes from decisions that depend on context, not from random noise. For combat test pursuit, retreat, repositioning, cooldowns and how enemies interact with each other.
5. Give AI updates a budget, stagger expensive queries across frames and test crowds. Provide a debug view of state, target and path.
6. Run repeatable encounters at each difficulty level.

Avoid: enemies that stand still and loop one attack, perfect aim, replanning every frame, difficulty that is only more health.

## Navigation

1. Choose a grid, a waypoint graph or a navmesh to match how agents move.
2. Model agent clearance and traversal costs.
3. Bound replanning: a budget per frame and a minimum interval per agent.
4. Handle moving blockers and unreachable goals explicitly. An agent that cannot reach its goal does something sensible instead of pushing against a wall.
5. Add local avoidance and stuck recovery.

## Done when

- Counterplay is readable and encounters reproduce from a seed.
- Navigation passes narrow passages, disconnected regions and moving obstacles. No agent stays stuck.
- Path cost and AI update time are measured and inside the budget for the largest intended crowd.

## In Funke

Navigation comes from packages in the `Funke-PackageRegistry` checkout, described in `Github-Docs/Documentation/Engine-Core/Navigation-and-Worlds.md`:

- `Funke.Navigation3D`: Recast/Detour navmeshes. Bake in the editor (**Tools › Navigation › NavMesh Bake**) or with `NavMesh3D.Bake`; query with `NavQuery3D` using `Begin` and `Step(budget)` to spread a search over frames. Results carry a status (`Found`, `Partial`, `NoPath`, …). The package returns corner points and never moves the entity.
- `Funke.Pathfinding` and `Funke.Pathfinding3D`: A* on weighted grids, waypoint graphs and ground heightfields, with incremental budgets and worker-thread searches.
- Tile games: `Funke.Tilemap2D` traversal, `Github-Docs/Documentation/Packages/Tilemap-Traversal.md`.

Run AI for many agents in a `SceneSystem`, with `IJobParallelFor` for heavy per-agent work. Draw state and paths with `Gizmo.Draw*`.

## Related skills

`game-combat`, `game-balancing`, `game-performance`, `game-procedural-generation`, `game-testing`.
