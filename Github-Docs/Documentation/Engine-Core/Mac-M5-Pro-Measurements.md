# macOS reference measurements — MacBook Pro, Apple M5 Pro (10 December 2026)

First recorded performance values for Funke on Apple Silicon. They describe this one machine and build; they are not engine budgets and are not comparable with the Windows captures in the other measurement documents.

## Machine and build

| | |
|---|---|
| Device | MacBook Pro, model identifier `Mac17,8`, built-in 3456×2234 Liquid Retina XDR display (120 Hz), two external 1080p/60 Hz displays attached |
| Chip | Apple M5 Pro: 18 CPU cores (6 Super + 12 Performance), 20-core GPU, Metal 4 |
| Memory | 48 GB |
| OS | macOS 27.2.1 (26B131) |
| Power | AC attached, battery 80%, power mode 0 (automatic) |
| Engine | `Funke 2026.1.0-beta.1+dc03119cfae7.dirty.88f68bcda08c (macOS arm64 Release)`, Apple LLVM 21.0.0 (clang-2100.3.34.2), full module profile, profiler compiled in |
| Source | Checkout at `e659a476190570584112751f0ed0d6e6650d26d2`. The version string predates the commit because the binaries were built from the working tree before it was committed; `gmake config=release Funke-Engine-Tests Funke-Runtime` reported them current before measuring |
| Graphics | WebGPU (Dawn) / Metal, adapter `Apple M5 Pro` |
| Binaries (SHA-256) | `libFunke-Engine.dylib` `548fce0e…b8db3939`, `Funke-Engine-Tests` `bbb9c083…c8f1d0ff`, `Funke-Runtime` `23a8b755…c647d8362c`, `Funke-ScriptCore.dll` `7c9015d8…b9f7b784` |

**Conditions.** This is a descriptive capture on a developer machine in normal use, not a controlled baseline: the 1-minute load average was 3.7–5.0 during the runs, other applications were open and another session was editing and building managed projects in the same checkout. No build manifest was captured, so under the [result contract](../Editor/Benchmark-Results.md) these results have status `incomplete`. Each matrix ran once; normal run-to-run variance on this machine has not been measured.

## FunkeBench in the Runtime

