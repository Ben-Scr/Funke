# Funke.UI native CPU benchmark

This is the original pre-optimization investigation. See the [paired comparison](NativeComparison.md) for updated measurements and remaining costs.

Measured on 20 December 2026 on a Ryzen 9 7900X, Windows x64, MSVC 19.44.35228, optimized C++20. [All 127 cases and five experimental measurements](NativePerformance.csv) include three independent run medians and allocation counts. [NativeBenchmark.cpp](NativeBenchmark.cpp) runs the production cases. No runtime changes are required.

**The largest stalls come from restoring a large selection one key at a time and recreating the entire tree after a small edit.** Both exceeded a 16.67 ms frame on this machine. In the document itself, a single style change or structural edit also exceeded that budget at 30,000 visible controls. These are CPU costs for the measured operations alone.

## Entity hierarchy

The fixture creates EnTT entities with Funke name and hierarchy components, eight children per parent, all expanded. The tree uses a 420 × 720 viewport, 24-unit rows, image handles and decimal 19-digit keys. At 50,000 entities the tree emitted only 235 widgets at the top. Its virtual rows kept display work small even when rebuilding the underlying model was expensive.

Median milliseconds per operation

| Operation | 1,000 entities | 10,000 | 50,000 |
|---|---:|---:|---:|
| Unchanged registry scan and signature | 0.022 | 0.210 | 1.069 |
| Rename one offscreen entity, scan, rebuild, show | 0.561 | 5.854 | 50.142 |
| Remember expansion, clear and repopulate only | 0.541 | 5.251 | 37.470 |
| Rebuild viewport widgets with cached flat rows | 0.023 | 0.023 | 0.024 |
| Edit the same offscreen row directly and refresh | 0.023 | 0.023 | 0.024 |
| Edit one visible row directly and refresh | 0.113 | 0.060 | 0.062 |
| Rename 1% directly, then refresh once | 0.107 | 0.070 | 0.121 |
| Move a leaf between parents and refresh | 0.105 | 0.105 | 0.271 |
| Remove and reinsert a leaf | 0.027 | 0.066 | 0.230 |
| Collapse all, show, expand all, show | 0.118 | 0.206 | 0.849 |
| Reveal alternating first and last entities | 0.137 | 0.146 | 0.347 |

