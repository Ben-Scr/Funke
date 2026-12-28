# Windows script dispatch against Godot

The [previous comparison](Windows-Small-Scenes-2026-12.md) showed a small gap at 1,000 C# sprite scripts. This retest uses the same scene and new Release binaries. The hot path builds a list of enabled entities before calling their scripts. The list preserves callback order even when a script changes the scene.

## Retained change

Funke now resolves the component pools once per update. If no entities are disabled, it copies the cached handles in one operation. Otherwise it filters the handles against the disabled pool. The dispatcher checks the handle generation and fetches the component again before each callback. It never keeps a pointer into the scripts vector across user code. The same rules apply to fixed updates.

Times are milliseconds per frame, lower is better. Each figure is the median of the per-launch means. The wins count rounds where the retained Funke release beat its frozen predecessor or Godot. Controls use the same players without scripts.

| Scene | Intervals per run | Before | After | Godot 4.8 | Change | Wins vs before | Wins vs Godot |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,000 scripts | 180 | 0.793 | 0.759 | 0.445 | −4.3% | 10/12 | 1/12 |
| 10,000 scripts | 180 | 2.431 | 2.279 | 3.041 | −6.3% | 9/12 | 12/12 |
| 1,000 scripts | 1,180 | 0.474 | 0.463 | 0.400 | −2.3% | 4/6 | 0/6 |
| 10,000 scripts | 1,180 | 2.517 | 2.228 | 2.943 | −11.5% | 5/6 | 5/6 |
| 1,000 cubes | 180 | 0.286 | 0.270 | 0.303 | −5.7% | 4/6 | 5/6 |
| 1,000 sprites | 180 | 0.252 | 0.267 | 0.222 | +5.8% | 3/6 | 0/6 |
| 1,000 cubes | 1,180 | 0.271 | 0.275 | 0.300 | +1.6% | 2/6 | 5/6 |
| 1,000 sprites | 1,180 | 0.256 | 0.252 | 0.274 | −1.5% | 3/6 | 3/6 |

Godot led at 1,000 scripts in every long round. At 10,000 scripts Funke beat Godot in five of six long rounds and all twelve short rounds. The relative median absolute deviations of the long-run means were 5.4%, 7.8% and 12.5% for the original Funke build, the updated build and Godot at 1,000 scripts, and 1.4%, 4.7% and 13.3% at 10,000. The 2.3% reduction at 1,000 is within that spread. The larger workload showed a consistent gain across both capture lengths.

In the short sprite control the updated player took 5.8% longer and won three of six rounds against the original. The acquisition scope rose from 0.047 to 0.064 ms. Subtracting that scope from each run’s frame mean gave medians of 0.205 ms on both builds. The cube control went the other way. Neither comparison establishes a rendering improvement. The long control runs changed by −1.5% for sprites and +1.6% for cubes. Both Funke p99 values were higher than Godot’s, at 1.380 vs 0.964 ms for sprites and 1.400 vs 0.927 ms for cubes. No renderer changes were retained.

## Where the time went

| Scripts | Measured intervals | Funke list preparation before / after | Funke script time before / after | Funke p99 before / after | Godot p99 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 | 180 | 0.0140 / 0.0007 | 0.186 / 0.158 | 13.934 / 13.907 | 0.860 |
| 10,000 | 180 | 0.1349 / 0.0019 | 1.793 / 1.645 | 3.467 / 3.197 | 5.077 |
| 1,000 | 1,180 | 0.0140 / 0.0007 | 0.156 / 0.138 | 0.835 / 0.889 | 0.948 |
| 10,000 | 1,180 | 0.1354 / 0.0020 | 1.822 / 1.570 | 4.133 / 3.390 | 5.188 |

The script scope includes list preparation. At 1,000 scripts, the new build spent less time in scripts in all six long rounds. The median of the per-run median frame times went from 0.426 to 0.399 ms, with Godot at 0.362 ms. Long-run p99 rose by 0.054 ms. Peak working set on the longer captures was 242 MiB for both Funke builds at 1,000 scripts and 267.5 / 272.0 MiB at 10,000.

