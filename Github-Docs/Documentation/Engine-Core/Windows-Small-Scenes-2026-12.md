# Small Windows scenes and C# transforms

After the [3D draw list change](Windows-3D-Comparison-2026-12.md), the Windows suite still showed a gap for 1,000 C# scripts and close results for 1,000 cubes. The [original sprite benchmark](Funke-vs-Godot-2026-12.md) also favored Godot at 1,000 sprites. These comparisons use new runs of all three players.

## Frame times

Each time is the median of the per-launch mean frame intervals in milliseconds. Lower is better. The last columns count rounds where the updated Funke player was faster than the preceding build and Godot respectively.

| Workload | Funke before | Funke after | Godot 4.8 | Change | Faster vs before | Faster vs Godot |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,000 C# scripts | 0.640 | 0.514 | 0.477 | −19.8% | 10/12 | 4/12 |
| 10,000 C# scripts | 3.514 | 2.724 | 3.784 | −22.5% | 10/12 | 11/12 |
| 1,000 cubes | 0.226 | 0.227 | 0.234 | +0.2% | 4/6 | 4/6 |
| 1,000 sprites | 0.210 | 0.216 | 0.233 | +3.0% | 3/6 | 4/6 |

| Workload | Funke p99 before | Funke p99 after | Godot p99 | Relative MAD of run means, before / after / Godot |
| --- | ---: | ---: | ---: | ---: |
| 1,000 C# scripts | 1.083 | 0.875 | 0.791 | 1.9% / 8.3% / 13.7% |
| 10,000 C# scripts | 5.367 | 4.119 | 6.445 | 7.1% / 10.8% / 26.3% |
| 1,000 cubes | 0.279 | 0.268 | 0.314 | 4.0% / 4.4% / 5.1% |
| 1,000 sprites | 0.315 | 0.314 | 0.349 | 1.6% / 4.2% / 13.3% |

The C# figures pool both six-round series. At 1,000 scripts, the median time inside Funke’s `Scripts` scope fell from 0.363 to 0.203 ms. It improved in all 12 rounds. Godot retained a 0.037 ms lead on overall frame time. At 10,000 scripts the same scope fell from 2.818 to 2.011 ms and improved in 11 rounds. Peak working set stayed within 0.3 MiB of the baseline in both workloads.

The two graphics controls have no C# scene scripts. Neither showed a consistent gain against the old Funke build. Both had lower frame times than Godot in four out of six rounds. Small differences in these scenes fall within the observed variation. The median absolute deviation (MAD) is relative to each player’s median run mean. The p99 columns show the median of the runs’ 99th percentiles.

## Transform access

Each mover reads and writes its world position once per update. Previously, each property access asked the engine whether the transform existed and then resolved it again to get or set the value. The position binding now returns success from the same lookup. A failed operation still uses the component validation path to distinguish a removed component from a dead entity. The public C# property and the world-to-local conversion are unchanged.

The native and managed binding tables use interop version 91 because both position functions now return an integer status. Deploy the engine and ScriptCore together. The managed tests count calls, cover both error messages and exercise the camera and spawn helpers. The native tests check missing transforms, a replacement entity, and world positions after a parent moves.

## Graphics experiment

A separate candidate skipped identical 2D view matrices and repeated frame, environment and empty light-volume writes for cached 3D views. Its baseline already includes the script change.

| Workload | Funke before | Candidate | Godot | Candidate vs before | Faster rounds vs before |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 sprites | 0.230 | 0.230 | 0.216 | −0.2% | 3/6 |
| 1,000 cubes | 0.239 | 0.242 | 0.249 | +1.3% | 3/6 |

I removed the upload changes. The small differences were within run-to-run variation. The two Funke sprite times round to the same number at three decimal places. During initial profiling, acquiring a surface took 0.180 ms on sprites and 0.103 ms on cubes. In the upload experiment both medians were about 0.004 ms. Presentation costs varied even at the same resolution and settings. The comparison keeps immediate presentation and includes all waits.

## Measurement conditions

The tests ran on Windows 11 build 26300 with a Ryzen 9 7900X and Radeon RX 7800 XT, using Release players at 1280 × 720, D3D12, VSync off and no frame cap. Godot 4.8 used Forward+. Each six-round block covers every launch order. Each process runs 40 warmup intervals followed by 180 measured intervals. The runner compares scene inputs and C# sources, checks the ScriptCore linked to each fixture against its frozen player, and records the hashes. The managed builds use the same source with the matching interop version. The first and last Funke images were byte-identical within each comparison.

The four comparisons contain 144 launches and 25,920 measured intervals. The first script series and the upload experiment started each player after a 450 ms CPU sample below 45%. The second script series and the final graphics controls used 35%. Other work sometimes resumed after launch. The tables include every validated run. At 1,000 scripts the two series saved 19.5% and 19.2%. At 10,000 they saved 18.3% and 29.1%. The results apply to this Windows setup. Web and mobile were outside this retest.

Use the [three-player runner](../../../scripts/benchmarks/performance/cross-engine/README.md#compare-a-change-against-both-the-previous-player-and-godot) to repeat the comparison. The script runs use `--baseline-scenes` with the old managed fixture. The graphics runs use the same scene directory for both players. The CSV labels are `baseline` for the preceding player, `funke` for the candidate and `godot` for the reference. In the upload experiment the candidate is the discarded build.

## Evidence

| Comparison | Settings | Statistics | Runs | Intervals |
| --- | --- | --- | --- | --- |
| C# series 1 | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-followup/script/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-followup/script/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-followup/script/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-followup/script/intervals.csv) |
| C# series 2 | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-followup/repeat/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-followup/repeat/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-followup/repeat/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-followup/repeat/intervals.csv) |
| Graphics, retained build | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-followup/graphics/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-followup/graphics/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-followup/graphics/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-followup/graphics/intervals.csv) |
| Graphics, discarded uploads | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-followup/uniforms/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-followup/uniforms/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-followup/uniforms/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-followup/uniforms/intervals.csv) |
