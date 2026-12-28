# Funke and Godot in scripted, simulated and rendered scenes

The two engines were close in the busiest Windows scene. A lit city with 320 moving vehicles took **2.058 ms per frame in Funke and 1.996 ms in Godot**. The ranges overlapped and the lead changed across pairs. Funke had lower p99 frame time and a smaller peak working set in this scene.

The individual tests showed larger differences. Funke led all five pairs for keyframe animation and colliding boxes. Godot led four of five pairs for the static city on Windows. The same static city ran faster in Funke on Web.

## Windows

Each cell lists **Funke / Godot**. All times are milliseconds, lower is better. The mean is the median of five run means. The p95 and p99 columns are medians of the respective run percentiles. The last column counts pairs in which Funke had the lower mean. Five pairs give a useful check on consistency but limited statistical precision.

| Scene | Mean | p95 | p99 | Peak MiB | Funke led |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1,000 C# sprite scripts | 0.989 / 0.773 | 4.833 / 2.084 | 5.851 / 2.870 | 237 / 241 | 2/5 |
| 10,000 C# sprite scripts | 4.025 / 4.753 | 4.922 / 7.094 | 5.357 / 8.403 | 259 / 276 | 4/5 |
| 512 boxes with collisions | 0.495 / 0.792 | 1.192 / 1.325 | 1.768 / 1.742 | 205 / 215 | 5/5 |
| 1,000 animated sprites | 0.555 / 1.653 | 0.962 / 1.912 | 1.385 / 2.229 | 206 / 216 | 5/5 |
| 1,000 cubes and eight point lights | 0.408 / 0.401 | 1.395 / 0.531 | 2.419 / 1.000 | 205 / 216 | 2/5 |
| Static city, 11,520 meshes | 1.463 / 1.134 | 1.577 / 1.693 | 1.659 / 2.135 | 227 / 270 | 1/5 |
| Lit city and moving traffic, 11,520 meshes | 2.058 / 1.996 | 2.375 / 2.859 | 2.824 / 3.518 | 253 / 306 | 2/5 |

All 12,600 measured Windows intervals stayed within 16.67 ms. Peak MiB is the process working set high-water mark including startup and screenshots. It excludes dedicated GPU memory. The small differences in some rows are sensitive to runtime and allocation behavior.

### What the workloads exercise

**Scripting.** Both sides run C# on .NET 10. Each sprite receives an update, reads its position and writes a triangular motion along X. The final image must show the expected displacement across the entire grid. This measures script dispatch, transform access, propagation and rendering together. At 1,000 scripts, the mean ranges overlapped substantially at 0.733–1.081 ms and 0.659–1.153 ms. At 10,000 scripts, Funke used roughly 15% less time per frame by the median of means.

**Collisions.** Four groups of 128 staggered unit-mass boxes fall onto shelves between side walls. Both use 26-pixel squares, gravity of 43.2 pixels/s², friction 0.4, zero restitution, zero damping and a 50 Hz step. The engines keep their own contact solvers and sleep policies. Each shelf must retain 95–102% of its starting projected area. The first impacts occur about 66 simulated frames after launch, inside the capture. In measured intervals 30–129, covering impact and settling, the medians of run means were 0.567 / 1.011 ms. In the last 30 intervals they fell to 0.356 / 0.416 ms. A deeper pilot pile lost substantial projected area through overlap in Godot and was excluded. These results apply to the four-layer case.

**Animation.** One Funke Animator or Godot AnimationPlayer per sprite evaluates a shared looping one-second clip with two scale curves. Both endpoints were verified pixel by pixel. Funke took roughly one third of the frame time in this test. Skeletal skinning and animation blending are separate workloads.

**Lighting.** Eight white point lights share the same positions, range 2.8 and nominal intensity 3. Each lights part of a 1,000-cube grid. The runner checks the center and falloff of each light. The engines produce different brightness and attenuation. The settings match but the resulting pixels differ. Shadows are off. The average was effectively tied while Godot had lower p95 and p99.

**City.** A seeded district has 160 blocks, 640 buildings with windows and rooftop equipment, sidewalks, roads, lane markings, 320 trees and 320 vehicles. Each player renders 138,240 triangles from the same 45-degree orthographic view. The static version uses 12 unlit materials. The second version adds one directional light and 640 C# components that move the bodies and roofs of the vehicles along their lanes. Its per-run means ranged from 1.913–2.316 ms and 1.527–2.091 ms. Both workload changes and the switch to .NET affect the difference between the two city rows. This is a stylized urban scene with repeated geometry. It does not cover asset streaming, complex production models, pathfinding or traffic AI.

### Example captures

