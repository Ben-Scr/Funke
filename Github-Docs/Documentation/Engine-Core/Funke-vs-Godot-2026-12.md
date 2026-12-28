# Funke and Godot on Windows and Web

On this PC, Funke handled dense static sprite grids and falling 2D bodies faster on Windows. Godot rendered the 10,000-cube scene faster on Windows. The same cube scene favored Funke in Chrome. The Web players used different graphics APIs, and browser pacing hid smaller differences.

These are throughput tests of specific scenes. They do not predict the performance of a complete game.

## Windows release players

Times are milliseconds per frame. Lower is better. Each cell shows Funke / Godot. The mean column is the median of five run means. The percentile columns are medians of the five corresponding run percentiles. Memory is the median peak process working set in MiB, including startup and image capture.

| Scene | Mean | p50 | p95 | p99 | Peak MiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 sprites | 0.261 / 0.233 | 0.200 / 0.172 | 0.302 / 0.374 | 1.845 / 1.945 | 204 / 208 |
| 10,000 sprites | 0.474 / 0.815 | 0.391 / 0.699 | 1.196 / 0.851 | 2.338 / 1.168 | 211 / 236 |
| 40,000 sprites | 0.787 / 4.119 | 0.760 / 4.096 | 0.991 / 5.010 | 1.246 / 6.219 | 298 / 333 |
| 1,000 cubes | 0.383 / 0.533 | 0.283 / 0.264 | 1.225 / 0.535 | 2.026 / 13.489 | 204 / 212 |
| 10,000 cubes | 1.533 / 0.822 | 1.249 / 0.758 | 1.453 / 1.123 | 13.890 / 1.379 | 220 / 261 |
| 1,000 falling bodies | 1.099 / 1.709 | 0.967 / 1.752 | 1.337 / 2.110 | 1.810 / 2.517 | 207 / 218 |
| 10,000 falling bodies | 2.458 / 11.478 | 2.418 / 10.889 | 3.111 / 16.434 | 3.387 / 21.026 | 244 / 358 |

The run means for 1,000 sprites and 1,000 cubes overlapped. At 10,000 sprites, Funke had a lower mean but a higher p99. At 40,000 sprites, the ranges separated clearly at 0.703–0.907 ms for Funke and 3.807–6.108 ms for Godot. With 10,000 falling bodies, Funke stayed below the 60 Hz frame budget in all 900 samples. Godot exceeded it in 83.

**Where to investigate next.** Funke took 1.303–1.568 ms per frame across the five 10,000-cube runs. Godot took 0.797–0.951 ms. In three Funke runs, four frames each took over 10 ms. All 12 spent 10.59–12.52 ms acquiring the next render surface. The [surface trace](Evidence/funke-vs-godot-2026-12/windows/cube-surface.csv) locates the wait. It cannot distinguish GPU back pressure from compositor or driver scheduling. The median frame time also favors Godot, so these spikes only explain part of the gap.

## Web release players

The same PC ran single-threaded exports in headless Chrome 159.0.8154.113. Funke used WebGPU on AMD RDNA 3. Godot used WebGL 2 through ANGLE and D3D11 on the Radeon RX 7800 XT. These numbers include browser scheduling. A 6.95 ms interval corresponds to roughly 144 callbacks per second.

| Scene | Mean ms, Funke / Godot | p99 ms, Funke / Godot | Frames above 16.67 ms out of 900, Funke / Godot |
| --- | ---: | ---: | ---: |
| 1,000 sprites | 6.955 / 6.954 | 7.1 / 7.1 | 0 / 0 |
| 10,000 sprites | 6.954 / 6.954 | 7.1 / 7.1 | 0 / 0 |
| 40,000 sprites | 6.954 / 6.954 | 7.1 / 7.1 | 0 / 0 |
| 1,000 cubes | 6.954 / 6.954 | 7.1 / 7.1 | 0 / 0 |
| 10,000 cubes | 6.954 / 20.716 | 7.1 / 22.2 | 0 / 900 |

Both players reached the browser pacing limit in the first four scenes. Their spare capacity is unknown. At 10,000 cubes Godot took 20.034–20.870 ms across runs. Funke stayed at the pacing limit. This comparison includes each engine’s browser backend. It cannot isolate the effect of WebGPU, WebGL or the renderer itself.

## Test conditions and limits

* The capture ran on 27 December 2026 on Windows 11 build 26300, Ryzen 9 7900X and Radeon RX 7800 XT. Funke 2026.1.0-beta.1 came from a local working tree with outstanding edits. Godot 4.8 stable used the official standard release templates, build 6b1d9928d. The metadata files identify the tested binaries by SHA-256.
* The [suite](../../../scripts/benchmarks/performance/cross-engine/README.md) generated native scenes from one layout per case. Both sides rendered at 1280 × 720 with white objects, black background, no lighting, shadows or post effects. All objects were visible. Every validated foreground pixel matched its expected mask. This checks coverage, not color precision or shader cost.
* Windows used D3D12, windowed, uncapped, VSync off. Funke used its D3D12 backend and Godot used Forward+. Both ran with a fixed 20 ms simulation step. Falling bodies moved without contacts. Their final images showed 110 pixels of displacement for Funke and 108 for Godot, within the four-pixel tolerance for timing and integration. Web excluded physics because the two Web players did not share the fixed simulation clock.
* Each case ran five times per engine in alternating order. Each run discarded 40 warmup intervals and retained 180. The tables use 70 Windows runs and 50 Web runs. An earlier Windows pass with Funke opening behind other windows was excluded. The published Windows pass used normal windows for both players.
* Desktop measurements use Funke’s frame trace and one Godot process callback per frame. Web measurements use animation callbacks with rendering activity. These are elapsed times between frame starts. Both instrumentation and process startup differ. The first-image timestamps in the CSV are unsuitable for ranking load times.
* Only Windows and Chrome on that PC were measured. No Android device was attached. The local Linux environment was WSL without a native GPU device. macOS and iOS hardware were unavailable. The [extended comparison](Funke-vs-Godot-Workloads-2026-12.md) covers C#, collisions, animation, lighting and city scenes. Streaming and editor responsiveness remain unmeasured.

## Raw evidence

| Target | Settings and hashes | Individual runs | Frame intervals | Summary and ranges |
| --- | --- | --- | --- | --- |
| Windows | [JSON](Evidence/funke-vs-godot-2026-12/windows/metadata.json) | [CSV](Evidence/funke-vs-godot-2026-12/windows/runs.csv) | [12,600 intervals](Evidence/funke-vs-godot-2026-12/windows/intervals.csv) | [JSON](Evidence/funke-vs-godot-2026-12/windows/summary.json) |
| Chrome | [JSON](Evidence/funke-vs-godot-2026-12/web/metadata.json) | [CSV](Evidence/funke-vs-godot-2026-12/web/runs.csv) | [9,000 intervals](Evidence/funke-vs-godot-2026-12/web/intervals.csv) | [JSON](Evidence/funke-vs-godot-2026-12/web/summary.json) |
