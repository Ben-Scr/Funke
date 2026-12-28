# Scene preparation and Project panel previews

Measured on 26 December 2026 on Windows x64 Release with a Ryzen 9 7900X, working tree at `de1be363`. The two experiments used separate frozen binaries and alternated process order within each pair. The tables give medians across pairs. All times are milliseconds.

## Threadless scene preparation

On targets without threads, scene preparation resumes at the next load step and checks the same deadline after each file and each reference. Nested prefabs append their references to the queue. The visited set stops cycles. Threaded targets continue to use a worker. Preloading still waits for required assets and Web packs before reporting `Ready`.

[Individual pump times](Evidence/scene-preparation-2026-12.csv) cover seven warm pairs after one discarded pair, pinned to logical CPU 4. A temporary headless harness ran the threadless preparation path in both native binaries. The original implementation used deferred futures. The candidate ran preparation inline with a 2 ms budget and 128 entities per batch. These Windows measurements isolate scheduling with local files. Browser frame times, network waits, C# startup and activation are outside the measurement.

| Workload | Longest pump per run, before → after | Pumps to Ready | Elapsed to Ready without frame pacing |
|---|---:|---:|---:|
| One file, one entity | 0.35 → 0.33 | 2 → 2 | 0.45 → 0.43 |
| 64 files × 32 entities | 18.82 → 2.28 | 2 → 11 | 18.87 → 19.71 |
| 256 sibling prefabs | 51.49 → 2.24 | 9 → 32 | 65.68 → 64.80 |
| 64 nested prefabs | 0.35 → 2.24 | 66 → 9 | 17.64 → 16.37 |

Each process ran these cases in order. The prefab cases used one scene entity and registered local prefab roots with eight child records per file. The harness cleared the prefab root cache, enabled loading diagnostics, called `PreloadSceneAsync` and recorded `Scene.Pump` until completion. It checked monotonic progress, total source entity count and successful completion. The scene tests also cover file replacement across a callback, cycles, malformed nested prefabs, cancellation and deferred activation.

A file parse and its reference walk remain indivisible. The longest observed candidate call was 3.00 ms. Splitting a large group reduces stalls but may delay readiness by many frames in a paced player. A deep chain now uses more of each frame and needs fewer updates. One file with a large payload still needs separate investigation.

## Project preview jobs

[Per-frame samples and render counts](Evidence/project-preview-jobs-2026-12.csv) cover five paired launches of the background editor on a Radeon RX 7800 XT, WebGPU over Direct3D 12, 1600 × 900. A temporary probe requested twelve sprite prefab and twelve triangle OBJ thumbnails every frame. One OBJ referenced the PNG via an MTL file. After 18 warm-up frames the probe changed individual file timestamps, called `ReloadAssets` directly and finished with a manual refresh. Watcher delivery was disabled for this experiment. Each step ran for 18 frames. All 24 runtime texture IDs were nonzero at the end of every step.

| Input | Jobs before → after (prefab + model) | Sum of preview calls over 18 frames | Longest preview call | Synchronous refresh |
|---|---|---:|---:|---:|
| WAV | 12 + 12 → 0 + 0 | 31.75 → 0.26 | 2.74 → 0.02 | 1.29 → 1.26 |
| Prefab | 12 + 12 → 12 + 0 | 31.46 → 16.35 | 2.76 → 1.63 | 1.27 → 1.29 |
| One OBJ | 12 + 12 → 12 + 1 | 32.74 → 18.60 | 2.96 → 2.98 | 1.59 → 1.36 |
| Linked PNG | 12 + 12 → 12 + 1 | 32.65 → 18.06 | 3.16 → 3.11 | 1.66 → 1.77 |
| Markdown | 12 + 12 → 0 + 0 | 32.57 → 0.26 | 2.91 → 0.02 | 1.20 → 1.25 |
| Manual refresh | 12 + 12 → 12 + 12 | 31.67 → 31.81 | 2.89 → 2.89 | 0.47 → 0.43 |

Preview times cover both cache updates and thumbnail requests on the UI thread. The measurements exclude presentation, GPU completion and input handling. The gain comes from fewer frames doing preview work. A frame that renders a changed model still costs about as much as before.

The panel keeps previews for existing audio and Markdown edits unless a library also reloads visual content. After visual edits, mesh revisions identify changed models including external image and buffer dependencies. Prefabs, materials and missing models still refresh conservatively. Metadata, registry changes, newly resolved scene textures and manual refresh retain full invalidation. The same policy applies to the redesign panel. Only the main editor was timed.
