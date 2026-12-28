# Sliced scene loading, Add Component and ZIP export

Measured on 26 December 2026 on Windows x64, Ryzen 9 7900X, Release builds from the working tree at `de1be363`. The Editor used Direct3D 12 on a Radeon RX 7800 XT. Each comparison used separate binaries, the same inputs and five rounds with alternating run order. Tables show medians in milliseconds. OS caches stayed warm. These results cover the measured operations on this machine.

## Sliced recovery

[Scene measurements](Evidence/sliced-recovery-2026-12.csv) time the actual `DeserializeSceneBatch` loop through finalization on a staged scene. Each of 32 entities has an AudioSource with a distinct missing clip GUID. The mutable project has 10,501 indexed assets and their metadata files. Each run synchronizes the registry before starting the timer. The 1,000 ms time limit lets the entity count determine when to yield. The control uses one entity per call with all clip IDs zero and is coded as budget zero in the CSV.

| Entities per call | Calls including finalization | Rebuilds before → after | Time before → after |
|---|---:|---:|---:|
| 1 | 33 | 32 → 1 | 1,908.52 → 58.27 |
| 8 | 5 | 4 → 1 | 234.19 → 57.83 |
| 128 | 1 | 1 → 1 | 59.41 → 62.14 |
| Control | 33 | 0 → 0 | 0.19 → 0.20 |

Each staged load remembers the registry version and recovery epoch of its last search. A registry edit, rebuild or explicit sync allows another search. Between calls, other readers can still recover skipped IDs before the watcher reports them. The prefab read scope ends after each call. The first directory walk can still exceed a frame budget. These times exclude JSON parsing, presentation and input handling.

## Add Component

[Menu measurements](Evidence/component-menu-2026-12.csv) cover 20,000 project files before generated metadata, including a scene, a marker, one class per C# file and plain text filler. The background Editor selected a test entity. A temporary probe timed category construction through creation of the first list of rows, ten times per process. It counted C# files passed to the source reader and verified the class count and nonempty rows. Each reopen result is the median of the five per-process medians for opens 2–10. Totals include the first open.

| Scripts | First open before → after | Reopen before → after | Ten opens before → after | C# files opened across ten requests |
|---:|---:|---:|---:|---:|
| 100 | 48.15 → 47.36 | 21.683 → 0.050 | 244.01 → 47.87 | 1,000 → 100 |
| 2,000 | 167.95 → 152.31 | 135.179 → 0.717 | 1,403.57 → 159.15 | 20,000 → 2,000 |

Components and systems share the Inspector's catalog. The initial scan indexes managed names as it merges source declarations with compiled entries. Project switches, script file notifications, asset changes, component registration changes and completed rebuilds invalidate cached results. The watcher uses the existing live watcher for script files and localization tables. A revision remains visible to all panels even if one of them has already refreshed the shared catalog.

A separate watcher run with 100 scripts added, renamed and deleted a class without a completed script rebuild. The catalog revisions were 2, 3, 4, 5 and 5, with 100, 101, 101, 100 and 0 C# files opened. The timed runs also exercised explicit invalidation. The first scan remains synchronous. Click-to-present latency and a complete managed assembly reload still need separate checks.

## ZIP export

[PackageTool measurements](Evidence/package-zip-2026-12.csv) include process startup for both `zip` and `unzip`. CPU is Windows process kernel plus user time for packing. One warm-up per case and variant preceded the five rounds. `zipBase` uses Optimal throughout. `zipFast` uses Fastest for PNG and Ogg. `zipOpt` is the new policy. For PNG and Ogg files of at least 256 KiB, it tries Optimal on 32 KiB around the midpoint. If the sample saves at most 2%, it stores the file directly. All other entries retain Optimal. The sample estimates compressibility and cannot guarantee a size bound.

| Project | Pack before → after | CPU before → after | Archive bytes before → after | Unpack before → after |
|---|---:|---:|---:|---:|
| PNG | 468.99 → 157.52 | 484.38 → 140.63 | 19,565,757 → 19,732,934 | 164.41 → 121.24 |
| Ogg | 345.98 → 105.74 | 343.75 → 109.38 | 13,126,374 → 13,218,518 | 134.89 → 108.04 |
| Scene text | 247.94 → 247.56 | 250.00 → 234.38 | 4,078,709 → 4,078,709 | 128.33 → 128.17 |
| Mixed | 867.74 → 317.59 | 906.25 → 312.50 | 36,770,588 → 37,029,909 | 215.09 → 151.94 |

The mixed archive grew by 0.71%. Fastest took 495.81 ms and grew the same archive by 5.26%. The text-only timing was essentially unchanged.

Each project contains a root `project.json`. PNG inputs were the six largest tracked PNGs under Examples. The Ogg fixture repeated a 120-second Vorbis pink-noise file eight times (seed 42, quality 7). The text fixture used eight JSON scenes with 24,000 named sprites each, random 64-bit IDs and integer positions from 0 to 4,095 (Python seed 42). The mixed case combines these sets. As an earlier synthetic control, 32 files of 1 MiB each took 891.72 ms with random bytes and 149.38 ms with repeated text under Optimal.

Every extraction matched the expected file set and SHA-256 digests. Checks covered excluded build and IDE folders, user and system files, rejection of existing archives and nonempty destinations, mixed-case extensions, empty files, the size threshold and compressible data with a media extension.
