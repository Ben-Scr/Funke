# Project panel search and folder listings

On 27 December 2026 a single-result search in a 21,000-file project took **72.75 → 34.46 ms** from request to publication in the Project panel. A metadata notification in the open folder took **20.08 → 13.44 ms** for 10,000 tiles. The [individual measurements](Evidence/project-panel-search-and-listings-2026-12.csv) include the intermediate builds and the discarded Windows enumeration experiment.

## Results

Windows x64 Release, Ryzen 9 7900X with 16 job workers, Radeon RX 7800 XT, Direct3D 12 at 1600 × 900. Values in milliseconds are medians of seven process medians with median absolute deviation. The last column gives the interval from requesting the operation to the next panel update after completion. For a search, updates can run while the worker is busy. These timings do not measure screen presentation.

| Operation | Before | After | Next update, before → after |
| --- | ---: | ---: | ---: |
| Single match across the project | 72.754 ± 3.544 | 34.458 ± 0.099 | 79.912 → 40.120 |
| Full project refresh | 29.185 ± 1.064 | 20.069 ± 0.885 | 30.199 → 20.957 |
| Local text asset metadata notification | 20.084 ± 0.429 | 13.441 ± 0.704 | 21.703 → 14.864 |
| Rebuild 10,000 tiles | 20.225 ± 0.805 | 17.609 ± 1.037 | 22.101 → 19.061 |
| Search with 1,000 PNG matches | 12.328 ± 0.486 | 12.581 ± 0.249 | 13.554 → 13.700 |
| Repeat that search on notification | 13.125 ± 0.302 | 12.680 ± 0.220 | 14.664 → 13.912 |
| PNG change outside the open folder | 0.381 ± 0.038 | 0.406 ± 0.034 | 4.632 → 4.396 |
| Poll 1,024 PNG tiles | 1.283 ± 0.158 | 1.280 ± 0.071 | 3.754 → 4.359 |

The first four operations improved in every pair. Initial tree construction took 31.55 → 22.56 ms. For local metadata notifications, 28 of 28 measured calls exceeded 16.67 ms before and four after. For a full tile rebuild the count fell from 28 to 17. All full project refreshes still exceeded that threshold. Broad searches and external PNG notifications varied within the measured scatter. The single-match worker itself took 66.91 → 28.53 ms.

## Changes

Each row compares consecutive frozen builds in a separate three-pair series. Times are medians in milliseconds.

| Series | Change | Workload | Before → after |
| --- | --- | --- | ---: |
| benchbranch | base → branch, scan independent subtrees concurrently for sparse queries | Single match | 62.31 → 29.04 |
| benchdirs | branch → dirs, Windows directory-only enumeration, discarded | Full refresh | 26.01 → 25.84 |
| benchtree | branch → tree, let each top-level branch advance independently | Full refresh | 28.09 → 18.45 |
| benchtiles | tree → tiles, retain an unchanged grid after checking a fresh listing | Local metadata | 18.01 → 14.12 |
| benchnames | tiles → names, reuse UTF-8 labels and construct local disk paths on demand | Local metadata | 13.84 → 11.94 |
| benchnames | Same change | Rebuild 10,000 tiles | 17.26 → 14.71 |

Search starts sequentially. Once it has seen 32 directories with fewer than 32 hits, it can send up to 32 subtrees at a time to the job pool. Each branch reads at most 1,001 matches and checks cancellation during iteration. Temporary branch buffers are released after merging. The search thread merges in traversal order before accepting the next direct match. The extra match distinguishes exactly 1,000 results from a truncated list. Searching without workers stays sequential.

The folder tree still includes empty folders and visible folder links. It does not descend into directory links. A wide folder no longer holds up every deeper level in neighboring branches. Sorting and restoring expansion state stay on the panel thread.

The panel still enumerates and sorts the open folder on a local notification. It skips tile reconstruction only when there are no previews, the folder selection and tile size still match, and all names, paths, folder flags and positions match. Changes to file names, types or membership require a rebuild. A manual refresh or a search always rebuilds. Ordinary files retain the native filename for sorting and reuse the UTF-8 name for display. Searches retain full paths to distinguish matching names across folders.

## Reproduction and limits

Use the [previous Project panel fixture](Project-Search-Refresh-2026-12.md#workload-and-safeguards) with 1,109 tree nodes, 10,000 text assets in a nested tree, 10,000 in one folder, 1,024 PNGs, sidecars and a small control folder. Launch the background Editor, call the reload handler directly and alternate build order by round. Run six calls per scenario, discarding the first two for summary statistics. The CSV retains all six. The combined comparison is `benchfinal`, builds `base` and `final`. Stage timings cover the last listing in each operation. The optimized tile timer includes selection and reset work when tiles are rebuilt.

Across 2,904 calls in 44 processes, ordered hashes of folder keys, tile paths and folder flags matched the original for each scenario and call. The harness also checked item counts, selection outside search, expanded folders, empty folders and hidden entries. Tests compare search order with a serial walk at and above the result limit and cover name, path, type and order changes. The main Editor was timed. The redesign uses the same helpers and its Project panel was compiled separately.

Remaining checks include file watcher delivery, real input and display latency, cancellation during a live search, cold image metadata, other platforms and full refreshes of very large folders.
