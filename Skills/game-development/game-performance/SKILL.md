---
name: game-performance
description: "Profile and optimize a game's CPU, GPU, memory and loading performance, and stress-test scale and long sessions. Use when frame rate drops, hitches or memory growth appear, before optimizing anything, or when verifying that a game holds its frame budget at maximum load."
---

# Performance

No speedup is claimed from reading code. Measure before, change one thing, measure again under identical conditions.

## Method

1. Fix the target hardware, resolution, quality settings and frame budget (16.67 ms at 60 FPS). Build a repeatable scene and workload.
2. Measure CPU and GPU frame time as p50, p95 and p99, allocations, memory, draw calls, and loading and streaming stalls.
3. Find the dominant bottleneck first. Candidates: batching, culling, spatial indexing, pooling, data layout, LOD, texture budgets, asynchronous streaming.
4. Parallelize only independent work, with explicit ownership and bounded queues. Engine and GPU thread rules stay intact (`game-async-loading`).
5. For large worlds, bound active chunks, jobs and caches; nearest work first; cancel work that is no longer needed.
6. Rerun the same benchmark. Check gameplay, visuals, memory and stability for regressions. Report trade-offs.

Avoid unbounded caches, threading everything, and quality reductions nobody agreed to.

## Measuring on a busy machine

When other programs compete for the CPU or GPU, wall-clock frame rate and screenshots prove little. Prefer counts of work done (draw calls, entities processed, allocations), thread CPU time, best of N runs, and alternating A and B runs so drift affects both.

## Stress tests

1. Define the load ramp and the limits to reach: entity counts, streaming distance, save size, number of scene transitions, session length.
2. Sample memory and frame time throughout and stop safely at a resource limit.
3. Report peak and steady-state usage, errors and recovery. Growth without bound is a defect.
4. Say which limits were measured and which are projected.

## Done when

- Before and after numbers are comparable (same scene, settings, hardware) and include percentiles, not only an average.
- Memory is bounded over a long run.
- Gameplay and visuals are unchanged, or the change was agreed.

## In Funke

- **Making something faster: follow `funke-optimize`.** It sets which costs are worth fixing, how to compare old and new builds, and the before/after table for the final answer. This skill adds what matters for games: budgets, stress tests and the levers below.
- In the editor: the Profiler panel and the statistics overlay (`Github-Docs/Documentation/Engine-Core/Debug-Statistics.md`). Engine-side instrumentation and Tracy: `funke-add-profiler`.
- Repeatable runs: `funke run --fixed-step=60 --quit-at=…` with an input script; log counters from a `[DevCommand]` probe. Notes for this machine: `funke-make-a-game` → `references/testing.md` → Performance.
- Scripts: keep hot loops free of allocations, use `SceneSystem` queries over per-entity `OnUpdate` for large counts, and `IJobParallelFor` for heavy work (`Engine-Core/Job-System.md`, `Multithreading-Settings.md`). Warm up before timing C# so tiered compilation has finished.
- Rendering levers: sprite and material batching, `MeshRenderer` Far Mesh LOD, animation Culling Mode and Distance Rate, shadow quality and distance, render scale (`Engine-Core/Graphics-Settings.md`, `3D.md`).
- Phones run C# on Mono; measure on the device, not by a factor.

## Related skills

`game-async-loading`, `game-rendering`, `game-procedural-generation`, `game-platforms`, `game-visual-critique` (visual benchmarks), `game-testing`.
