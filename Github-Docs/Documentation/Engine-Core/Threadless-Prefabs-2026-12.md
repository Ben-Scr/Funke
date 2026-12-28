# Large prefabs in a threadless scene preload

PERF-27 measures interruptions on the application thread during a preload. On 27 December 2026 we tested a 2 ms budget on a Ryzen 9 7900X running Windows x64. The main effect is a shorter pause. Scheduling one slice per frame increases the time to finish a large prefab.

## Chrome

The [browser samples](Evidence/browser-prefabs-2026-12.csv) cover a focused Wasm benchmark in headless Chrome 159.0.8154.113. Emscripten 5.0.6 compiled both paths into one module at `-O3` without threads. The harness used the engine JSON parser, asset reference traversal and disposal code with the bytes already in memory. It ran one call per animation frame and drew a rectangle on a 500 × 300 canvas. The typical callback spacing was 6.96 ms. Two warm-up pairs preceded 15 measured pairs per case, alternating order.

Each duration in the table is a median in milliseconds. “Longest gap” is the maximum interval between actual animation callback starts per run, including the callback following the last slice. Elapsed time ends when the last call returns. Work sums the individual call durations. The numbers exclude file and network access, the asset registry, C#, GPU uploads, scene activation and the rest of the player.

| Case | Longest call | Longest gap | Work | Calls | Elapsed |
|---|---:|---:|---:|---:|---:|
| Parse 5,000 entities and collect references | 43.150 → 2.225 | 43.355 → 6.995 | 43.150 → 43.630 | 1 → 21 | 43.165 → 140.675 |
| Collect from an already parsed root | 11.030 → 2.090 | 11.145 → 6.980 | 11.030 → 14.420 | 1 → 8 | 11.035 → 47.835 |
| Reject a malformed final delimiter and release the tree | 40.295 → 2.225 | 40.470 → 6.995 | 40.295 → 39.590 | 1 → 20 | 40.310 → 132.635 |

The median absolute deviation of the longest call for the first case was 3.070 → 0.020 ms. In the warm case, the sliced walk took 3.39 ms more work. For the first case the pooled p99 callback interval was 60.46 → 7.01 ms. There were only 15 intervals before the change and 323 after, so the first p99 is the maximum of a small sample. A player frame distribution still needs a longer test. All successful calls produced 55,000 references and the same checksum (975179258) across ordered IDs and the serialized tree. The malformed input failed in both paths.

## Windows scene manager

The [native samples](Evidence/threadless-prefabs-2026-12.csv) include a final series named `pairs` with 17 alternating process pairs after a discarded warm-up. Frozen Release test binaries selected threadless preparation on logical CPU 4. A headless application preloaded each local scene, checked the completion status, verified the scene stayed unpublished and cancelled successful preloads before starting the next one. There were no frame delays, rendering, scripting or asset decodes. File caches were warm. The prefab cache was empty for the first large request and populated for the next one.

The table reports independent medians. Durations are in milliseconds. The pump timer includes destruction at the end of the call. The callback timer starts before requesting the preload. On failure it used to stop before the partial tree was destroyed. With sliced cleanup it includes disposal. Cancellation after a successful preload is outside these measurements.

| Case | Longest call | Calls | Sum of calls | Time to ready or failure callback |
|---|---:|---:|---:|---:|
| Single small prefab | 0.49 → 0.48 | 2 → 2 | 0.50 → 0.48 | 0.56 → 0.53 |
| 256 small prefabs | 3.00 → 3.16 | 20 → 21 | 40.30 → 40.77 | 40.52 → 40.98 |
| 5,000 entities in one prefab | 64.18 → 2.35 | 4 → 33 | 68.01 → 68.35 | 68.07 → 68.53 |
| Same prefab cached | 10.76 → 2.06 | 4 → 9 | 14.47 → 14.59 | 14.50 → 14.64 |
| Malformed prefab | 62.91 → 2.36 | 2 → 30 | 62.91 → 62.40 | 62.88 → 62.54 |
| Malformed scene | 11.13 → 2.32 | 26 → 30 | 61.89 → 62.61 | 52.10 → 62.78 |
| Valid scene with the same entities | 2.32 → 2.32 | 34 → 33 | 68.84 → 66.86 | 69.09 → 67.05 |

The median absolute deviation of the longest call for the large prefab was 1.01 → 0.02 ms. The change for 256 small prefabs was within the observed variation (0.79 → 0.54 ms median absolute deviation). A single file access or nested object can still exceed the budget.

## Isolating each change

The initial five baseline runs and five pairs tagged `parsed` used a sandboxed filesystem. The first incremental prototype repeated a path conversion and file stamp check even for small files. Its 256-prefab callback time rose from 113.29 to 157.63 ms. The retained version reuses the initial key for a parse completed in the same batch and checks for external edits after a yield. The following comparisons used the normal filesystem. System load varied between series, so compare builds within each series.

- In seven alternating groups tagged `walk`, reading and parsing a large prefab in chunks reduced the longest call from 78.23 to 14.61 ms (`base` → `parse`). Walking its references incrementally reduced it to 2.39 ms (`walk`). For an already parsed prefab the walk reduced 12.97 to 2.09 ms.
- In seven alternating pairs tagged `cleanup`, using the cancellation disposal loop for preparation errors reduced the peak for malformed prefabs from 13.21 to 2.53 ms and for malformed scenes from 12.51 to 2.42 ms (`walk` → `dispose`).
- The final `pairs` comparison measures all changes together. The same 55,001 references, 169 distinct IDs and one prepared prefab were observed for each large valid preload. The 256-prefab fixture produced 3,072 references and 424 distinct IDs. Failed requests have no ready counts.

## Fixtures and safeguards

The large JSON prefab has a top-level `Entities` array. Each entity has a name, UUID, 2D transform, sprite texture cycling through 83 IDs and five script objects with a clip cycling through 80 IDs and an icon per slot. The scene control uses the same array under `entities`. A malformed fixture replaces the closing root delimiter. The small prefabs each contain one entity. Only the prefab IDs resolve in the registry.

The threadless path shares the scene reader's 256 KiB loose reads and batches of up to 32 top-level items. It validates prefab format versions separately from scene schemas. Only complete roots enter the existing prefab cache. Reference collection keeps the root alive and finishes before queued dependencies are visited. A cancellation or failed parse can hold up the next request while source data is discarded. The worker path still reads whole prefabs.

Regression tests exercise JSON and binary batches, a late unsupported version, cache hits without a second read, and a replacement file loaded synchronously while the old parse is suspended. The existing asynchronous tests also cover cycles and a failing nested prefab. The next measurement needs a complete Web export with and without C#, including large individual nested objects, cancellation with a queued successor and time to the first interactive frame.
