# Native Funke.UI rebuilds, resizing and theme changes

The previous optimization pass left full hierarchy rebuilds as the largest spike. With 50,000 entities, the complete benchmark operation including a registry scan, a forced rebuild and a visible-row refresh fell from **34.17 to 8.94 ms**. Its p95 fell from **36.95 to 9.67 ms**. At 60 Hz that median still takes about 54% of a frame before editor-specific work and rendering.

[All 159 paired results](NativeRebuildComparison.csv) · [Native harness](NativeBenchmark.cpp) · [Previous round](NativeComparison.md)

## Measured CPU time

Times are milliseconds per operation. The document cases use 30,000 controls. Both versions ran again on the same logical processor. The baseline includes the [previous round of optimizations](NativeComparison.md), so compare within this table. The earlier unpinned rebuild measurement of 14.83 ms illustrates the variation between sessions.

| Operation | Before | After | Before p95 | After p95 | Speedup |
|---|---:|---:|---:|---:|---:|
| Rebuild 50k entities in the same order | 30.467 | 6.762 | 33.490 | 7.283 | 4.51× |
| Reverse eight branches and rebuild 50k | 30.196 | 6.817 | 32.479 | 7.565 | 4.43× |
| Scan, rebuild 50k and refresh visible rows | 34.169 | 8.943 | 36.947 | 9.672 | 3.82× |
| Scan, rebuild 10k and refresh visible rows | 2.708 | 0.937 | 2.886 | 0.965 | 2.89× |
| Append or remove one trailing control | 5.370 | 0.603 | 5.695 | 0.979 | 8.91× |
| Move a leaf and resize | 5.088 | 0.426 | 5.368 | 0.478 | 11.93× |
| Resize 30k percentage-width progress bars | 5.098 | 0.879 | 5.558 | 1.050 | 5.80× |
| Resize across a clipping boundary, Z-sorted buttons | 5.889 | 4.168 | 6.639 | 4.744 | 1.41× |
| Resize within spare space, fixed buttons | 4.094 | 0.055 | 4.832 | 0.061 | 73.82× |
| Resize within spare space, Z-sorted buttons | 5.958 | 0.047 | 6.692 | 0.058 | 126.25× |
| Change the theme accent on progress bars | 4.994 | 0.163 | 5.343 | 0.220 | 30.66× |
| Change surface, foreground and accent on buttons | 5.611 | 0.153 | 6.059 | 0.202 | 36.66× |
| Change font size on auto-width labels | 3.652 | 1.315 | 4.133 | 1.382 | 2.78× |
| Scroll through 30k nonvirtualized rows | 0.837 | 0.343 | 0.967 | 0.629 | 2.44× |
| Scroll through 30k virtualized rows | 0.014 | 0.015 | 0.014 | 0.016 | 0.90× |

## Where the savings came from

- [TreeView](../src/KitTree.cpp) reuses the previous traversal by key. After a branch moves, a key lookup locates it and sequential reuse resumes for its descendants. Rebuilding restores expansion, resets transient row state and issues one change notification. The [editor](../../../Funke-UIEditor/src/HierarchyPanel.cpp) and benchmark share the [registry traversal](../../../Funke-UIEditor/src/HierarchyChanges.hpp). They pass resolved parents and format decimal IDs into stack storage. The warm 50k rebuild dropped from 50,000 ordinary allocation requests totaling 1.6 MB to zero. The full sync dropped from 50,008 to eight. Cold construction and insertion of new keys still allocate.
- [Document layout](../src/Document.cpp) reuses sibling Z order and skips width-dependent measurement when no root reflows. For simple stacks, a cached extent lets fixed leaves keep their geometry while the viewport still contains them. The 1920 to 1921 progress-bar case measured 0.041 µs after warmup. This only changes root bounds. Moving a leaf on each resize invalidates that cache and costs 0.426 ms. The percentage case alternates 1920 and 2000, updating 30,000 widths and fill commands.
- Shrinking from 1920 to 1440 changes which Z-sorted buttons are visible. Reordering and clipping now reuse storage, eliminating 32 ordinary allocations totaling 732,129 bytes per operation. Visibility changes still require repainting. Scroll stacks skip fully clipped fixed rows while accessibility and scroll-to-item requests can ask for complete bounds.
- Color-only changes skip measurement. Simple stacks patch inherited foreground, accent and surface colors in place. The font case changes 15 to 18 on content-sized labels, remeasures them and updates their draws. Complex layouts, effects, focus overlays and metric changes can still need full layout or paint. A compatible last child can be appended or removed without disturbing earlier draws when storage remains stable.

## Variation and remaining costs

Full rebuilds still visit every entity, and changing visibility still regenerates the visible command list. A 50k unchanged scan took 1.12 ms. A single offscreen rename including detection and display took 1.14 ms. Use incremental updates for isolated edits.

The CSV includes slower cases. Updating all 30k values measured 1.272 → 2.018 ms. In an isolated repeat of the same progress fixture through `doc.patch_all`, 20 medians per build gave 1.388 → 1.275 ms with overlapping ranges of 0.884–2.290 and 0.893–1.593 ms. That slowdown was inconsistent. Reauthoring the same 30k controls measured 1.286 → 1.582 ms in the full suite. Virtual scrolling varied by about 1.5 µs.

## Method and verification

- Windows x64, Ryzen 9 7900X, 20 December 2026, MSVC 19.44.35228, C++20 with /O2 /MD /DNDEBUG. Use the [standalone build command](NativePerformance.md#reproduction-and-limits). The three process pairs ran sequentially in before/after, after/before, before/after order with affinity mask 64. Each case warms up twice and calibrates batches to at least 0.25 ms or 16,384 operations. Each process times 21 batches. Times and p95 are medians of the three per-process medians and nearest-rank p95 values respectively. Fast cases measure batch averages. The CSV includes all six medians and per-operation layout, paint, patch and ordinary C++ allocation counts.
- The eight-way hierarchy uses EnTT components, 19-digit synthetic persistent IDs, fixed icons and a 420 × 720 viewport. The rebuild-only cases exclude display. The complete sync includes scan, model rebuild, visible Kit rows, document submission, layout and CPU draw preparation. It excludes the editor shell, real ID and icon resolution, undo and editor selection callbacks. The document uses default text measurement. All timings exclude C#, interop, engine font shaping, engine draw conversion, GPU execution and presentation.
- Both builds used local sources based on `2872947c`. The control included the concurrent alpha-preview changes in both builds. Unrelated docking and color-picker declarations changed during testing and are outside the measured paths. SHA-256 prefixes for Document.cpp went from `07A68EFE44F5` to `5FD495DFA53B`, KitTree.cpp from `8B25993FDF4C` to `2E53393C18C6`, and the harness from `6593194D0E5D` to `5D72A29644DE`. The harness changes between builds switch from the old rebuild procedure to the shared editor routine.
- Native document tests and 458 Kit checks passed. The existing native benchmark, Release package build and Release UIEditor build also passed. The editor's package DLL matched the built DLL by SHA-256. Rebuild other native consumers because the TreeView class layout changed.
