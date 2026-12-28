# Physics capacity, recovery scans and script asset queries

Measured on 26 December 2026 on a Ryzen 9 7900X, Windows x64 Release, working tree at `de1be363`. The comparisons used separate frozen binaries and alternated their order. Unless otherwise stated, each table reports the median of five process medians in milliseconds. Each process discarded two warm-ups. Changes were measured separately on the affected paths. These are CPU measurements with warm OS caches.

## Jolt capacity

[Individual sync and lookup samples](Evidence/jolt-capacity-2026-12.csv) use two detached scenes sharing one Jolt simulation. The first filled all 65,536 body slots with static boxes. The second tried to add more boxes. Each sample timed a regular sync and then 1,000 calls to `EnsureBody` for pending owners. Each process recorded 11 samples per load with Release logging redirected to a file.

| Pending bodies | Sync before → after | 1,000 lookups before → after |
|---:|---:|---:|
| 1 | 0.0135 → 0.0003 | 0.0184 → 0.0184 |
| 128 | 0.8795 → 0.0027 | 0.0177 → 0.0222 |
| 4,096 | 35.2566 → 0.0896 | 0.0792 → 0.0382 |

When a body creation fails at capacity, the sync defers remaining new bodies and reports the count once per affected world until the shortage clears. Existing bodies still synchronize. Replacing a live body can free a slot during that sync. The next sync also checks for space freed in other scenes. The limit stays at 65,536. The three workloads together produced 59,020 capacity warnings before and three after, including warm-ups and the final recovery step. Logging is part of this result. Measure the case with spare capacity and the Dist player separately.

The opt-in test `Physics3D: shared capacity retries deferred bodies after another scene releases a slot` fills the real pool. It checks deferred lookups, recovery on the next regular sync and replacement of a live collider. Run with `--test-case=*shared capacity* --no-skip=true`.

## Recovery scans

A mutable project warms its metadata cache from the snapshot once per tracked root. Later walks reuse those fingerprints, retain canonicalization for linked or aliased paths and use the enumerated timestamps and sizes. The on-disk walk still detects new files.

[Registry measurements](Evidence/registry-recovery-2026-12.csv) cover a sync followed by one previously unseen missing ID among 10,000 indexed files, with four workers. Seven measurements per process gave 63.24 → 57.79 ms. One of the five pairs was slower. [Scene measurements](Evidence/sliced-scan-cost-2026-12.csv) repeat the [32 missing audio clips scenario](Sliced-Loading-and-Tools-2026-12.md#sliced-recovery) with 10,501 assets, using the same staged deserializer probe on both DLLs.

| Entities per call | Default scheduling, 7 pairs | Both processes pinned to logical CPU 4, 9 pairs |
|---|---:|---:|
| 1 | 70.80 → 65.55 | 61.21 → 51.62 |
| 8 | 67.60 → 82.81 | 60.84 → 51.85 |
| 128 | 103.14 → 85.43 | 62.47 → 53.61 |
| Control, no missing IDs | 0.280 → 0.278 | 0.197 → 0.200 |

The default-scheduling results varied substantially. Across all three missing-ID budgets the pooled medians were 82.58 → 82.72 ms. The fixed-core repeat controls for that variability and shows a consistent improvement across budgets. Both versions performed one scan. This remaining scan can still block a frame.

## Script FindAll

[Individual binding and load samples](Evidence/script-find-all-2026-12.csv) cover 5,000 materials and 5,000 text files with GUID sidecars, 100 files per folder. Queries used a missing prefix, a folder with 100 matches and the whole project. Each native test called the shared C# and Bolt size and copy binding, parsed the JSON with the engine parser and called `Asset_LoadTyped` on each reference. It verified every returned ID against the path-sorted registry results and every load against its expected ID. Material loads validate references and defer decoding. Managed dispatch, managed allocations and actual material rendering are outside this test.

| Material matches | First query after 270 ms before → after | Immediate repeat before → after |
|---:|---:|---:|
| 0, all samples without delay | 2.101 → 0.842 | — |
| 100 | 8.399 → 0.733 | 0.583 → 0.254 |
| 5,000 | 277.978 → 11.377 | 294.326 → 2.553 |

Frame notifications were enabled. For nonempty results even sample numbers follow a 270 ms pause, exceeding the normal 250 ms path validity interval. Odd numbers repeat immediately. At 5,000 matches the previous load loop itself often exceeded that interval. Individual parallel file checks also ran past the interval in trial runs and were discarded.

The binding now writes decimal GUID strings directly into JSON. A size query retains one result per thread up to 1 MiB for the next matching copy. Prefix, asset kind, project root, dirty state, registry version and rebuild count guard reuse. A mismatched call discards the pending result. The API still returns the required length and terminates truncated output. The 5,000-hit JSON was 115,001 bytes in both builds.

The first call also checks groups of at least 16 expired paths in the same folder. It visits at most eight directory entries per expired path and only confirms exact regular-file matches. Missing paths, links, virtual files and unmatched entries retain individual resolution. Non-frame tools keep their normal per-load checks. In the 5,000-hit case after a pause, the size call went from 3.17 to 10.12 ms, the copy from 2.76 to 0.024 ms and the typed load loop from 270.58 to 0.56 ms. Phase medians need not sum to the median total.

## Box2D profile

[Windows profiler samples](Evidence/physics-2d-sync-2026-12.csv) use the existing CPU benchmark with the `physics-2d-` prefix and component profiling enabled. Three repeats of 200 measurements after 20 warm-ups moved 0%, 1% or 100% of 2,048 sleeping boxes between two heights. Median total costs were 0.0477, 0.0538 and 0.7063 ms. In the third full-movement repeat, the body transform loop averaged 0.586 ms of 0.667 ms inside sync. This includes the Box2D calls. No change was made to body movement or collision handling. The Apple Silicon profile and the editor group-move scenario remain open.