[FunkeBench](https://github.com/Ben-Scr/Funke-AssetLibrary/releases/tag/funkebench-1.0.0) ran in a frozen copy of the Release `Funke-Runtime` with scripts built in Release against that copy's `Funke-ScriptCore.dll`. Window 1440×900 points (2880×1800 framebuffer) on the built-in display, VSync off (`Immediate` present mode), no frame limit, 16 workers in the pool, ECB playback `Automatic`. Operations: 2 warmup iterations, 30 samples. Rendering: 1 s warmup, 5 s capture.

### Entity operations

| Operation | Entities | Recording | Mean ms | Median ms | P95 ms | Min / max ms | Entities per second |
|---|---:|---|---:|---:|---:|---:|---:|
| Create | 10,000 | Serial | 1.046 | 1.025 | 1.245 | 0.888 / 1.765 | 9.6 M |
| Create | 10,000 | Jobs | 1.253 | 1.221 | 1.613 | 0.953 / 2.088 | 8.0 M |
| Create | 100,000 | Serial | 8.532 | 8.454 | 9.006 | 8.312 / 9.307 | 11.7 M |
| Create | 100,000 | Jobs | 8.795 | 8.824 | 9.033 | 8.454 / 9.044 | 11.4 M |
| Destroy | 10,000 | Serial | 1.169 | 1.135 | 1.367 | 1.055 / 1.409 | 8.6 M |
| Destroy | 10,000 | Jobs | 1.366 | 1.346 | 1.625 | 1.138 / 1.865 | 7.3 M |
| Destroy | 100,000 | Serial | 11.424 | 11.351 | 12.326 | 10.291 / 12.371 | 8.8 M |
| Destroy | 100,000 | Jobs | 11.225 | 11.025 | 12.522 | 9.716 / 13.281 | 8.9 M |
| Move | 10,000 | Serial | 1.087 | 1.056 | 1.526 | 0.768 / 1.786 | 9.2 M |
| Move | 10,000 | Jobs | 1.302 | 1.389 | 1.872 | 0.581 / 2.094 | 7.7 M |
| Move | 100,000 | Serial | 4.265 | 4.136 | 4.989 | 3.976 / 5.186 | 23.4 M |
| Move | 100,000 | Jobs | 6.246 | 6.205 | 7.051 | 5.210 / 7.462 | 16.0 M |

Create and Destroy are dominated by native playback: for 100,000 entities the mean playback was 8.4–8.6 ms (Create) and 10.5–11.0 ms (Destroy), recording 0.1–0.7 ms. Recording or moving with jobs was not faster than serial in any of these rows; at 100,000 entities Move took 6.2 ms with jobs against 4.3 ms serial.

### Rendering frame intervals

| Workload | Entities | Animated (jobs) | Samples | Mean ms | Median ms | P95 ms | Min / max ms | FPS |
|---|---:|---|---:|---:|---:|---:|---:|---:|
| Render2D | 10,000 | No | 581 | 8.609 | 8.394 | 9.309 | 1.091 / 175.502 | 116.2 |
| Render2D | 100,000 | No | 592 | 8.629 | 8.321 | 9.360 | 6.594 / 162.475 | 115.9 |
| Render2D | 10,000 | Yes | 600 | 8.336 | 8.394 | 9.243 | 5.678 / 11.855 | 120.0 |
| Render2D | 100,000 | Yes | 400 | 12.531 | 12.445 | 13.831 | 11.380 / 14.727 | 79.8 |
| Render3D | 10,000 | No | 581 | 8.607 | 8.372 | 9.417 | 1.150 / 175.552 | 116.2 |
| Render3D | 100,000 | No | 596 | 8.400 | 8.447 | 9.308 | 7.036 / 10.360 | 119.0 |
| Render3D | 10,000 | Yes | 600 | 8.334 | 8.319 | 9.205 | 6.704 / 10.132 | 120.0 |

**These rows are display-limited, not renderer throughput.** Although the surface was configured with `Immediate` presentation, six of the seven workloads settled at a median of 8.3–8.4 ms, which matches a 120 Hz refresh interval on the built-in display, independent of entity count. They only show that these workloads fit into a 120 Hz frame on this machine. The one row above the ceiling is Render 2D with 100,000 animated sprites (12.5 ms mean, about 80 FPS). The 162–176 ms maxima in three static rows are isolated outlier frames (P95 stays at 9.3–9.4 ms); their cause was not investigated. Uncapped renderer cost on macOS needs the frame trace or GPU pass timings described in the [performance runner notes](../../../scripts/benchmarks/performance/README.md); that was not captured here.

## Isolated CPU probes

`PerformanceBenchmarkTests.cpp` (fixture version 4, 121 cases, plus the 20 extended fixture version 5 cases) with 60 samples, 5 warmups and 3 repeats per case. Values are the median of the three repeat medians, the range of those medians, and P95 (nearest rank) over all 180 samples, in **microseconds**. Scopes and validation are described in the [performance runner notes](../../../scripts/benchmarks/performance/README.md). Values near zero are limited by timer resolution (about 0.04 µs steps), not evidence of zero cost. Physics pools: four available workers for Box2D, the normal capped pool for Jolt.

Case name key: jobs `mode-0` serial, `mode-1` one chunk, `mode-2` automatic grain; profiler push `mode-0` disarmed, `mode-1` unlimited, `mode-2` 60 Hz (10,000 `PushSample` calls per measurement); hierarchy `shape-0` flat, `shape-1` eight-child tree, `shape-2` chains; hit test `mode-0` top hit, `mode-1` miss, `mode-2` moved top rectangle; text `mode-0` rebuild, `mode-1` warm cache, `mode-2` changed spacing; profiler snapshot `mode-0` fresh vector, `mode-1` reused buffer.

| Case | Median µs | Repeat medians µs | P95 µs |
|---|---:|---:|---:|
| `transform-flat-100-dirty-0` | 0.00 | 0.00 – 0.00 | 0.04 |
| `transform-flat-100-dirty-1` | 0.04 | 0.04 – 0.04 | 0.08 |
| `transform-flat-100-dirty-100` | 1.83 | 1.52 – 1.94 | 2.00 |
| `transform-flat-1000-dirty-0` | 0.00 | 0.00 – 0.00 | 0.04 |
| `transform-flat-1000-dirty-1` | 0.33 | 0.25 – 0.38 | 0.38 |
| `transform-flat-1000-dirty-100` | 16.42 | 13.25 – 16.73 | 17.29 |
| `transform-flat-10000-dirty-0` | 0.00 | 0.00 – 0.00 | 0.04 |
| `transform-flat-10000-dirty-1` | 1.96 | 1.75 – 2.04 | 2.12 |
| `transform-flat-10000-dirty-100` | 153.19 | 139.19 – 153.27 | 164.29 |
| `hierarchy-2d-shape-0-1000-dirty-0` | 0.00 | 0.00 – 0.00 | 0.04 |
| `hierarchy-2d-shape-0-1000-dirty-1` | 0.25 | 0.21 – 0.25 | 0.25 |
| `hierarchy-2d-shape-0-1000-dirty-100` | 14.90 | 14.83 – 15.79 | 16.12 |
| `hierarchy-2d-shape-0-10000-dirty-0` | 0.00 | 0.00 – 0.00 | 0.04 |
| `hierarchy-2d-shape-0-10000-dirty-1` | 1.54 | 1.46 – 1.67 | 1.75 |
| `hierarchy-2d-shape-0-10000-dirty-100` | 155.08 | 144.06 – 162.06 | 169.67 |
| `hierarchy-2d-shape-1-1000-dirty-0` | 0.04 | 0.04 – 0.04 | 0.04 |
| `hierarchy-2d-shape-1-1000-dirty-1` | 0.50 | 0.50 – 0.50 | 0.54 |
| `hierarchy-2d-shape-1-1000-dirty-100` | 28.08 | 27.10 – 28.44 | 30.00 |
| `hierarchy-2d-shape-1-10000-dirty-0` | 0.02 | 0.00 – 0.04 | 0.04 |
| `hierarchy-2d-shape-1-10000-dirty-1` | 3.98 | 3.88 – 4.29 | 4.42 |
| `hierarchy-2d-shape-1-10000-dirty-100` | 277.75 | 269.98 – 284.19 | 303.21 |
| `hierarchy-2d-shape-2-1000-dirty-0` | 0.04 | 0.00 – 0.04 | 0.04 |
| `hierarchy-2d-shape-2-1000-dirty-1` | 2.04 | 1.92 – 2.75 | 2.88 |
| `hierarchy-2d-shape-2-1000-dirty-100` | 31.88 | 30.42 – 33.00 | 34.58 |
| `hierarchy-2d-shape-2-10000-dirty-0` | 0.00 | 0.00 – 0.04 | 0.04 |
| `hierarchy-2d-shape-2-10000-dirty-1` | 3.67 | 3.58 – 4.00 | 4.62 |
| `hierarchy-2d-shape-2-10000-dirty-100` | 302.50 | 299.88 – 304.60 | 319.96 |
| `hierarchy-3d-shape-0-1000-dirty-0` | 4.90 | 4.62 – 4.94 | 5.04 |
| `hierarchy-3d-shape-0-1000-dirty-1` | 5.04 | 4.83 – 5.04 | 5.12 |
| `hierarchy-3d-shape-0-1000-dirty-100` | 17.54 | 17.12 – 18.29 | 19.25 |
| `hierarchy-3d-shape-0-10000-dirty-0` | 45.96 | 45.88 – 45.96 | 48.96 |
| `hierarchy-3d-shape-0-10000-dirty-1` | 51.46 | 48.92 – 51.79 | 55.83 |
| `hierarchy-3d-shape-0-10000-dirty-100` | 179.62 | 170.88 – 182.38 | 189.08 |
| `hierarchy-3d-shape-1-1000-dirty-0` | 5.75 | 5.33 – 5.79 | 5.83 |
| `hierarchy-3d-shape-1-1000-dirty-1` | 5.92 | 5.54 – 5.96 | 6.00 |
| `hierarchy-3d-shape-1-1000-dirty-100` | 19.81 | 19.06 – 20.54 | 21.46 |
| `hierarchy-3d-shape-1-10000-dirty-0` | 56.81 | 54.42 – 57.90 | 60.08 |
| `hierarchy-3d-shape-1-10000-dirty-1` | 59.56 | 56.44 – 59.73 | 65.21 |
| `hierarchy-3d-shape-1-10000-dirty-100` | 211.19 | 204.96 – 212.02 | 223.71 |
| `hierarchy-3d-shape-2-1000-dirty-0` | 5.79 | 5.69 – 5.92 | 5.96 |
| `hierarchy-3d-shape-2-1000-dirty-1` | 5.98 | 5.94 – 5.98 | 6.08 |
| `hierarchy-3d-shape-2-1000-dirty-100` | 20.33 | 19.48 – 20.96 | 23.21 |
| `hierarchy-3d-shape-2-10000-dirty-0` | 55.31 | 55.19 – 56.79 | 62.67 |
| `hierarchy-3d-shape-2-10000-dirty-1` | 59.98 | 58.54 – 60.02 | 64.08 |
| `hierarchy-3d-shape-2-10000-dirty-100` | 210.88 | 207.79 – 212.69 | 224.92 |
| `layout-roots-100-idle` | 1.25 | 1.25 – 1.29 | 1.42 |
| `layout-roots-100-one-change` | 3.25 | 3.25 – 3.29 | 3.42 |
| `layout-roots-1000-idle` | 12.06 | 12.00 – 12.65 | 12.83 |
| `layout-roots-1000-one-change` | 34.42 | 34.40 – 34.81 | 36.33 |
| `layout-roots-5000-idle` | 60.52 | 60.25 – 63.60 | 66.92 |
| `layout-roots-5000-one-change` | 172.46 | 172.35 – 172.92 | 185.92 |
| `layout-tree-100-idle` | 1.46 | 1.46 – 1.46 | 1.50 |
| `layout-tree-100-one-change` | 4.67 | 4.62 – 4.75 | 4.88 |
| `layout-tree-1000-idle` | 13.71 | 13.67 – 13.85 | 13.96 |
| `layout-tree-1000-one-change` | 44.52 | 41.85 – 46.21 | 48.62 |
| `layout-tree-5000-idle` | 65.35 | 63.67 – 67.48 | 70.29 |
| `layout-tree-5000-one-change` | 221.08 | 220.52 – 230.12 | 237.58 |
| `layout-grid-100-idle` | 1.40 | 1.38 – 1.50 | 1.88 |
| `layout-grid-100-one-change` | 5.17 | 5.04 – 5.38 | 5.58 |
| `layout-grid-1000-idle` | 13.48 | 12.83 – 13.58 | 13.71 |
| `layout-grid-1000-one-change` | 50.21 | 48.73 – 51.04 | 54.04 |
| `layout-grid-5000-idle` | 63.62 | 63.08 – 65.42 | 69.88 |
| `layout-grid-5000-one-change` | 242.17 | 241.50 – 245.50 | 260.08 |
| `jobs-0-items-256-mode-0` | 0.04 | 0.04 – 0.04 | 0.04 |
| `jobs-0-items-256-mode-1` | 0.08 | 0.08 – 0.08 | 0.12 |
| `jobs-0-items-256-mode-2` | 0.08 | 0.08 – 0.08 | 0.12 |
| `jobs-0-items-4096-mode-0` | 0.25 | 0.25 – 0.25 | 0.29 |
| `jobs-0-items-4096-mode-1` | 0.33 | 0.29 – 0.33 | 0.38 |
| `jobs-0-items-4096-mode-2` | 0.29 | 0.29 – 0.29 | 0.33 |
| `jobs-0-items-65536-mode-0` | 4.25 | 4.21 – 4.29 | 4.42 |
| `jobs-0-items-65536-mode-1` | 4.33 | 4.04 – 4.50 | 4.58 |
| `jobs-0-items-65536-mode-2` | 4.38 | 4.33 – 4.54 | 5.54 |
| `jobs-2-items-256-mode-0` | 0.04 | 0.04 – 0.04 | 0.04 |
| `jobs-2-items-256-mode-1` | 7.58 | 7.29 – 7.73 | 10.79 |
| `jobs-2-items-256-mode-2` | 8.83 | 8.25 – 8.92 | 13.79 |
| `jobs-2-items-4096-mode-0` | 0.25 | 0.25 – 0.25 | 0.29 |
| `jobs-2-items-4096-mode-1` | 8.42 | 8.33 – 8.50 | 11.88 |
| `jobs-2-items-4096-mode-2` | 8.75 | 8.73 – 9.19 | 13.71 |
| `jobs-2-items-65536-mode-0` | 4.33 | 4.33 – 4.38 | 5.42 |
| `jobs-2-items-65536-mode-1` | 10.46 | 9.00 – 10.71 | 13.29 |
| `jobs-2-items-65536-mode-2` | 8.19 | 6.94 – 9.58 | 13.83 |
| `jobs-8-items-256-mode-0` | 0.04 | 0.00 – 0.04 | 0.04 |
| `jobs-8-items-256-mode-1` | 9.04 | 7.37 – 10.38 | 15.42 |
| `jobs-8-items-256-mode-2` | 44.10 | 39.15 – 50.06 | 72.96 |
| `jobs-8-items-4096-mode-0` | 0.25 | 0.25 – 0.25 | 0.25 |
| `jobs-8-items-4096-mode-1` | 8.06 | 8.00 – 9.90 | 13.29 |
| `jobs-8-items-4096-mode-2` | 44.02 | 39.73 – 47.48 | 77.00 |
| `jobs-8-items-65536-mode-0` | 4.33 | 4.33 – 4.35 | 4.62 |
| `jobs-8-items-65536-mode-1` | 10.58 | 10.38 – 12.25 | 16.46 |
| `jobs-8-items-65536-mode-2` | 35.08 | 27.10 – 47.54 | 72.04 |
| `profiler-push-mode-0` | 18.35 | 18.33 – 18.42 | 22.25 |
| `profiler-push-mode-1` | 155.27 | 141.15 – 189.02 | 203.42 |
| `profiler-push-mode-2` | 191.52 | 187.83 – 195.21 | 207.21 |
| `physics-2d-sync-100-changed-0` | 1.04 | 1.04 – 1.08 | 1.21 |
| `physics-2d-sync-100-changed-1` | 1.21 | 1.17 – 1.25 | 1.38 |
| `physics-2d-sync-100-changed-100` | 54.08 | 53.90 – 55.90 | 59.08 |
| `physics-2d-step-100-changed-0` | 2.21 | 2.12 – 2.25 | 2.29 |
| `physics-2d-step-100-changed-1` | 2.71 | 2.62 – 2.75 | 2.92 |
| `physics-2d-step-100-changed-100` | 5.02 | 4.90 – 5.17 | 9.29 |
| `physics-2d-queries-100-changed-0` | 11.25 | 11.08 – 11.92 | 12.04 |
| `physics-2d-sync-2048-changed-0` | 20.58 | 20.46 – 20.69 | 21.08 |
| `physics-2d-sync-2048-changed-1` | 26.29 | 25.88 – 26.88 | 27.46 |
| `physics-2d-sync-2048-changed-100` | 7,686.25 | 7,332.23 – 7,714.33 | 8,750.88 |
| `physics-2d-step-2048-changed-0` | 38.17 | 37.92 – 39.23 | 39.83 |
| `physics-2d-step-2048-changed-1` | 40.04 | 39.75 – 40.27 | 42.25 |
| `physics-2d-step-2048-changed-100` | 113.71 | 112.56 – 114.54 | 156.38 |
| `physics-2d-queries-2048-changed-0` | 360.35 | 353.56 – 364.31 | 370.33 |
| `physics-3d-sync-100-changed-0` | 4.42 | 4.29 – 4.50 | 5.58 |
| `physics-3d-sync-100-changed-1` | 4.50 | 4.38 – 4.62 | 5.08 |
| `physics-3d-sync-100-changed-100` | 11.96 | 11.48 – 12.15 | 12.58 |
| `physics-3d-step-100-changed-0` | 7.25 | 6.79 – 7.33 | 7.50 |
| `physics-3d-step-100-changed-1` | 42.73 | 42.12 – 43.69 | 61.21 |
| `physics-3d-step-100-changed-100` | 59.81 | 56.27 – 64.12 | 82.29 |
| `physics-3d-queries-100-changed-0` | 14.96 | 14.75 – 15.79 | 16.25 |
| `physics-3d-sync-1000-changed-0` | 54.60 | 52.85 – 55.08 | 58.00 |
| `physics-3d-sync-1000-changed-1` | 55.50 | 53.17 – 57.75 | 58.54 |
| `physics-3d-sync-1000-changed-100` | 129.83 | 123.83 – 130.98 | 133.12 |
| `physics-3d-step-1000-changed-0` | 75.38 | 72.75 – 76.94 | 78.33 |
| `physics-3d-step-1000-changed-1` | 123.06 | 121.25 – 128.02 | 144.75 |
| `physics-3d-step-1000-changed-100` | 255.38 | 250.56 – 270.67 | 299.04 |
| `physics-3d-queries-1000-changed-0` | 199.15 | 189.85 – 199.40 | 204.04 |
| `extra-hit-100-mode-0` | 2.75 | 2.62 – 2.75 | 2.83 |
| `extra-hit-100-mode-1` | 1.92 | 1.79 – 1.98 | 2.00 |
| `extra-hit-100-mode-2` | 2.75 | 2.54 – 2.75 | 2.79 |
| `extra-hit-1000-mode-0` | 26.62 | 24.94 – 26.75 | 27.58 |
| `extra-hit-1000-mode-1` | 18.73 | 18.04 – 18.83 | 19.12 |
| `extra-hit-1000-mode-2` | 26.44 | 25.65 – 26.54 | 29.25 |
| `extra-hit-5000-mode-0` | 132.50 | 131.62 – 132.71 | 135.96 |
| `extra-hit-5000-mode-1` | 92.88 | 91.83 – 94.10 | 97.62 |
| `extra-hit-5000-mode-2` | 133.69 | 131.35 – 134.15 | 138.83 |
| `extra-text-100-mode-0` | 0.71 | 0.58 – 0.79 | 0.83 |
| `extra-text-100-mode-1` | 0.00 | 0.00 – 0.04 | 0.04 |
| `extra-text-100-mode-2` | 1.08 | 0.79 – 1.62 | 2.17 |
| `extra-text-1000-mode-0` | 4.62 | 4.60 – 4.71 | 7.17 |
| `extra-text-1000-mode-1` | 0.08 | 0.08 – 0.08 | 0.12 |
| `extra-text-1000-mode-2` | 6.10 | 5.83 – 6.79 | 9.08 |
| `extra-text-5000-mode-0` | 24.25 | 22.75 – 24.96 | 27.00 |
| `extra-text-5000-mode-1` | 0.29 | 0.29 – 0.38 | 0.42 |
| `extra-text-5000-mode-2` | 35.77 | 33.79 – 35.96 | 40.92 |
| `extra-profiler-snapshot-mode-0` | 3.88 | 3.75 – 4.04 | 5.04 |
| `extra-profiler-snapshot-mode-1` | 3.54 | 3.50 – 3.67 | 4.54 |

Notable on this machine:

- Dispatching light work to workers costs 7–10 µs with two workers and 35–45 µs with eight and automatic grain, against 4.3 µs for the serial 65,536-item loop. As on Windows, these light probes do not establish the crossover for expensive kernels.
- `physics-2d-sync-2048-changed-100` (teleporting all 2,048 bodies in editor sync) takes 7.7 ms, about 70 times the full fixed step for the same bodies in motion (0.11 ms).
- A full 10,000-node 3D hierarchy update stays near 0.2 ms; an idle 10,000-node 3D hierarchy still costs about 0.05 ms per call, while idle 2D hierarchies are below timer resolution.

## Reproducing on macOS

`scripts/benchmarks/performance/Run.py` and FunkeBench's `Tools/Verify.ps1` assume Windows binary names and PowerShell, so the processes were started directly:

```bash
gmake config=release -j"$(sysctl -n hw.ncpu)" Funke-Engine-Tests Funke-Runtime

# CPU probes (run from bin/Release-macosx-arm64/Funke-Engine-Tests, fresh output directory)
FUNKE_CPU_BENCH_OUTPUT=<dir> FUNKE_CPU_BENCH_SAMPLES=60 FUNKE_CPU_BENCH_REPEATS=3 FUNKE_CPU_BENCH_WARMUPS=5 \
FUNKE_CPU_BENCH_PREFIX= FUNKE_REFERENCE_LAYOUT_VISITS=0 FUNKE_CPU_EXTENDED=0 \
./Funke-Engine-Tests --no-skip=true "--test-case=CPU performance benchmark validates measured work" --no-breaks=true

# FunkeBench (copy the Runtime directory and the project first, build the scripts against the copy)
dotnet build FunkeBench.csproj -c Release -p:FunkeScriptCorePath=<runtime-copy>/Funke-ScriptCore.dll
FUNKE_USER_DATA_ROOT=<dir> ./Funke-Runtime --project=<project-copy> --prefs-profile=<profile> \
  --input-script=<steps.json> --screenshot-dir=<dir> --quit-after=170
```

The extended cases were run as three further processes with `FUNKE_CPU_EXTENDED=1` and `FUNKE_CPU_BENCH_PREFIX` set to `extra-hit-`, `extra-text-` and `extra-profiler-`. The input script issues `bench.vsync false` followed by one `bench.run <kind> <count> <jobs> <seconds> <samples>` per row, `bench.animate` before the animated rows, and `bench.export`.

Raw samples, the exported FunkeBench CSV (SHA-256 `13e1270b…2118f1cf`), the input script, logs and workload screenshots are kept locally under the git-ignored `artifacts/performance/mac-m5-pro-2026-12-10/`; they are not part of the repository.

## Limitations found while measuring

- On macOS the system `make` fails intermittently with `Permission denied` when building in parallel; use `gmake` as the [build instructions](../../../README.md#build-from-source) say.
- Running the 121 standard cases and the extended cases in one process (`FUNKE_CPU_EXTENDED=1` with an empty prefix) fails on macOS at `extra-profiler-snapshot-mode-0` (`REQUIRE(!modules.empty())`). The same case passes in its own process, which is how the values above were captured. The cause has not been investigated.
- No GPU pass timings, memory figures or editor measurements were taken.
