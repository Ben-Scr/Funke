---
name: game-procedural-generation
description: "Generate game worlds deterministically: seed derivation, chunked terrain, object placement, dungeons with guaranteed solvability, terrain meshes and water, and streaming large worlds in and out. Use when building or debugging world generation, chunk seams, placement overlap, unreachable dungeon exits, or chunk loading hitches."
---

# Procedural generation and streaming

## Determinism

- Derive a stable seed per chunk and per feature from the world seed and world coordinates. Never depend on the order in which chunks happen to generate.
- Sample in world space. Use floor-based chunk coordinates so negative positions work.
- Separate passes: terrain, biomes, structures, resources, decoration.
- Version the generation rules, so an old save keeps the world it was created with.
- Test: compare chunk hashes across different generation orders; seams, revisits, negative coordinates, long traversal, extreme coordinates.

A hash baseline of a fixed set of chunks is the cheapest guard against accidental changes to existing worlds.

## Placement

1. Seed by world coordinate and evaluate suitability fields (slope, moisture, distance to water).
2. Enforce spacing, slope limits and exclusion masks.
3. Cluster where it is natural for the thing placed, and leave open areas.
4. A candidate that touches several chunks belongs to exactly one of them by a deterministic rule.

Check: no overlaps, no blocked routes, the same result for any chunk order, density and spacing measured over several seeds.

## Dungeons and interiors

1. Build the connectivity graph before any geometry.
2. Assign entrance, exit, keys and locks on the graph.
3. Embed rooms with collision constraints.
4. Validate the progression graph and repair or reject a seed that fails.

Prove that the exit is reachable with a legal key order. Test dead ends, spawn safety and reproducibility.

## Terrain and water

1. Fix the coordinate scale, the height fields and the erosion policy.
2. Sample shared borders identically on both sides.
3. Generate normals and LOD transitions without cracks.
4. Constrain water and collision to the terrain.

Check border heights and normals, LOD seams, collision, water intersections and the mesh budget.

## Streaming

1. Define chunk coordinates, load and unload distances with hysteresis, and budgets for active chunks, jobs and caches.
2. Generate in the background with bounded queues, nearest first; cancel work for chunks that are no longer needed.
3. Commit results on the thread the engine requires, a bounded amount per frame.
4. Store player edits separately from the reproducible base terrain.

Test boundary crossings, rapid teleport and reload. Measure frame spikes and memory. No lost edits, no duplicate entities.

Noise alone is not level design, and "infinite" worlds still end where coordinate precision does.

## In Funke

- Seeds and noise: `new Random(seed)`, `PerlinNoise2D`. Heavy generation: `IJobParallelFor` (`Github-Docs/Documentation/Engine-Core/Job-System.md`); entities and meshes are created on the main thread.
- Large coordinates: `Github-Docs/Documentation/Engine-Core/Coordinate-Precision.md`. Large-world capabilities: `Engine-Core/Navigation-and-Worlds.md`.
- Tile worlds: `Funke.Tilemap2D` (`SetTile`, `WorldToCell`). 2D terrain: `Engine-Core/Terrain-2D.md`.
- Expose `[DevCommand]`s for seed, teleport and a chunk-hash dump so tests can reach any place and compare runs.

## Related skills

`game-world-design`, `game-async-loading`, `game-scene-architecture`, `game-persistence`, `game-performance`, `game-ai` (navigation over generated terrain).
