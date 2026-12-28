# Registry recovery and script discovery at startup

On 27 December 2026 a project with 10,000 script headers reached its first completed scene frame in **473 ms in the Editor** and **335 ms in the Player**. The original build took 708 and 378 ms respectively. The biggest saving came from comparing filenames directly in the asset catalog.

## Startup

Windows x64 Release on a Ryzen 9 7900X and Radeon RX 7800 XT, WebGPU over Direct3D 12, Editor at 1600 × 900 and Player at 2560 × 1440. Each result is the median of five launches ± median absolute deviation, in milliseconds. Each round reversed the previous build order. The [raw measurements](Evidence/registry-and-script-startup-2026-12.csv) include controls and intermediate builds.

| Project and process | Original | Final | Change |
| --- | ---: | ---: | ---: |
| 10,000 script headers, Editor | 708.45 ± 38.47 | 473.29 ± 7.32 | −33.2% |
| 10,000 script headers, Player | 378.40 ± 7.30 | 335.33 ± 17.49 | −11.4% |
| 100 missing textures, Editor | 511.84 ± 8.13 | 475.21 ± 6.86 | −7.2% |
| 100 missing textures, Player | 355.40 ± 8.04 | 357.19 ± 4.74 | +0.5% |
| One valid texture, Editor | 453.37 ± 5.69 | 420.02 ± 4.54 | −7.4% |
| One valid texture, Player | 322.75 ± 14.56 | 319.02 ± 15.74 | −1.2% |

Both Player controls stayed within noise. The Editor still performed two walks for the missing textures. Script discovery first asked for the list of scripts. The later scene read had to check for assets added since that query. Sharing the texture prefetch scope did not save a walk and was dropped. The Player used its manifest and performed one recovery walk. Median time inside that walk fell from 51.30 to 45.38 ms.

### Script catalog

`GetAssetsByKind` orders records by filename, breaking ties by full path. The registry stores normalized paths with native separators. Comparing UTF-8 views avoids converting two full paths through the filesystem library for every comparison.

With the registry improvements already applied, the three catalog sorts before the Editor's first frame took **229.57 → 9.73 ms** in total. The Player's one sort took **61.36 → 3.18 ms**. The corresponding whole launches took 717.36 → 473.29 and 390.12 → 335.33 ms. The order checksum over all 10,000 IDs matched on every call in both instrumented builds. The sort timer includes the short loop appending built-in records. The checksum runs outside the sort timer.

## Recovery

These measurements isolated registry work with 10,501 assets and a warm snapshot. Each process synchronized once, requested six distinct missing IDs, explicitly dirtied and synchronized the index, then requested another missing ID immediately after marking it dirty. The repeated recovery result is the median of the six requests per process, then the median across five processes.

| Operation (ms) | Original | Paired sidecars | Reused lookup scan | Final |
| --- | ---: | ---: | ---: | ---: |
| Initial sync | 60.37 | 54.71 | 56.45 | 47.14 |
| Repeated recovery | 48.66 | 41.47 | 41.14 | 39.77 |
| Directory walk within recovery | 27.38 | 24.42 | 23.92 | 23.64 |
| Explicit dirty sync | 45.70 | 41.78 | 38.17 | 41.32 |
| Missing ID immediately after invalidation | 89.93 | 83.25 | 37.21 | 37.60 |

- Directory enumeration attaches a matching adjacent `.meta` fingerprint directly to its asset. Other file orders use a lookup table. GUID ownership and collision repair still follow directory traversal order.
- A missing path or kind lookup can reuse the full scan it just performed. A trusted manifest alone does not count as a walk. Separate reads can still find newly written assets before the file watcher reports them.
- Reserving both index maps before insertion reduces rehashing and keeps snapshot order stable on this build. The snapshot timestamp changed in five of five original registry processes and zero of five final processes. A separate five-pair comparison against the preceding build also showed zero changes instead of five for both the Editor and the registry benchmark. Unordered map iteration order remains implementation-dependent.

With the registry test process pinned to logical CPU 4, repeated recovery took 45.56 → 38.95 ms and the dirty miss took 90.64 → 36.44 ms. A single walk still exceeds a 16.67 ms frame budget. The launch tests used normal scheduling.

## Reproducing the measurements

Each generated project contained one JSON startup scene, 500 PNGs and 100 directories of 100 additional files each. The script case used empty `.hpp` headers with 2,500 distinct filenames repeated across directories. It measures discovery and ordering, without compiling game code. The other project used text files. The scene had one valid sprite or 100 sprites with distinct missing texture IDs. Both projects used Funke.2D with the splash disabled. Each background process ran the smoke test with its project path. Timings begin immediately before process creation and end after the first frame with startup complete. The subsequent smoke-test reload is excluded. Input response, actual display presentation, cold metadata reads and other operating systems require separate measurements.

The CSV uses `stages` and `pinned` for registry tests, `scripts` for the header project and `launch` for the text-file controls. Builds are cumulative. `base` is the original, `sidecar` adds fingerprint pairing, `lookup` also reuses scans, `catalog` adds map reservations and the catalog timer, and `sorted` includes the filename comparison. The registry tests skip the separate `catalog` build because they do not sort a catalog.

Each row describes a walk, with a zero-file placeholder for a trusted launch without a walk. For a multi-walk lookup the whole lookup time repeats on both rows. Count it once. For launches, `total_ms` is the sum of the measured registry stages on that row. The first frame time and catalog samples repeat for all walks of that process. `snapshot_changed` compares the timestamp before and after the entire process, including smoke-test cleanup. A dash indicates missing instrumentation or no samples. Temporary timers were removed before the final Release tests.
