# Project panel search and reload

PERF-33 tracks how long the Project panel takes to react to file changes. The most expensive case in this test was a file notification while a broad search was active. The panel rebuilt the old results before it displayed the new ones. Checking 1,000 paths and reading the associated texture metadata twice interrupted the UI for well over a frame.

## Editor measurements

[All Editor calls and worker timings](Evidence/project-search-refresh-2026-12.csv) were recorded on 27 December 2026 on Windows x64 Release with a Ryzen 9 7900X, 16 engine workers, Radeon RX 7800 XT and Direct3D 12 at 1600 × 900. The Editor ran in the background with VSync. Search completion and next-update times include scheduling. They can move in steps of roughly 7 ms. The times for synchronous calls end before presentation.

Each frozen Editor process made six calls per scenario. The first two remained in the CSV but were excluded from the timings. Each table cell is the median across process medians, in milliseconds. Spread is the median absolute deviation across those processes. The final series (`pairs`) used seven groups of three builds in alternating forward and reverse order. Background load varied, particularly in the first group. All seven groups are included.

Because the first series showed slower periodic checks, a separate `control` run repeated the baseline and final binaries in seven alternating pairs. Timing varied less in that run. Each comparison below goes from `base` to `meta`. The last column measures the interval from requesting the action to the panel update after completion. It includes result verification and UI scheduling.

| Workload | Three-build groups | Two-build repeat ± spread | Until next update in repeat |
| --- | ---:| ---: | ---: |
| Markdown notification during a 1,000-image search | 141.93 → 12.83 | 118.46 ± 0.39 → 12.49 ± 0.03 | 119.92 → 13.89 |
| Search returning 1,000 images | 72.48 → 12.77 | 62.18 ± 0.89 → 12.55 ± 0.04 | 63.28 → 13.91 |
| Search returning one text file | 75.97 → 65.93 | 69.32 ± 0.07 → 62.33 ± 0.07 | 76.51 → 69.54 |
| Markdown notification from another folder, 10,000 tiles open | 24.33 → 0.64 | 22.75 ± 0.91 → 0.53 ± 0.03 | 24.20 → 4.05 |
| Texture notification from another folder, 10,000 tiles open | 23.55 → 0.37 | 21.92 ± 0.63 → 0.29 ± 0.01 | 23.70 → 6.38 |
| Local metadata notification, 10,000 tiles open | 23.09 → 19.59 | 21.86 ± 0.72 → 17.49 ± 0.55 | 23.05 → 18.86 |
| List 10,000 text files | 22.63 → 18.65 | 21.58 ± 0.60 → 17.04 ± 0.22 | 22.66 → 18.76 |
| Manual tree refresh | 27.48 → 28.32 | 25.93 ± 0.15 → 25.78 ± 0.24 | 26.74 → 26.64 |
| Markdown notification in the 21-file control | 0.52 → 0.61 | 0.45 ± 0.02 → 0.45 ± 0.01 | 6.90 → 6.94 |
| Periodic check with 10,000 text tiles | 0.051 → 0.064 | 0.045 ± 0.001 → 0.044 ± 0.000 | 5.83 → 4.64 |
| Periodic check with 1,024 PNG tiles | 1.14 → 1.32 | 1.14 ± 0.03 → 1.14 ± 0.01 | 2.91 → 4.70 |

The repeat did not reproduce the increased cost of the periodic checks themselves. The next update after the PNG check arrived later in the repeat and earlier in the first series (5.39 → 3.17 ms). Actual presentation latency remains unverified. The 10,000-file list and manual refresh still exceed 16.67 ms. For a rare query the worker still spends most of the elapsed time walking directories (65.84 → 58.34 ms in the repeat).

## Individual changes

The initial baseline used three Editor processes. Each diagnostic series compared one change with its predecessor in three alternating pairs, except the additional five-pair worker check. Compare values within each series. The combined table above measures the full change independently.

| Series and builds | Workload | Before → after, ms |
| --- | --- | ---: |
| `benchonce`, `base` → `once` | Restart the search on a notification and publish the completed matches once | 119.19 → 62.60 |
| `benchhits`, `once` → `hits` | Check files and sidecars using a fresh directory listing for the 1,000-image search | 62.07 → 12.84 |
| `benchnames`, `hits` → `names` | Single-match search with one filename conversion per entry and a case-folding table per query | 79.81 → 76.74 |
| `worker`, `hits` → `names` | Repeat single-match search after the noisy first run | 69.39 → 65.69 |
| `benchretain`, `names` → `retain` | Keep the 10,000-tile grid after a Markdown notification from another folder | 23.18 → 0.52 |
| `benchretain`, `names` → `retain` | Same grid with a PNG notification from another folder | 22.43 → 0.31 |
| `benchsorted`, `retain` → `sorted` | Detect strictly ordered listings before sorting 10,000 names | 22.07 → 18.25 |
| `benchmeta`, `sorted` → `meta` | Skip converting non-image metadata paths to UTF-8 on Windows while listing 10,000 names | 17.99 → 16.93 |

The search worker itself took 67.02 ± 1.26 → 61.31 ± 1.17 ms in the repeat. In the 1,000-image search, the file checking phase took 18.46 → 2.83 ms and the tile phase including metadata took 40.05 → 2.67 ms. Search times include the interval from requesting the query to publishing results via the panel update. The listing phase counters cover the last list built in that interval.

## Workload and safeguards

The project used the [folder refresh fixture](Project-Folder-Refresh-2026-12.md) with 1,109 tree nodes, 10,000 files across nested folders, 10,000 text files in a single folder, 1,024 small PNG files, metadata sidecars and a 21-file control. The rare query alternated two names with one result each and included an uppercase query. Broad queries used different casing and matched enough files to reach the existing 1,000-result cap in the PNG folder. A delivered Markdown path triggered another search. The harness called the Editor's reload handler directly. The periodic checks exercised visible previews and the directory timestamp. The watcher, real keyboard input and screen presentation were outside the timed interval.

Windows search results in groups of at least 32 per folder use a fresh listing of up to four entries per hit on average. A missing entry, a symlink or a file beyond that window still takes the individual existence check. Warm metadata reuse requires an exact sidecar path, size and timestamp. The temporary listing lasts for one grid rebuild. Sorting falls back to the original comparator for inversions and equal names.

An open folder is still relisted on direct changes, changes through a directory alias, timestamp changes and lookup errors. New or missing parent folders still trigger a tree scan. Preview invalidation runs independently. Search results can remain visible until the replacement worker finishes. Pending sprite updates are applied when those results are published.

Across 5,544 calls in 84 processes, ordered hashes of tree keys, tile paths and folder flags matched the baseline for each scenario and query. The harness also checked selection outside search, expanded branches, empty folders and hidden entries. Tests cover a cancelled search, invisible subtrees, deleted matches, directory aliases where supported, duplicate filenames in separate folders and a changed sprite sidecar with an unchanged timestamp. The separate Editor redesign shares the implementation. Timings cover the main Editor only.
