---
name: game-async-loading
description: "Keep the game responsive during expensive work: asynchronous asset and map loading, background jobs, frame-budgeted finalization, loading screens with honest progress, cancellation and stale results. Use when a load, save, download or generation step freezes the game, or when adding a loading screen or progress bar."
---

# Asynchronous loading and background work

Do not block the game thread waiting for disk, network or a worker. Do not add threads for trivial work, and do not promise zero stalls without measuring. An `async` method that does heavy synchronous work before its first `await` still blocks.

## Plan

List the expensive operations, their dependencies, which thread owns each resource, where cancellation is possible, peak memory and the frame budget (60 FPS leaves 16.67 ms for everything). Measure the baseline frame times before changing anything.

## Rules

- **I/O** for files, saves, downloads and network requests is asynchronous. CPU-heavy decompression, parsing, generation, pathfinding and mesh preparation go to a bounded set of workers.
- **Thread-affine work stays on its thread:** scene and entity changes, UI updates and graphics calls. Workers produce immutable results or buffers they own and hand them over through a queue.
- **Budget the main-thread part:** instantiate, upload and finalize in batches across frames. Never drain an unbounded completion queue in one frame. Visible and spawn-critical content first, optional content later.
- **Bound everything:** concurrency, queue length, memory. Apply backpressure. No thread per asset, no busy waiting, no blocking wait inside a job. Batch tiny jobs.
- **Stale results:** tag each request with a generation or session id and reject results that arrive after a map change, restart or shutdown. Cancel cooperatively, release resources, observe task errors. Half-initialized gameplay state is never published.
- **Determinism:** the order in which workers finish does not change the simulation. Commit results at defined points.

## Map loading flow

1. Switch to a responsive loading overlay or scene. Record the destination and the cancellation scope.
2. Discover dependencies, estimate the work, start reads, decoding and generation.
3. Prepare spawn-critical data on workers; upload and instantiate in budgeted batches on the owning thread.
4. Validate the player spawn, collision, required systems and assets. Enable gameplay only then.
5. Stream optional distant content afterwards and unload old content safely. On failure or cancel, return to the menu or the previous state and free the partial load.

## Progress display

- Show a progress bar for long operations the player waits on. Reveal it after a short delay (200 to 300 ms) so fast loads do not flash, but acknowledge the player's action immediately. Background streaming that does not stop play gets no modal bar.
- Count completed work units, or weight stages (a starting point to calibrate: read 20%, decode or generate 35%, upload and instantiate 35%, validate and activate 10%). Bytes read do not represent decoding or upload. With an unknown total, show an indeterminate indicator and a stage name; no invented percentage or time estimate.
- Progress stays below 100% until readiness is confirmed. Smoothing may ease the display but never delays entry once ready.
- Stage text is for players ("Loading terrain"), not log output. Offer cancel only where it is safe, and retry or back on failure. No frozen bar and no endless spinner on error.
- Track, fill and label are separate pieces; clip the fill instead of stretching it (`game-ui-assets`). Respect reduced motion and safe areas.

## Done when

- Tested: cold and warm loads, large maps, slow storage, repeated transitions, cancel in each stage, failure, stale results, rapid requests, shutdown during a load, a low-end device.
- Recorded: frame-time p50, p95, p99 and maximum during loading, load duration, peak memory, queue depth.
- The loading UI keeps animating and accepts its input the whole time, and its progress matches the real stages.
- No duplicate entities, leaks, races or deadlocks. Any stall that remains is reported with cause and duration.

## In Funke

- Scenes: `SceneManager.LoadSceneAsync` returns a `Task<Scene?>`, takes a `CancellationToken` and reports `SceneLoadProgress` with a `SceneLoadPhase` (Queued, ReadingFiles, LoadingAssets, Ready, CreatingEntities, Activating, Completed) and a fraction. That is real progress to drive a bar from. `PreloadSceneAsync` prepares a scene ahead of time. See `Github-Docs/Documentation/Engine-Core/Scenes.md` → Asynchronous loading.
- The engine's asset loader decodes on workers and publishes on the main thread inside a per-frame budget; the budgets are cooperative, so one large callback of your own can still exceed them (`Engine-Core/Cooperative-Loading.md`).
- CPU work: `IJobParallelFor` (`Engine-Core/Job-System.md`). On Web builds jobs currently run sequentially, so measure there separately.
- Timed steps without blocking: coroutines (`RunCoroutine`, `WaitForNextFrame`, `WaitUntil`).
- The `SceneFlow.cs` template covers fade, load and fade back.

## Related skills

`game-scene-architecture`, `game-procedural-generation` (streaming), `game-performance`, `game-persistence`, `game-authentic-ui`, `game-ui-animation`, `game-testing`.