| Scene | Funke | Godot |
| --- | --- | --- |
| Collisions | [Final pile](Evidence/funke-vs-godot-2026-12/extended/windows/stack-512-funke.png) | [Final pile](Evidence/funke-vs-godot-2026-12/extended/windows/stack-512-godot.png) |
| Point lights | [Light distribution](Evidence/funke-vs-godot-2026-12/extended/windows/lighting-1000-funke.png) | [Light distribution](Evidence/funke-vs-godot-2026-12/extended/windows/lighting-1000-godot.png) |
| Lit city | [Traffic](Evidence/funke-vs-godot-2026-12/extended/traffic/traffic-11520-funke.png) | [Traffic](Evidence/funke-vs-godot-2026-12/extended/traffic/traffic-11520-godot.png) |

## Web in Chrome

These are intervals between browser animation callbacks with rendering activity. Both exports are single-threaded. Funke uses WebGPU and Godot uses WebGL 2 through ANGLE. The browser paced lighter scenes at approximately 144 callbacks per second. Their remaining capacity is unknown.

| Scene | Mean ms, Funke / Godot | p99 ms, Funke / Godot | Intervals above 16.67 ms out of 900, Funke / Godot |
| --- | ---: | ---: | ---: |
| Animation | 6.954 / 6.954 | 7.1 / 7.1 | 0 / 0 |
| Point lights | 6.954 / 6.954 | 7.1 / 7.1 | 0 / 0 |
| Static city | 6.954 / 24.440 | 7.1 / 26.9 | 0 / 900 |

The static city reached about 144 rendering callbacks per second in Funke and 41 in Godot. This includes the browser graphics backend and scheduling. The single-threaded Web players used here do not provide the paired .NET configuration. A shared fixed simulation clock was also unavailable on Web. Those constraints exclude C#, traffic and collision comparisons on this target.

## Method and evidence

The [reproduction guide](../../../scripts/benchmarks/performance/cross-engine/README.md) provides the generator, build commands, runners and checks. The [baseline comparison](Funke-vs-Godot-2026-12.md) covers simpler workloads.

The measurements ran on 27 December 2026 on a Ryzen 9 7900X and Radeon RX 7800 XT, Windows 11 build 26300, Chrome 159.0.8154.113. The local Funke 2026.1.0-beta.1 working tree contained uncommitted changes. Godot 4.8 stable used the official standard and .NET release players, build 6b1d9928d. Both Windows players used D3D12 at 1280 × 720, uncapped with VSync off. Managed runs used the .NET 10.0.16 runtime on this host. Web ran on the same PC. No hardware runs were available for Android, iOS, macOS or native Linux.

Each case used five alternating pairs of release runs, 40 warmup intervals and 180 measured intervals. The total is 100 runs and 18,000 intervals. Desktop timings come from Funke frame starts and Godot process callbacks. Instrumentation differs. The comparisons include CPU, rendering and presentation waits. They do not measure GPU duration in isolation. Startup, PNG write times and the pilot runs are excluded from the frame means.

| Target | Settings and hashes | Individual runs | Raw intervals | Summary and ranges |
| --- | --- | --- | --- | --- |
| Windows | [JSON](Evidence/funke-vs-godot-2026-12/extended/windows/metadata.json) | [CSV](Evidence/funke-vs-godot-2026-12/extended/windows/runs.csv) | [CSV](Evidence/funke-vs-godot-2026-12/extended/windows/intervals.csv) | [JSON](Evidence/funke-vs-godot-2026-12/extended/windows/summary.json) |
| Windows C# | [JSON](Evidence/funke-vs-godot-2026-12/extended/scripts/metadata.json) | [CSV](Evidence/funke-vs-godot-2026-12/extended/scripts/runs.csv) | [CSV](Evidence/funke-vs-godot-2026-12/extended/scripts/intervals.csv) | [JSON](Evidence/funke-vs-godot-2026-12/extended/scripts/summary.json) |
| Windows traffic | [JSON](Evidence/funke-vs-godot-2026-12/extended/traffic/metadata.json) | [CSV](Evidence/funke-vs-godot-2026-12/extended/traffic/runs.csv) | [CSV](Evidence/funke-vs-godot-2026-12/extended/traffic/intervals.csv) | [JSON](Evidence/funke-vs-godot-2026-12/extended/traffic/summary.json) |
| Chrome | [JSON](Evidence/funke-vs-godot-2026-12/extended/web/metadata.json) | [CSV](Evidence/funke-vs-godot-2026-12/extended/web/runs.csv) | [CSV](Evidence/funke-vs-godot-2026-12/extended/web/intervals.csv) | [JSON](Evidence/funke-vs-godot-2026-12/extended/web/summary.json) |
