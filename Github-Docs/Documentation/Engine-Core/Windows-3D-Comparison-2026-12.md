# Windows 3D rendering against Godot

Funke spent most of the CPU time in the large static scenes preparing geometry that had already been submitted in the previous frame. Reusing the draw list cut the end-to-end frame time by **52% for 10,000 cubes** and **58% for the 11,520-mesh city** on the test PC.

## Windows D3D12 results

All times are milliseconds per frame, lower is better. Each figure is the median of six per-run means. The last column counts rounds where the updated Funke player beat its frozen predecessor.

| Workload | Funke before | Funke after | Godot 4.8 | Time saved | Faster rounds |
| --- | ---: | ---: | ---: | ---: | ---: |
| 10,000 cubes | 1.418 | 0.681 | 1.148 | 52.0% | 6/6 |
| 1,000 cubes | 0.439 | 0.361 | 0.352 | 17.8% | 5/6 |
| Static city, 11,520 meshes | 1.560 | 0.659 | 1.498 | 57.7% | 6/6 |
| 1,000 cubes with eight point lights | 0.450 | 0.384 | 0.489 | 14.7% | 5/6 |
| City with moving traffic, 11,520 meshes | 2.062 | 1.271 | 1.898 | 38.4% | 6/6 |

Funke beat Godot in five of six rounds for 10,000 cubes and moving traffic, and in all six for the static city. The smaller workloads are sensitive to presentation waits. At 1,000 cubes, Godot narrowly led on mean frame time and had a lower p99. For point lights, the new Funke mean improved while the p99 increased from 2.300 to 2.580 ms. Godot measured 1.637 ms at p99. Avoid extrapolating these rankings to other drivers or hardware.

| Workload | Funke 3D CPU scope before / after | Funke p99 before / after | Godot p99 |
| --- | ---: | ---: | ---: |
| 10,000 cubes | 1.075 / 0.237 | 3.224 / 2.297 | 2.540 |
| 1,000 cubes | 0.130 / 0.062 | 2.666 / 2.572 | 1.887 |
| Static city | 1.224 / 0.262 | 3.261 / 1.885 | 2.700 |
| Point lights | 0.148 / 0.065 | 2.300 / 2.580 | 1.637 |
| Moving traffic | 1.359 / 0.534 | 3.243 / 2.309 | 3.158 |

The CPU column uses the per-run mean of `Renderer3D.RenderScene`. The tail columns use each run’s 99th percentile. The renderer still draws every frame. In the 10,000-cube scene, the median run mean for `GPU.SurfaceAcquire` rose from 0.072 to 0.171 ms as frame production accelerated. The comparison keeps immediate presentation and the existing queue behavior.

## What changed

The renderer keeps one previous primitive list per GPU state. It records inputs in scene iteration order and uses instance indices independent of batch order. This avoids rebuilding matrices, culling, sorting and comparing every byte of the instance buffer for a stationary view. Each eligible renderer contributes one small record, including culled objects. Storage follows the largest eligible scene seen by that renderer.

On motion the renderer checks the new bounds and updates the model and normal matrices. A visibility change rebuilds the list. The code also checks scene identity and generation, view projection, origin, entity order, geometry, effective lighting and tint. The regular submission path still handles material assets, imported meshes, LODs, skeletal meshes, shadow passes, mirrors, picking, outlines and multiple scenes. Frame uniforms, lighting and resource bindings are refreshed. The benchmark covers built-in opaque geometry, including the two city workloads. Imported production meshes require separate measurements.

## C# sprite scripts

The 2D bindings resolve the scene and entity as before. They now use one component lookup that also checks the entity generation. This removes repeated validity and membership checks on each position read and write. The comparison uses the optimized renderer on both sides and the same managed assemblies. An earlier launch failed the ScriptCore compatibility check after a concurrent rebuild. Both complete series below used matching copies of ScriptCore.

| Scripts | Funke before | Funke after | Godot 4.8 | Time saved | Faster rounds vs old Funke | Faster rounds vs Godot |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,000 | 0.715 | 0.646 | 0.505 | 9.7% | 11/12 | 1/12 |
| 10,000 | 4.089 | 3.786 | 4.528 | 7.4% | 9/12 | 9/12 |

These medians pool the 12 run means from two complete six-round comparisons. The first series saved 7.0% and 8.7%, respectively. The second saved 22.2% and 6.4%. Surface waits inflated the second baseline at 1,000 scripts. The median time in the Funke `Scripts` scope fell from 0.367 to 0.317 ms at 1,000 scripts and from 3.266 to 2.925 ms at 10,000. The script scope improved in 11 and 9 of the 12 rounds, respectively. At 1,000 scripts, Funke p99 improved from 1.473 to 1.372 ms against Godot’s 1.539 ms. At 10,000 scripts, Funke p99 rose from 5.635 to 5.774 ms against Godot’s 7.686 ms.

## Reproduction and limits

The [suite](../../../scripts/benchmarks/performance/cross-engine/README.md#compare-a-change-against-both-the-previous-player-and-godot) runs the old player, the candidate and Godot in all six orders with 40 warmup intervals and 180 measured intervals per launch. The runner checks D3D12, VSync off, uncapped rendering, the adapter, geometry counts and images. Each run is a new process. Timings include presentation waits. The first and last Funke PNGs matched byte for byte across both builds in every case. The five 3D workloads and two C# series account for 162 launches and 29,160 measured intervals.

Measurements ran on 27 December 2026 on Windows 11 build 26300, Ryzen 9 7900X and Radeon RX 7800 XT at 1280 × 720. The players used Release builds of the local Funke working tree and Godot 4.8 stable. The working tree had ongoing edits and shared builds. The binaries and packs were frozen per comparison and identified by SHA-256. A first pass ran during compilation. The tables use the full repeat with a 450 ms host CPU sample below 35% before each launch. Other activity sometimes resumed after launch. The CSV retains all validated runs, including their host CPU averages. Cross-run ranges are in the summary files.

The [original basic scenes](Funke-vs-Godot-2026-12.md) and [extended workloads](Funke-vs-Godot-Workloads-2026-12.md) describe the fixtures and differences between engines. No post-change measurements were taken on Web, mobile or other desktop platforms.

## Evidence

| Workload | Build and settings | Results | Measurements | Frame times |
| --- | --- | --- | --- | --- |
| Cubes | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-optimization/cube/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-optimization/cube/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/cube/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/cube/intervals.csv) |
| City and lighting | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-optimization/city/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-optimization/city/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/city/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/city/intervals.csv) |
| Moving traffic | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-optimization/traffic/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-optimization/traffic/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/traffic/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/traffic/intervals.csv) |
| C# series 1 | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-optimization/cs2/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-optimization/cs2/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/cs2/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/cs2/intervals.csv) |
| C# series 2 | [metadata.json](Evidence/funke-vs-godot-2026-12/windows-optimization/cs3/metadata.json) | [summary.json](Evidence/funke-vs-godot-2026-12/windows-optimization/cs3/summary.json) | [runs.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/cs3/runs.csv) | [intervals.csv](Evidence/funke-vs-godot-2026-12/windows-optimization/cs3/intervals.csv) |
