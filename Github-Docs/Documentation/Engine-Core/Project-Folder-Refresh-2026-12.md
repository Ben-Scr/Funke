# Refreshing folders in the Project panel

A full refresh of a 1,109-node project tree took **25.85 ms**, down from **145.45 ms**. Rebuilding the grid of 1,024 PNG files with warm metadata took **2.97 ms**, down from **42.67 ms**. The first tree scan and the full refresh still exceed a 16.67 ms frame budget.

## Editor measurements

Windows x64 Release on 27 December 2026, Ryzen 9 7900X, 16 engine workers, Radeon RX 7800 XT, WebGPU over Direct3D 12, 1600 × 900. Five background Editor processes per build ran in alternating order. Values are medians of process medians ± median absolute deviation in milliseconds. Each process issued eight calls per case, discarding the first two for timing. The initial tree scan uses the first sample in each process.

| Work on the UI thread, including waits | Original | Combined | Change |
| --- | ---: | ---: | ---: |
| First tree scan and node creation | 171.947 ± 2.974 | 28.919 ± 0.276 | −83.2% |
| Manual refresh with 102 folder tiles | 145.453 ± 0.329 | 25.846 ± 0.123 | −82.2% |
| Relist 1,024 PNGs | 42.665 ± 0.223 | 2.967 ± 0.089 | −93.0% |
| Deliver a Markdown file change with 10,000 tiles visible in the list | 32.366 ± 0.135 | 22.077 ± 0.294 | −31.8% |
| Relist 10,000 text files | 31.537 ± 0.104 | 22.580 ± 0.462 | −28.4% |
| Relist 21 files | 0.139 ± 0.006 | 0.140 ± 0.000 | +0.7% |

The interval from the beginning of each operation to the next panel update also includes validation, UI work and scheduling. It fell from 146.90 to 27.05 ms for manual refresh, 43.90 to 3.79 ms for PNGs, 33.55 to 23.35 ms for the delivered change and 32.83 to 23.97 ms for the text list. The small control took 6.21 → 6.19 ms. Actual input-to-presentation latency and file watcher delivery were outside the measurement.

## Changes measured separately

Each column in the [measurement file](Evidence/project-folder-refresh-2026-12.csv) uses milliseconds for durations. Builds are cumulative. The initial walk and tree columns repeat the process's first scan on every row.

| Build | Change | Affected operation before → after, ms |
| --- | --- | ---: |
| `base` → `tree` | Form keys from enumerated paths and filter hidden names only for directories during the tree walk | Full refresh 145.45 → 57.29 |
| `tree` → `walk` | List sibling directories concurrently, then merge and sort before touching UI state | Full refresh 57.29 → 26.36 |
| `walk` → `meta` | Validate cached texture metadata against Windows directory entries | PNG grid 42.31 → 3.55 |
| `meta` → `sorted` | Extract each filename and folder flag once before sorting | Text grid 31.71 → 22.58 |

The tree construction phase alone fell from 80.79 to 1.45 ms. The walk, including expansion state capture and path sorting, still took 24.14 ms. In the 10,000-file list, sorting fell from 13.39 to 3.84 ms. Enumeration and preparation for sorting still took 13.00 ms.

## Correctness and scope

The test project used 100 sets of ten subfolders with ten files each, a second folder with 10,000 text files, a third with 1,024 one-pixel PNGs and a small folder with 21 files. Each large test file had a metadata sidecar. The project included empty, hidden and non-ASCII folders. The reload case directly delivered a path from the small folder to `ReloadAssets` while the wide folder was open. The grid virtualizes rendering. Listing cost includes preparing all items, without requiring every thumbnail to be on screen.

All 1,000 calls across 25 processes matched the baseline hash of ordered tree keys, item paths and folder flags. Checks also covered the selected index, an expanded branch and visible and hidden folders. The measurements cover a warm grid, without timing the first metadata parse or comparing rendered thumbnails.

The main and redesign panels share the listing code. Directory links keep the visible name and are excluded from descent. Each worker writes to a separate list. Only the calling thread updates the tree. Windows sidecar entries live for one folder listing. A matching path, write time and size can serve a cached result. A cache miss, a link, a bundle override or a missing entry takes the ordinary read path. Search results and other operating systems use ordinary metadata reads. Explicit registry invalidation still clears cached entries. The redesign and other platforms have no separate performance measurements.
