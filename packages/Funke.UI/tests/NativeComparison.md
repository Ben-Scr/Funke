# Funke.UI native CPU performance after optimization

The [next comparison](NativeRebuildComparison.md) covers full rebuilds, resizing, theme changes and scrolling across 159 paired cases.

A single rename in a 50,000-entity hierarchy fell from **39.19 to 1.14 ms**. Restoring 20,000 selections with repeated calls fell from **74.30 to 1.78 ms**. A forced rebuild remains the largest measured spike at **14.83 ms median and 20.99 ms p95**. The latter exceeds the entire 16.67 ms budget for a 60 Hz frame.

[Complete comparison CSV](NativeComparison.csv) · [Benchmark source](NativeBenchmark.cpp) · [Original investigation](NativePerformance.md)

## Before and after

Times are milliseconds per operation. The speedup is the ratio of the two medians. These are fresh paired runs using the pre-change working tree and the optimized build. They differ from the earlier investigation because both versions were measured again.

| Operation | Before | After | After p95 | Speedup |
|---|---:|---:|---:|---:|
| Restore 10k selections, repeated Select | 20.788 | 0.888 | 0.958 | 23.4× |
| Restore 20k selections, repeated Select | 74.299 | 1.780 | 2.522 | 41.8× |
| Scan, rename one offscreen entity and display, 10k | 7.118 | 0.239 | 0.244 | 29.8× |
| Same rename, 50k | 39.188 | 1.142 | 1.159 | 34.3× |
| Remember expansion, clear and repopulate, 50k | 36.525 | 14.829 | 20.992 | 2.46× |
| Collapse, display, expand and display, 50k | 0.829 | 0.325 | 0.343 | 2.55× |
| Filter 8,192 entities in chains of 128, tail matches | 4.590 | 0.112 | 0.137 | 41.1× |
| Change last progress bar accent, 30k visible | 18.444 | 0.528 | 0.571 | 34.9× |
| Append or remove one trailing control, 30k | 17.846 | 4.658 | 4.812 | 3.83× |
| Resubmit 30k controls with one new value | 1.944 | 0.532 | 0.567 | 3.66× |
| Change hovered button, 30k | 1.988 | 0.108 | 0.113 | 18.4× |

In the 30k-control stress case, moving an isolated leaf went from 3.248 ms to 0.198 µs. A single pose step went from 3.157 ms to 0.174 µs. Changing one auto-width label went from 3.143 ms to 0.163 µs. Each produced one patch, zero full layouts and zero full paints. These are warm, isolated CPU operations with the same leaf touched repeatedly and default document text measurement. The timing excludes rendering and font shaping.

## What changed

- [Selection and filtering](../src/KitTree.cpp) use indexed membership for additive selection and retain matched ancestors during one traversal. Repeated 20k selection requests fell from 4,003 MB to 0.640 MB of cumulative ordinary allocations. The editor uses `SelectKeys` to notify once. Its new 20k case, including constructing the key vector, measured 2.905 ms. The repeated-call case has no editor callback cost.
- [Hierarchy change detection](../../../Funke-UIEditor/src/HierarchyChanges.hpp) compares identity, order, hierarchy, name and state across scans. [The panel](../../../Funke-UIEditor/src/HierarchyPanel.cpp) refreshes changed rows and can move existing children or add/remove a trailing leaf. The 50k rename fell from 387,538 allocation calls to nine. Two new 50k cases measured 1.304 ms for moving a leaf including a scan, and 2.725 ms for a complete insert/remove cycle including two scans and displays. Those cases and bulk selection have no historical counterpart.
- Replacing the scene, changing entity order, root reparenting and complex structural edits can still rebuild. The tree reuses storage for matching keys until the next flatten or clear. The forced rebuild test includes expansion tracking, key construction and population, and excludes display. Its 50k allocation count fell from 387,502 to 50,000. The full editor also resolves icons and persistent IDs.
- [Document submission and painting](../src/Document.cpp) skip unchanged specifications, reuse compatible draw ranges and update isolated leaves in place. A single accent change now requests zero allocations, down from 30,006. A simple trailing leaf can reuse the existing index and node array but still causes layout and paint. Changes affecting flow, visibility, inherited colors, complex controls or draw counts can fall back to broader work. Hover fades track active widgets.

## Costs that remain

The hierarchy still scans all entities on a poll. At 50k the scan went from 1.083 to 1.123 ms, and a no-match filter from 0.485 to 0.547 ms. The 30k surface still spends about 4.2 ms on a full resize or theme change. The CSV includes all slower results.

The full suite measured 30k list scrolling at 0.735 → 1.050 ms and virtual scrolling at 0.0142 → 0.0177 ms. The individual run medians varied substantially. A follow-up using the original scroll fixture alone, five repetitions per process in old/new/new/old order, measured medians of 0.703 → 0.704 ms and 0.0266 → 0.0278 ms across ten repetitions per build. The larger slowdown did not repeat consistently.

## Verification and reproduction

On 20 December 2026, Windows x64, Ryzen 9 7900X, VS 2022 MSVC 19.44.35228, C++20 with /O2 /MD /DNDEBUG. The [build command and sampling method](NativePerformance.md#reproduction-and-limits) apply to the current source, which also includes the editor hierarchy header. Rebuild native consumers after the TreeView layout change.

- Three processes per build ran sequentially in before/after, after/before, before/after order. The CSV gives the median of the three run medians, the median of the three per-run p95 values, the individual medians, and median operation counts. Each process measured 21 batches after calibration. Fast-case p95 describes batch averages. Blank baseline cells denote the 11 new cases.
- The hierarchy fixture uses real EnTT components and 19-digit synthetic IDs, an eight-way tree and a 420 × 720 viewport. The old executable modeled the previous signature and rebuild sequence. The new one calls the editor's change detector and incremental update helper. The fixture omits the editor shell, icon lookups, actual persistent ID resolution and undo. The document stress case uses 1920 × 1080. All results exclude C#, engine rendering, GPU execution and presentation.
- After optimization the pose test warms the preceding semantics pass separately and uses a longer track so calibration cannot finish the animation. Checks verify live pose movement and accept a local patch where a full repaint used to be required. The native document tests, 407 Kit checks, Release package build and Release UIEditor build passed. The deployed package DLL matched the built DLL.
- The baseline came from the local working tree based on `2872947c`. Document.cpp and KitTree.cpp SHA-256 prefixes changed from `3909F8475F7A` and `11833A77B2FA` to `257276AE759D` and `8B25993FDF4C`. The current benchmark prefix is `8D01934126A0`. Unrelated toolbar and property control edits were present during the final build and are outside the measured workloads.
