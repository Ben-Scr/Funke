# Preparing a large scene without threads

PERF-27 concerns the time a scene load can hold the application thread. [The earlier multi-file test](Scene-Preparation-and-Editor-Previews-2026-12.md#threadless-scene-preparation) could yield at a file boundary. One large scene still needed a single uninterrupted read, parse and reference walk.

## Native loader

[Raw preparation and cancellation calls](Evidence/single-scene-preparation-2026-12.csv) were recorded on 26 December 2026 on a Ryzen 9 7900X running Windows x64 Release. A temporary headless harness selected the threadless preparation path, pinned the process to logical CPU 4 and used a 2 ms budget. Each process preloaded one file at a time, waited for `Ready`, checked the entity and reference counts and cancelled the preload before activation. Each trial used local files with warm filesystem caches. There was no GPU, frame cap, network or C# runtime. IDs were deliberately unregistered to isolate discovery and lookup from asset decoding.

The diagnostic series ran seven frozen builds in alternating forward and reverse order for nine groups after a discarded warm-up. Elapsed times varied, so the table reports a separate [13-pair comparison of the baseline and final builds](Evidence/single-scene-controls-2026-12.csv), also alternating after one discarded warm-up. Each cell gives the median across those pairs. The longest call is the per-run maximum, including cleanup at the end of the call. Ready time runs from the preload request to its callback, including intervening headless updates. All durations are in milliseconds. Busy elapsed time can vary with other system activity. At one pump per frame, the call count also matters.

| Entities and encoding | Longest call before → final | Calls to ready | Elapsed to ready | Longest cancellation call | Cancellation calls |
|---|---:|---:|---:|---:|---:|
| 1 JSON | 0.47 → 0.43 | 2 → 2 | 0.53 → 0.50 | <0.01 → <0.01 | 1 → 1 |
| 1 binary | 0.41 → 0.36 | 2 → 2 | 0.42 → 0.37 | <0.01 → <0.01 | 1 → 1 |
| 1,000 JSON | 3.57 → 2.05 | 4 → 5 | 7.31 → 7.22 | 0.50 → 0.48 | 1 → 1 |
| 1,000 binary | 2.31 → 2.04 | 4 → 5 | 6.07 → 6.15 | 0.48 → 0.46 | 1 → 1 |
| 12,000 JSON | 38.24 → 2.13 | 15 → 23 | 42.48 → 43.10 | 6.23 → 2.04 | 1 → 4 |
| 12,000 binary | 23.07 → 2.12 | 15 → 15 | 27.22 → 27.70 | 6.06 → 2.01 | 1 → 3 |
| 5,000 nested JSON | 59.85 → 2.31 | 59 → 35 | 68.89 → 69.53 | 9.20 → 2.07 | 1 → 5 |
| 5,000 nested binary | 33.36 → 2.16 | 59 → 22 | 42.22 → 42.73 | 7.86 → 2.05 | 1 → 4 |

The goal is shorter interruptions. Total preload time was slightly higher on the four largest fixtures. In particular, the nested binary fixture took 45.56 → 52.69 in the more variable seven-build series and 42.22 → 42.73 in the separate comparison. The longest call improved in both series. For the nested JSON fixture the five cancellation calls took 8.94 combined, compared with 9.20 for a single call before.

## Isolating the changes

The seven-build series measures one step at a time. The final row also includes code cleanup that moved the two cursors into a per-file state object. The timer for reading and parsing includes input and schema validation. The reference walk excludes the subsequent registry lookups. Each stage maximum is calculated independently.

| Change | Metric on 5,000 entities with nested fields | JSON | Binary |
|---|---|---:|---:|
| `base` → `parse` | Longest uninterrupted read and parse | 55.65 → 3.91 | 24.75 → 3.68 |
| `parse` → `refs` | Longest reference walk | 10.39 → 2.06 | 9.20 → 2.06 |
| `refs` → `unique` | Calls to ready | 88 → 35 | 75 → 22 |
| `unique` → `release` | Longest call during cancellation | 9.41 → 2.05 | 7.82 → 2.08 |
| `release` → `chunk` | Longest preload call after splitting loose reads at 256 KiB | 3.48 → 2.39 | 3.74 → 2.20 |
| `chunk` → `final` | One-entity control, time to ready with a shared file stamp | 0.72 → 0.49 | 0.48 → 0.38 |

The nested fixture contains 55,001 references but only 169 distinct IDs. The 1,024 limit now counts new lookups. The clock is checked for every ID. Cancellation releases root arrays in batches before staging. This delays completion of a cancelled request and can delay the next queued request. A ready preload can take several updates to discard. The scene remains unpublished throughout.

## WebAssembly parsing

[Individual timings](Evidence/wasm-scene-parsing-2026-12.csv) compare the whole-root and incremental readers in the same Wasm module compiled with Emscripten 5.0.6 at `-O3` and run under Node 26.14.0. Both modes use the final parser primitives. The harness read the bytes first and checked the clock after each batch, immediately resuming after each 2 ms interval. Logging was suppressed. The first complete output per fixture was serialized and its checksum compared across processes. Results are medians of seven alternating process pairs on logical CPU 4, with two warm-ups and three timed iterations per fixture in each process.

| Workload | Whole parse | Longest incremental interval | Incremental total | Intervals |
|---|---:|---:|---:|---:|
| 12,000 JSON | 15.17 | 2.04 | 14.89 | 8 |
| 12,000 binary | 6.49 | 2.01 | 6.64 | 4 |
| 5,000 nested JSON | 22.02 | 2.12 | 21.64 | 11 |
| 5,000 nested binary | 9.28 | 2.04 | 9.40 | 5 |

The Wasm comparison excludes scene validation, reference discovery, file reads, disposal, browser frames and rendering. The complete loader was timed separately on Windows. The 2D Development and 3D Release Web checks compile the affected translation units. Frame p99 and the time to an interactive scene in a browser with and without C# still need measurement.

## Fixtures and limits

The `one`, `medium` and `large` fixtures contain 1, 1,000 and 12,000 entities. Each has a name, decimal UUID, 2D transform and sprite data with a texture ID cycling through 83 values. The `rich` fixture has 5,000 such entities with five nested script field objects each, including a clip cycling through 80 IDs and an icon selected by slot. A mesh reference follows the array. The binary fixtures use the engine's binary writer on the same JSON trees.

Both parsers resume between root members and elements of top-level arrays, with up to 32 entries per batch. JSON retains one set of parse limits across calls. Reference discovery waits for schema validation so a duplicate key cannot schedule work for a discarded value. A loose file is checked for changes after its final chunk. The parser sees one stable input buffer. Threaded preparation retains its worker.

A single nested value, a mounted bundle read, root validation, malformed input cleanup, prefab preparation and rollback of a staged scene can still exceed the budget. The preload retains the complete tree until activation or disposal. Chunking reduces stalls without reducing peak tree size. Tests compare output with the whole reader and exercise a BOM, duplicate keys, members after the array, invalid systems, excessive nesting, broken delimiters, truncated or trailing data, edits during reads and a fresh restart.
