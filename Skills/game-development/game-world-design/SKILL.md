---
name: game-world-design
description: "Design playable spaces: authored levels, level flow and pacing, landmarks and routes, and biomes with distinct identity. Use when building or reviewing a level or world layout, when a world feels empty, uniform or confusing, or when defining biomes. Generation algorithms are in game-procedural-generation."
---

# World and level design

## World

1. Define scale, how the player traverses it, biome identity, how often landmarks appear, where resources are and the routes players take. Establish a reference scene with the art direction.
2. Vary density on purpose: dense areas, open areas, and paths between them. Uniform scatter is not design.
3. Check spawn safety and access to essential resources.
4. Look at the map at several scales and walk the representative routes.

## Levels

1. Per level: player goals, traversal metrics (jump reach, run speed, sight range) and encounter pacing.
2. Block out routes and landmarks before any art.
3. Test sightlines, cover and spaces to recover.
4. Iterate from playtest observations.

Every required goal is reachable, alternate routes work, spawns are safe, and traversal times and observed pacing are written down.

## Biomes

1. Per biome: climate, terrain, vegetation, resources, hazards.
2. Blend boundaries from shared fields (temperature, moisture, height) so neighbours agree.
3. Give each biome transition assets and its own local landmarks.
4. Check several seeds: resource access, continuity at transitions, and that each biome is recognizable at gameplay scale.

## Done when

- Routes are navigable, landmarks orient the player and exploration is rewarded.
- No unreachable area holds required content.
- For generated worlds, the checks in `game-procedural-generation` pass.

## In Funke

- Levels are scenes or prefabs placed by a generator in `Tools/`; anything beyond a handful of objects is generated, not hand-edited (`funke-make-a-game` → Generators, `references/scene-json.md`).
- Tile levels: package `Funke.Tilemap2D`. 2D terrain: `Github-Docs/Documentation/Engine-Core/Terrain-2D.md`.
- Level metadata (id, order, goals) lives in Data Assets such as the `LevelData` and `LevelCatalog` templates.
- Check level joints for gaps, intersections and z-fighting in screenshots.

## Related skills

`game-procedural-generation`, `game-environment-art`, `game-scene-architecture`, `game-design`, `game-narrative`, `game-ai`.
