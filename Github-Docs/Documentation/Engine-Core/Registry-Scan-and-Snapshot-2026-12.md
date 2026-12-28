# Registry scans and snapshots on Windows

Measured 27 December 2026 for PERF-23 and the registry part of PERF-38. The [paired runs](Evidence/registry-scan-and-snapshot-2026-12.csv) cover Windows x64 Release on a Ryzen 9 7900X with 16 job workers and a Radeon RX 7800 XT using Direct3D 12.

## Recovery

A missing ID can still require an authoritative disk scan. The registry now splits the walk by top-level folder when workers are available. It merges the results at the original iterator positions, including files directly under the root. This keeps the first claimant of a duplicate GUID independent of job completion order. Workers classify files, check existing fingerprints and prepare cold reads. The caller owns registration, collision repair and writes. Linked paths and collisions still go through sequential validation. A project with only one large subtree offers little directory parallelism.

The measurements below used `FNKAR1`. Current editors write `FNKAR2` and reread sidecars when opening an older snapshot, since older editors could accept a numeric prefix as an ID. The Player and Web exporter still accept legacy manifests. Loading ordinary relative paths reuses the normalized UTF-8 root. The writer appends numeric fields and relative paths directly to its output and compares against the existing file before writing. Warm runs left the snapshot timestamp unchanged. The trusted Player manifest remains subject to recovery on a missing reference.

| Registry operation | Before (ms) | After (ms) | Reduction |
| --- | ---: | ---: | ---: |
| First mutable sync with snapshot | 45.25 | 16.72 | 63.1% |
| New missing ID, warm | 37.85 | 13.13 | 65.3% |
| Missing ID immediately after marking dirty | 37.46 | 13.06 | 65.1% |
| First mutable sync without snapshot | 213.89 | 192.73 | 9.9% |
| First sync with snapshot, one logical CPU | 53.47 | 42.40 | 20.7% |
| New missing ID, one logical CPU | 40.32 | 37.77 | 6.3% |

With normal scheduling, 42 of 42 individual warm misses exceeded 16.67 ms before and 4 of 42 after. This is the registry operation alone. For warm misses, enumeration including classification in the final build took 23.08 → 4.57 ms, metadata preparation 1.75 → 0.20 ms, index construction 6.63 → 2.83 ms and snapshot comparison 3.44 → 2.85 ms. On one logical CPU, enumeration rose from 22.85 to 24.80 ms. Faster indexing offset that cost. Without a snapshot, preparing 10,501 cold sidecars still took 167.46 → 167.16 ms with the OS file cache warm.

## Individual changes

Each row compares successive frozen builds in a fresh five-pair series. Compare within rows because the machine load varied between series.

| Series | Change | Operation | Before (ms) | After (ms) | Faster pairs |
| --- | --- | --- | ---: | ---: | ---: |
| benchwalk | base → walk, split the directory walk | Warm miss | 36.18 | 19.36 | 5/5 |
| benchindex | walk → index, classify during enumeration, parallelize stamp checks and move paths into records | Warm miss | 18.94 | 16.10 | 4/5 |
| benchsnap | index → snap, reuse the root and snapshot buffers | First sync with snapshot | 24.99 | 19.04 | 5/5 |
| directcost | snap → direct, use native extensions and reuse validated GUIDs | Warm miss | 14.72 | 12.88 | 5/5 |
| pinnedcost | Same final step on one logical CPU | Warm miss | 39.68 | 37.07 | 5/5 |

## Startup

Timing starts just before process launch and ends at the first completed frame with startup loading complete. The background smoke test does not measure display presentation or input acceptance. The missing case contains 100 different missing texture IDs. The control contains one valid texture. Compare builds within each scenario.

| First scene frame | Before (ms) | After (ms) | Reduction | Faster pairs |
| --- | ---: | ---: | ---: | ---: |
| Player, missing, splash disabled | 368.12 | 327.37 | 11.1% | 7/7 |
| Editor, missing | 462.86 | 413.25 | 10.7% | 7/7 |
| Player, valid, splash disabled | 311.90 | 305.73 | 2.0% | 5/7 |
| Player, missing, splash disabled, one logical CPU | 421.14 | 405.65 | 3.7% | 6/7 |
| Player, valid, splash disabled, one logical CPU | 374.36 | 368.85 | 1.5% | 6/7 |
| Player, missing, default splash | 1519.73 | 1508.64 | 0.7% | 3/5 |

The Player trusted the manifest in about 9 → 4 ms and performed zero walks for the valid case. Missing references triggered one walk at 46.98 → 15.84 ms without splash. The Editor performed two walks at 44.64 → 15.59 and 37.68 → 13.91 ms. With the default splash, the Player recovery walk fell from 45.35 to 16.55 ms, but the first-frame difference was inconsistent. The splash settings in the engine are unchanged.

## Reproduction and limits

- Populate 100 folders with 100 text files each, a separate folder with 500 one-pixel PNGs and a scene folder with one JSON scene. Give all 10,501 assets a separate GUID sidecar. Use the same on-disk fixture across processes. The project has no compiled game scripts.
- Alternate build order each pair. The final comparisons use seven pairs in `normal` and `pinnedfinal` and five in `default`. The pinned process and its workers share logical CPU 4. Player runs at 2560 × 1440 and Editor at 1600 × 900 with `--ci-smoke-test --background`.
- For `registry`, time sync (0), six independent missing IDs (1–6), dirty sync (7) and a dirty miss (8). Take the median of 1–6 per process before taking the median across processes. For `cold`, empty the snapshot before launching. No OS cache flush was attempted. Each process checks asset count, resolution and text asset kinds.
- In the CSV, `cold` counts sidecar reads. `prepare_ms` includes clearing the indexes and warming fingerprints. `reads_ms` includes stamp checks and worker reads. `snapshot_ms` includes serialization, comparison and any write. `snapshot_changed` records a timestamp change over the process. Registry totals include call overhead and cleanup. Application totals sum the measured phases for each walk before the first frame. Zero walk fields indicate a trusted hit. `trusted_ms` is the integer Player log time. Phase medians need not sum to the total median.
- Remaining work includes per-file I/O tracing through the first accepted input, large single-folder projects, spreading cold work over frames and measurements on other operating systems. Regression cases cover flat and nested duplicate GUIDs, a root-level claimant, warm scans, changed metadata and a UTF-8 path with spaces in a trusted snapshot.
