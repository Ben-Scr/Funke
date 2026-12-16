---
name: game-architecture
description: "Structure game code and data: system boundaries, ownership, update order, data-driven content with stable ids, and asset identity and lifecycle. Use when designing or reviewing a game's systems, when code has god objects or hidden global state, or when assets go missing, duplicate or leak."
---

# Game architecture

## Systems

1. Read the existing architecture first: ownership, update order, serialization, platform limits. Prefer an incremental change to a rewrite.
2. Keep simulation, presentation, input, persistence and networking apart. For each boundary define the interface, who owns the data, the lifecycle and the dependencies.
3. Content is data with validation and stable ids. Choose ECS systems, components or plain objects by measured need.
4. Define where the fixed step applies, the order of events, who disposes resources, which thread owns what, and how errors are handled.
5. Add tests for invariants and for the boundaries between systems. Write down significant decisions and migration steps.

Avoid god objects, hidden global state, circular dependencies and abstractions for needs that do not exist yet.

## Assets

- Stable ids, never paths or list positions, in everything that references an asset.
- Track dependencies, origin and licence per asset. Keep raw sources apart from processed files.
- Define who loads, who holds and who releases each asset.
- Test: missing asset, reload, unload, memory ownership.

## Done when

- Ownership is clear, boundaries are testable and the lifecycle is deterministic.
- Existing content still loads.
- Significant decisions are documented.

## In Funke

- Where behaviour belongs: an `EntityScript` for one entity, a `SceneSystem` for many entities in a scene, a `GlobalSystem` (listed in `project.json` `globalSystems`) for app-lifetime services. Scripts stay small (about 150 lines), one responsibility each, connected by events and Inspector fields: `funke-make-a-game` → `references/architecture.md`, `funke-scripting-guide`.
- Data: Data Assets (`funke-assets-and-content`).
- Asset identity: every asset has a `.meta` with a GUID, and scenes reference the GUID. Write the `.meta` before the asset, keep GUIDs stable, and never derive them from a list index (`funke-make-a-game` → `references/assets-and-meta.md`).
- Project layout and `project.json`: `funke-project-structure`.
- Objects, prefabs, effects and generators that stay editable: `funke-game-structure`.

## Related skills

`game-scene-architecture`, `game-async-loading`, `game-persistence`, `game-networking`, `game-performance`, `game-platforms`, `game-release`, `game-funke-integration`.