[HierarchyPanel::Sync](../../../Funke-UIEditor/src/HierarchyPanel.cpp#L180) checks a signature on a scene revision or a half-second poll. A changed signature leads to remembering expansion, clearing the nodes and adding them again. The fixture models this sequence with real [TreeView](../src/KitTree.cpp#L28) calls. It omits editor-only checks, UUID lookups, icon resolution, undo, editor callbacks and other panels. Direct edits measure the cost once the changed keys are known. They exclude finding those changes in the scene.

At 50,000 entities the modeled rename requested **387,538 allocations and 26.4 MB** per operation, with zero document layouts and paints because the viewport was unchanged. The scan alone cost 1.07 ms. Full rename medians ranged from 41.18 to 55.38 ms across runs. The separate clear/add test starts with an existing entity order and also omits flattening and display. Its timing cannot be subtracted to isolate a single phase.

**Recommendation** — Track changed entity keys and update rows in a batch. Preserve expansion, selection and scroll state. Use existing move, remove and add operations for small structural edits and retain a full rebuild for scene replacement. Refreshing a label alone needs special care under an active search because `Refresh()` does not invalidate the flattened match list.

### Multi-selection

| Selected entities | Repeated Select, ms | Allocation requests, MB | Move experiment, ms | Built-in Ctrl+A, ms |
|---:|---:|---:|---:|---:|
| 1,000 | 0.450 | 10.1 | 0.197 | 0.023 |
| 2,500 | 1.684 | 62.9 | 0.649 | 0.023 |
| 5,000 | 5.280 | 250.8 | 2.012 | 0.024 |
| 10,000 | 18.453 | 1,001.6 | 6.165 | 0.024 |
| 20,000 | 68.496 | 4,003.2 | 21.433 | 0.025 |

Both [external selection synchronization](../../../Funke-UIEditor/src/HierarchyPanel.cpp#L153) and [selection restoration after a rebuild](../../../Funke-UIEditor/src/HierarchyPanel.cpp#L243) call [TreeView::Select](../src/KitTree.cpp#L163) for each key. Each append copies the selected vector, scans it with `std::find` and may grow the copy again. Doubling selection from 10k to 20k quadrupled cumulative bytes. The 20k p95 was 78.13 ms. These cases clear and restore the same selection, then show once, so the resulting visible selection is unchanged after warm-up.

In a temporary copy of `KitTree.cpp`, replacing only the true branch of `add && MultiSelect ? m_SelectedNodes : ...` with `std::move(m_SelectedNodes)` reduced 20k allocation requests to 2.58 MB. The linear duplicate check still runs per key. The five `probe.move_selection` rows use that isolated build. The production files are unchanged.

[Ctrl+A](../src/KitTree.cpp#L792) takes the flattened vector in one operation. It includes the scene row and selects every expanded row, so it is a control for bulk selection, not an arbitrary-subset restore benchmark. **First optimization to try** — Resolve a list of selected keys once, deduplicate in one pass, retain the primary key and anchor, then publish one selection change. Verify hidden and collapsed selections and callbacks.

### Filtering by depth

At a fixed 8,192 entities, searching for a match at the end of every chain took **0.389 ms at depth 8, 1.221 ms at 32 and 4.621 ms at 128**. [Matches and Flatten](../src/KitTree.cpp#L210) recursively check descendants, then repeat those checks when descending. This produces quadratic work down a chain with only a tail match. Compute subtree matches once per filter or label change in a bottom-up traversal. By comparison, a broad filter on the 50k eight-way tree took 0.522 ms.

## Document and list costs

The dense stress case fits 150 controls per row into 1920 × 1080. Progress bars produce two draws each. Timings include the mutation plus layout, input update and paint retrieval unless labeled otherwise. These figures describe a deliberately dense surface. They should not be read as the cost of 30,000 entities in a virtualized hierarchy.

| Operation | 1k median ms | 10k median ms | 30k median ms | 30k p95 ms |
|---|---:|---:|---:|---:|
| Idle | 0.000046 | 0.000048 | 0.000062 | 0.000064 |
| Patch one progress value | 0.000065 | 0.000065 | 0.000082 | 0.000084 |
| Patch 1% | 0.00019 | 0.00183 | 0.00807 | 0.00854 |
| Patch all | 0.020 | 0.229 | 1.602 | 3.158 |
| Submit all with one value change | 0.043 | 0.438 | 2.253 | 2.999 |
| Rebuild builder and resubmit identical widgets | 0.064 | 0.654 | 3.998 | 4.267 |
| Change first control accent | 0.221 | 4.023 | 18.451 | 23.029 |
| Change last control accent | 0.254 | 5.262 | 21.937 | 22.814 |
| Last accent, submit only | 0.150 | 3.597 | 14.492 | 17.315 |
| Alternate removal and addition of last control | 0.220 | 4.759 | 20.465 | 25.013 |
| Move one leaf | 0.087 | 0.897 | 4.542 | 5.259 |
| Animate one pose | 0.088 | 1.284 | 3.323 | 4.013 |
| Change one fixed-size label | 0.000065 | 0.000066 | 0.000086 | 0.000087 |
| Change one auto-width label | 0.083 | 1.116 | 5.134 | 5.287 |
| Change hovered button | 0.051 | 0.603 | 3.313 | 3.496 |
| Scroll full list by one row | 0.024 | 0.251 | 0.868 | 1.238 |
| Rebuild and scroll virtual list by one row | 0.014 | 0.014 | 0.014 | 0.019 |

- [Submit](../src/Document.cpp#L4436) compares widget specifications in order. Even the value-only path visits the full array. A changed accent falls through to new nodes and a new key index, followed by measurement and repaint. At 30k either accent case requested 30,006 allocations and 29.6 MB. Consider an explicit paint-only style patch and reuse of node/index storage for structural edits.
- [Resolve](../src/Document.cpp#L2664) and [Render](../src/Document.cpp#L3657) revisit the document on geometry changes. One moving leaf, one pose and one auto-width text change each produced one layout and one paint per frame. A hover change produced one paint with zero layouts. A moving pointer missing all 30k buttons cost 0.178 ms. Investigate dirty subtrees and paint ranges before optimizing hit testing.
- Direct value and fixed-label updates patched one draw with zero allocations, layouts or paints. Use these paths for counters and progress. Both scroll cases emitted 91 draws and checked the same hit target. Virtualization reduced 30,002 submitted widgets to 51 including overscan, even with a fresh submission and two layouts per step.

The existing [Benchmark.cpp](Benchmark.cpp) also exercised wrapped cards and path rasterization. Its best-of-five times included 8.19 ms for a fresh 30,002-widget card submission including document destruction, 1.10 ms for layout, and 0.216 ms for a pose step. Its theme-based paint test includes layout. Standalone rasterization took 0.011 ms for a 48 px filled icon, 2.17 ms for a 900-point chart, 3.07 ms for an 800 px radial gradient, and 2.82 ms for a full-HD solid path. These are uncached shape costs, separate from the table medians.

## Reproduction and limits

From a VS 2022 x64 developer PowerShell at the repository root, run

```powershell
New-Item -ItemType Directory -Force bin-int/UIBench | Out-Null
cl.exe /nologo /std:c++20 /EHsc /O2 /MD /DNDEBUG /MP4 /Ipackages/Funke.UI/include /IFunke-Engine/src /IExternal/entt/src packages/Funke.UI/tests/NativeBenchmark.cpp packages/Funke.UI/src/Document.cpp packages/Funke.UI/src/PathShape.cpp packages/Funke.UI/src/KitCore.cpp packages/Funke.UI/src/KitTree.cpp /Fobin-int/UIBench/ /Febin-int/UIBench/native.exe
if ($LASTEXITCODE) { throw 'Benchmark build failed' }
foreach ($run in 1..3) {
    ./bin-int/UIBench/native.exe > "bin-int/UIBench/run$run.csv"
    if ($LASTEXITCODE) { throw 'Benchmark check failed' }
}
```

- Working tree based on `2872947c` with local changes. The runs used a frozen package snapshot. SHA-256 prefixes for Document.cpp, KitTree.cpp, KitCore.cpp and PathShape.cpp were `34B9D703BF89`, `11833A77B2FA`, `3207915760F8` and `88F2D4D64617`.
- The snapshot passed the native Document tests and 392 Kit checks. A later working-tree edit to dropdown sizing and drawing changed Document.cpp to `3909F8475F7A`. Rebuilding with the command above and rerunning all 127 cases confirmed the same leading costs (68.20 ms selection restore, 44.70 ms modeled rename, 19.38 ms last accent). This extra verification run is excluded from the three-run summaries.
- Each case warms up, doubles the batch size until at least 0.25 ms or 16,384 operations, then measures 21 batches with `steady_clock`. Each batch time is divided by its operation count. The CSV summarizes three processes using the median of each column, including the per-run nearest-rank p95. Fast-case p95 describes batch averages. CPU scheduling and allocator state varied across runs. Small differences between cases should not be ranked.
- Layout, paint and patch counters and ordinary C++ `operator new` requests are per operation. Bytes are cumulative requested sizes, not peak memory. Checks stay active in optimized builds. The benchmark includes no C#, interop, engine font shaping, renderer conversion, GPU submission or presentation. Synthetic input advances by 1/60 s per frame. The standalone document uses its default text measurement.