At 1,000 scripts, the two Funke builds each recorded 32 waits over 10 ms inside `GPU.SurfaceAcquire` in 2,160 measured frames. In the longer runs they recorded 16 and 17 such waits over 7,080 frames. This accounts for much of the difference in the p99 results. The short and long series ran at different times on a shared machine. Their results are kept separate.

The Windows backend uses Dawn’s D3D12 immediate presentation mode. In this build, Dawn uses two buffers and waits for the selected buffer’s previous GPU work before returning it. The comparison keeps the existing queue and presentation settings. Acquisition is included in the frame times. The profiler measures elapsed time on the host. Nested scopes can overlap.

## Other trials

| Trial | Workload | Before | Trial | Godot | Decision |
| --- | --- | ---: | ---: | ---: | --- |
| Reuse script pools, still check enabled state per entity | 1,000 scripts | 0.742 | 0.502 | 0.409 | Refined |
| Same | 10,000 scripts | 2.476 | 2.427 | 2.590 | Refined |
| Also retain transform pools during callbacks | 1,000 scripts | 0.642 | 0.620 | 0.415 | Discarded |
| Same | 10,000 scripts | 2.610 | 2.505 | 3.781 | Discarded |
| Clear the camera background in the first sprite pass | 1,000 sprites | 0.294 | 0.296 | 0.251 | Discarded |
| Same | 10,000 sprites | 0.675 | 0.548 | 0.908 | Discarded |

The first trial pooled two six-round blocks. Its 1,000-script result included a large change in time waiting for the surface, from 0.301 to 0.054 ms. The script scope itself fell from 0.186 to 0.168 ms. That prompted the bulk-copy refinement. Both discarded trials used the first trial as their baseline. They ran independently for six rounds each.

The transform cache barely changed the 1,000-script scope and won only two of six rounds at 10,000 scripts. Combining the clear and sprite passes lost four of six rounds at 1,000 sprites. At 10,000 sprites the mean looked better, but the per-run median interval changed by only 0.004 ms. Surface waits over 10 ms dropped from 12 to 5. The median run mean after subtracting the measured acquisition time was 0.447 ms before and 0.449 ms after. There was no consistent rendering improvement.

## Method and evidence

Tests ran on 28 December 2026 on Windows 11 build 26300 with a Ryzen 9 7900X and Radeon RX 7800 XT at 1280 × 720. The players used D3D12, VSync off, uncapped presentation, and a 50 Hz fixed simulation step. Godot 4.8 used Forward+. Each launch had 40 warmup intervals. The default 180 measured intervals and the longer 1,180 end at the same pose because the script repeats every 100 ticks. The runner cycles through all six orders of the old Funke player, the candidate and Godot. A host CPU sample below 40% preceded each launch, except for the second preliminary dispatch block which used 30%. Other activity could resume after launch.

Shared builds continued during the comparison. The native players were frozen separately, with the same ScriptCore version 91 and scene assembly for every C# run. The two Funke builds produced byte-identical first and last images for each workload. The scope exports include the image hashes. Only Windows was retested.

The eight comparison blocks contain 324 launches and 130,320 measured intervals. Use the [suite instructions](../../../scripts/benchmarks/performance/cross-engine/README.md#compare-a-change-against-both-the-previous-player-and-godot) to repeat the captures and export the scope timings.

| Trial | Players | Statistics | Runs | Intervals | Funke scopes |
| --- | --- | --- | --- | --- | --- |
| Script dispatch | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/final/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/final/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/final/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/final/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/final/scopes.csv) |
| Long script runs | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/long/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/long/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/long/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/long/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/long/scopes.csv) |
| Graphics controls | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/controls/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/controls/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/controls/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/controls/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/controls/scopes.csv) |
| Long graphics controls | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/graphics/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/graphics/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/graphics/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/graphics/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/graphics/scopes.csv) |
| Preliminary dispatch 1 | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch/scopes.csv) |
| Preliminary dispatch 2 | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch2/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch2/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch2/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch2/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/dispatch2/scopes.csv) |
| Discarded transform cache | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/pools/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/pools/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/pools/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/pools/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/pools/scopes.csv) |
| Discarded sprite pass | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/clear/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/clear/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/clear/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/clear/intervals.csv) | [scopes.csv](Evidence/funke-vs-godot-2026-12/windows-script-dispatch/clear/scopes.csv) |
