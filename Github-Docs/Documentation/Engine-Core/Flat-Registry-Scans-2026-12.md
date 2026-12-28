# Asset registry recovery in one large directory

For PERF-23 and PERF-38, we measured 10,501 assets on Windows x64 Release on 27 December 2026. A single directory held 10,000 of them. The [previous test](Registry-Scan-and-Snapshot-2026-12.md) divided those files across 100 directories. The two layouts offer different amounts of parallel work.

## Registry operations

The [raw timings](Evidence/flat-registry-scans-2026-12.csv) include separate columns for enumeration, metadata checks and reads, index construction and snapshot comparison. Each row in the table compares medians in milliseconds. Spread is the median absolute deviation. The last column counts pairs in which the new build took less time.

| Operation | Baseline | Updated | Spread | Faster pairs |
|---|---:|---:|---:|---:|
| Initial sync without snapshot | 207.54 | 184.44 | 4.76 → 5.21 | 9/9 |
| Initial sync with snapshot | 24.93 | 21.14 | 0.86 → 0.70 | 8/9 |
| New missing ID, warm | 23.60 | 15.96 | 0.63 → 0.54 | 8/9 |
| Missing ID after invalidation | 22.83 | 16.48 | 0.92 → 1.72 | 8/9 |
| Initial sync without snapshot, two logical CPUs | 247.19 | 209.51 | 4.64 → 2.12 | 7/7 |
| Initial sync with snapshot, two logical CPUs | 22.83 | 19.80 | 0.38 → 0.65 | 7/7 |
| New missing ID, warm, two logical CPUs | 20.17 | 14.69 | 0.22 → 0.53 | 7/7 |

The warm recovery operation alone exceeded 16.67 ms in 54 of 54 samples before and 25 of 54 after. With two logical CPUs, those counts were 42 and 7. Host load varied between series, so compare builds within a row. In an earlier nine-pair repeat under heavier load, every scan exceeded 16.67 ms even though the median fell from 35.29 to 23.23 ms. The caller still waits for the entire scan.

## Individual changes

| Series | Change | Operation | Before (ms) | After (ms) | Faster pairs |
|---|---|---|---:|---:|---:|
| benchread | Windows read for small metadata files | First sync without snapshot | 197.89 | 173.58 | 4/5 |
| benchwalk | Reuse a canonical parent and compare adjacent native filenames | Warm recovery | 21.50 | 18.11 | 4/5 |
| benchindex | Keep verified registry maps | Warm recovery | 16.63 | 14.07 | 7/7 |

In the first experiment, reading and parsing the metadata files took 156.99 → 140.67 ms. Snapshot write times also varied. The final Windows reader uses the enumerated size for files under 4 KiB and requests an extra byte to detect growth. Mounted files, larger files and size mismatches use the existing reader. The final comparison measured 164.71 → 149.26 ms in the metadata phase without a snapshot.

The directory walk still handles links and separated sidecars. It took 13.35 → 9.46 ms in the second experiment. For an unchanged mutable catalog, workers check each cached GUID, path and asset kind against both maps. The registry resets file existence timers even when it keeps the maps. A changed entry, missing fingerprint or linked path triggers the usual rebuild. The first recovery after a trusted manifest always rebuilds in traversal order. Keeping the manifest's insertion order caused unnecessary snapshot writes in a trial. All 32 warm Player runs with missing textures and the splash disabled preserved the snapshot timestamp after the correction.

## First accepted input

The first five cases disabled the splash. The Player ran in the background on a Radeon RX 7800 XT with Direct3D 12 at 2560 × 1440. A frame-zero input script pressed K through SDL. The input timer starts just before process launch and ends when the application update reads the key with the scene loaded. The frame timer stops after the first completed game frame. Neither timer measures physical display latency. The scene uses 100 distinct missing texture IDs. The control uses one valid texture. No game scripts were compiled.

| Player case | First input (ms) | Input spread (ms) | First completed frame (ms) | Faster input pairs |
|---|---:|---:|---:|---:|
| No snapshot | 485.70 → 466.88 | 11.22 → 2.98 | 492.12 → 473.49 | 6/9 |
| Warm manifest | 330.13 → 320.98 | 7.77 → 4.84 | 336.65 → 327.35 | 5/9 |
| Valid control, warm manifest | 293.11 → 298.15 | 4.70 → 8.34 | 299.28 → 304.23 | 3/9 |
| No snapshot, two logical CPUs | 546.75 → 517.31 | 11.31 → 14.35 | 553.16 → 523.65 | 5/7 |
| Warm manifest, two logical CPUs | 316.33 → 307.17 | 14.49 → 2.30 | 322.78 → 313.45 | 5/7 |
| Default splash, no snapshot | 1,481.29 → 1,496.33 | 4.40 → 10.57 | 1,481.05 → 1,496.09 | 3/5 |
| Default splash, warm manifest | 1,503.43 → 1,521.52 | 15.22 → 9.96 | 1,503.20 → 1,521.26 | 1/5 |

With the splash, the first eligible input frame follows startup completion. The registry phase without a snapshot fell from 195.22 to 176.22 ms, but input arrived later in the median run. The warm control without a splash also showed no consistent improvement. The control trusted its manifest and never ran the recovery scan.

## Reproduction and data

- Use a Ryzen 9 7900X with 16 job workers. For the limited runs, pin the process and workers to logical CPUs 4 and 6. This simulates contention on a desktop CPU. It leaves physical low-core devices untested.
- Put 10,000 numbered text files in one directory, 500 PNGs in another and the startup scene in a third. Give every asset its own GUID sidecar. Empty the snapshot for each cold run. The OS file cache stays warm.
- Alternate frozen Release builds within each pair. The registry tests check 10,501 indexed assets, the kinds of all 10,000 text files and resolution of an existing GUID. Iteration 0 is the first sync. For warm recovery, take the median of iterations 1–6 with distinct missing IDs in each process, then the median across processes. Iteration 7 forces a sync and iteration 8 tests a missing ID immediately after marking the registry dirty.
- Use `confirmed` and `confirmeddual` for registry totals, `input` and `dualinput` for the Player without a splash, and `splash` for the default splash. These compare `base` with `fixed`. The two Player variants use the same executable and different engine DLLs. The Player's `total_ms` covers the registry walk and related work. A zero means the manifest avoided the scan. The separate `trusted_ms` comes from the manifest log in whole milliseconds.
- The earlier `benchfinal`, `dualfinal` and `repeat` series cover mutable registries before the trusted manifest correction. The temporary timing probes were removed before running the standard tests.
