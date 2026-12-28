# One large entity in a threadless preload

PERF-27 covers pauses during scene and prefab loading. The [previous measurement](Threadless-Prefabs-2026-12.md) spread 25,000 script records across 5,000 entities. Here one entity holds all 25,000. With a 2 ms budget, the longest call for the JSON scene fell from 32.58 to 2.41 ms on Windows. The shorter calls also reduced gaps between animation callbacks in Chrome. Scheduling one call per frame made the browser load take longer.

## What can pause

The JSON and binary readers now keep the open containers between calls. They check the deadline through the caller after up to 2,048 nodes or 32 root entries or top-level array items. The partial member stays outside the published root. JSON still counts nodes, depth, strings and parse work across the whole file.

Reference collection starts after validation, when duplicate keys have their final values. It saves the position in each open container and visits up to 4,096 entries before returning control. On failure or cancellation, cleanup works backwards through the partial tree, removing up to 4,096 children per traversal. A single string, container allocation or replacement of a large duplicate value can still exceed the budget.

## Windows Release

The [native samples](Evidence/nested-scene-data-2026-12.csv) contain 11 alternating runs of four frozen builds per input format after one warm-up per build. Each group ran in forward or reverse order on logical CPU 4 of a Ryzen 9 7900X, Windows x64, on 27 December 2026. A headless test selected threadless preparation, preloaded local files with warm filesystem caches and cancelled successful requests before activation. It checked the result and verified that the scene stayed unpublished. No rendering, C#, asset decoding or frame delays were involved.

Each number below is the median of the longest pump in each run, in milliseconds. Each column includes the preceding changes. The last build also reuses container references in the walk. The malformed cases isolate disposal because the walk never starts.

| Input | Baseline | Resumable reader | Resumable walk | Batched cleanup |
|---|---:|---:|---:|---:|
| JSON scene | 32.583 | 7.625 | 2.504 | 2.407 |
| Binary scene | 14.319 | 7.091 | 2.162 | 2.167 |
| JSON prefab | 33.901 | 8.147 | 2.484 | 2.586 |
| Binary prefab | 15.088 | 7.579 | 2.174 | 2.207 |
| Cached JSON prefab | 6.881 | 6.624 | 2.107 | 2.136 |
| Cached binary prefab | 6.486 | 6.265 | 2.117 | 2.116 |
| Malformed JSON scene | 39.022 | 7.037 | 6.770 | 2.453 |
| Truncated binary scene | 19.720 | 5.218 | 5.643 | 2.426 |
| Malformed JSON prefab | 39.265 | 7.005 | 7.242 | 2.455 |
| Truncated binary prefab | 20.470 | 6.301 | 6.634 | 2.601 |

The median absolute deviation for the JSON scene fell from 0.789 to 0.046 ms and for binary from 0.445 to 0.041 ms. All builds found 50,001 references and 86 distinct IDs in the scene. The prefab request added one ID. Reference counts marked `NA` indicate failure before discovery.

| Case | Calls | Request to ready or failure (ms) |
|---|---:|---:|
| JSON scene | 6 → 22 | 45.33 → 43.05 |
| Binary scene | 6 → 14 | 25.90 → 26.73 |
| JSON prefab | 6 → 22 | 45.57 → 44.37 |
| Binary prefab | 6 → 15 | 26.87 → 28.39 |
| Malformed JSON scene | 4 → 20 | 40.82 → 40.12 |
| Truncated binary scene | 3 → 12 | 21.76 → 22.67 |

The 5,000-entity control peaked at 2.40 → 2.33 ms for JSON and 2.17 → 2.15 ms for binary. The single small prefab and 256 small prefabs used identical JSON files in both series. The 256-file peak varied in opposite directions (2.46 → 2.87 and 3.30 → 2.12 ms). These runs show no consistent gain for that case.

## Chrome

The [browser samples](Evidence/browser-nested-scene-data-2026-12.csv) compare two threadless Wasm builds compiled with Emscripten 5.0.6 at `-O3` on the same machine. Headless Chrome 159.0.8154.113 ran two warm-up pairs and 15 alternating measured pairs. The harness called the engine JSON reader, reference walk and cleanup once per animation frame with the bytes in memory and drew a rectangle on a 500 × 300 canvas.

All timings are independent medians in milliseconds. The gap includes the callback after the last call. Work sums the call durations. Elapsed time ends when the final call returns.

| Case | Longest call | Longest callback gap | Calls | Work | Elapsed |
|---|---:|---:|---:|---:|---:|
| Parse and collect references | 32.615 → 2.340 | 32.695 → 6.995 | 2 → 18 | 41.840 → 36.775 | 41.965 → 119.180 |
| Collect from a cached root | 8.485 → 2.180 | 8.590 → 6.985 | 1 → 6 | 8.485 → 11.050 | 8.495 → 35.420 |
| Reject a malformed final delimiter and clean up | 33.085 → 2.305 | 33.160 → 6.990 | 3 → 16 | 36.375 → 33.615 | 36.545 → 105.890 |

The combined checksum of the serialized tree and 50,001 ordered references was 853629947 in every successful run. Both builds rejected the malformed input. The pooled p99 callback interval for parsing and discovery fell from 54.635 to 7.010 ms. The baseline has only 30 intervals, so its p99 is the maximum. Full player frame times, binary Web loading, C#, GPU uploads, activation and the wait for the next request still need separate measurements.
