# Load scenes and 2D lighting — measurements, 11 December 2026

Results of PRF-002 (three reproducible load scenes) and GFX-009 (Funke.Lighting2D fullscreen lighting). Both ran on a
shared development PC where other sessions built and tested in parallel; they describe this machine on this day and are
not a controlled baseline. Raw data stays in the listed output folders (`bin-int/_agent/`, not versioned).

## GPU timer precision

Dawn enables `timestamp_quantization` by default, a browser measure against timing attacks that clears the low 16 bits of
every GPU timestamp. Funke never turned it off, so every GPU time in the profiler, the frame trace and earlier
benchmarks moved in steps of 65.536 µs, and short passes read as 0. Native builds now disable the toggle when they create
the device (`WebGPUApi.cpp`). The first PRF-002 captures of the day (`prf002-capture-*-quantized`) show the old steps
(0.066, 0.131, 0.197 ms); everything below was captured afterwards.

## PRF-002: load scenes

Tooling: [`RunLoadScenes.py`](../../../scripts/benchmarks/performance/README.md#load-scenes-prf-002).

| Item | Value |
|---|---|
| Host | AMD Ryzen 9 7900X (24 threads), 32 GB, Windows 11 Pro 10.0.26300 |
| GPU / API | AMD Radeon RX 7800 XT, driver 32.0.32029.2010, Direct3D 12 via Dawn |
| Build | engine 9cad085a with uncommitted changes, MSVC v143 Release x64, profiler compiled in; bound by `prf002-build-5/build.json` |
| Presentation | 1280×720 window in the background, vsync off (Immediate), render scale 1 |
| Protocol | one process per stage, 120 warmup + 600 measured frames, 5 repetitions in alternating order, two full captures (A and B) |

Capture A (`prf002-capture-A/report.md`); medians of the per-repetition medians, range = fastest/slowest repetition:

| Stage | Frame ms (range) | P95 / P99 ms | CPU work ms | Present ms | GPU ms | Private MB | Managed MB |
|---|---|---|---:|---:|---:|---:|---:|
| Sprites2D 1,000 | 0.340 (0.339–0.445) | 0.455 / 0.692 | 0.337 | 0.151 | 0.040 | 364 | 1.9 |
| Sprites2D 10,000 | 1.818 (1.785–2.001) | 2.086 / 2.555 | 1.814 | 0.827 | 0.464 | 382 | 6.2 |
| Sprites2D 40,000 | 8.283 (8.111–11.850) | 8.853 / 9.055 | 8.274 | 3.340 | 1.870 | 441 | 15.9 |
| Lit3D 250 | 0.269 (0.266–0.305) | 0.439 / 1.021 | 0.265 | 0.047 | 0.080 | 384 | 1.5 |
| Lit3D 1,000 | 0.390 (0.388–0.394) | 0.505 / 1.033 | 0.387 | 0.047 | 0.130 | 384 | 1.9 |
| Lit3D 4,000 | 0.887 (0.885–0.963) | 0.969 / 1.094 | 0.884 | 0.047 | 0.172 | 392 | 3.1 |
| Animated3D 16 | 0.316 (0.315–0.330) | 0.413 / 0.840 | 0.313 | 0.048 | 0.125 | 398 | 1.4 |
| Animated3D 64 | 0.532 (0.524–0.564) | 0.750 / 1.175 | 0.528 | 0.051 | 0.317 | 427 | 1.4 |
| Animated3D 256 | 1.347 (1.344–1.356) | 1.554 / 1.788 | 1.342 | 0.051 | 1.044 | 541 | 1.6 |

Capture B repeats this within a few percent: `Compare.py` reports `passed` for CPU work and GPU time with 10 % / 0.05 ms
tolerances (`prf002-compare-AB-*.json`).

Bottlenecks on this machine:

- **Sprites2D** scales with the main thread. At 40,000 sprites the frame is 8.3 ms, of which 3.3 ms is the present call
  and 1.9 ms GPU work; the rest is CPU-side sprite collection and upload. Managed memory grows with the entity count.
- **Lit3D** is CPU-bound with a small GPU share (0.17 ms at 4,000 cubes, 8 point lights, medium shadows).
- **Animated3D** moves towards the GPU: skinning and shadows take 1.0 ms of 1.35 ms at 256 characters, and private memory
  rises by about 140 MB from 16 to 256 characters.

Each run is checked before it counts: a scene checkpoint compares instances, drawn triangles, point lights, shadow quality
and playing animations with the request, and a uniform screenshot, a short trace, a logged error or a non-zero exit fail
the capture. A negative run with a static model in the animated scene (`prf002-negative-static-model`) was rejected with
"playing animations 0 != 16" and a triangle mismatch, as intended.

## GFX-009: Funke.Lighting2D fullscreen lighting

Tooling: `Funke.Lighting2D/Examples/create_showcase.py --bench` generates a scene with a pool of 32 lights and 64 rotated
occluders (half fully opaque, half at 0.6) spread over the view, and `Examples/LightingBench.cs` switches between
0/1/8/32 lights × 0/8/64 occluders at two shadow-overlap presets: **sparse** (radius 2.5 world units; a light reaches its
neighbourhood) and **dense** (radius 40; every light reaches every pixel and occluder). The script fails the run if the
package does not use exactly the requested counts. `Tests/benchmark_lighting.py` builds the variants and runs them.

**Finding.** The shader traced every shadow ray against all occluders in the view, including those a light can never
reach. The change (B) computes, per light on the CPU, a 64-bit mask of the occluders whose bounding circle intersects the
light's radius; the shader skips the others. An occluder outside that radius cannot lie on a ray from the light to a pixel
inside it, so the image is unchanged. A first version that iterated the set bits (`firstTrailingBit` in a nested loop)
was 18× slower on Direct3D 12; the kept version tests one bit inside the original counted loop.

A = package at Funke-PackageRegistry 55b80a1, B = A plus the occluder masks; same engine binaries, same generated scene.

### Desktop

AMD Radeon RX 7800 XT (driver 32.0.32029.2010, Direct3D 12), Ryzen 9 7900X, Windows 11 10.0.26300, engine 9cad085a with
uncommitted changes. 1280×720, vsync off (Immediate), one process per configuration, 120 warmup + 300 measured frames,
3 repetitions, A/B order alternating; 144 runs, none failed. GPU time of the lighting pass
(`GPU.package-fullscreen-effect`), median of the per-process medians (`gfx009-desktop-ab/summary.md`):

| Overlap | Lights × occluders | A ms | B ms | B/A |
|---|---|---:|---:|---:|
| sparse | 8 × 64 | 0.172 | 0.089 | 0.52 |
| sparse | 32 × 8 | 0.135 | 0.089 | 0.66 |
| sparse | 32 × 64 | 0.663 | 0.325 | 0.49 |
| dense | 8 × 64 | 1.203 | 1.154 | 0.96 |
| dense | 32 × 8 | 0.908 | 0.925 | 1.02 |
| dense | 32 × 64 | 4.696 | 4.727 | 1.01 |

Without lights the pass is bypassed (about 0.02 ms for the copy). Dense 8 × 8 is bimodal in both variants (0.22 or
0.36 ms, overlapping ranges), which reflects GPU clock states rather than the change. All 72 screenshot pairs are
pixel-identical (maximum channel difference 0), including the unlit UI element; the package smoke test
(`Tests/verify_screenshots.py`) passes with B.

### Android (Pixel 9a)

Google Pixel 9a (Tensor G4, Mali-G715, Vulkan driver version 226504704), Android 17 (CP3A.261005.005), 2424×1080
landscape, Mailbox present mode, release APKs (A `e706aac05994…`, B `6fc0d676c8e7…`, same app id). One process per run
measures all 24 configurations in turn (sparse first, then dense) with 60 warmup and 240 measured frames each. The
numbers are frame intervals measured in the game script; Android players record no GPU timestamps, so this is total frame
time, not the lighting pass alone.

**The planned 6-run lane did not complete: the USB connection to the phone dropped twice**, both times while the phone
idled between runs (`gfx009-android-ab-disconnected`: A once, B twice; `gfx009-android-ab`: A once). The table uses these
four complete runs, two per variant, with A/B order alternating. Each run raised the battery temperature by 4–6 °C, and
the Android thermal status rose from 0 to 1 (light) by the end of three of them, so the dense configurations at the end
of each process ran on a warm phone, for A and B alike.

| Overlap | Lights × occluders | A ms (2 runs) | B ms (2 runs) | B/A |
|---|---|---|---|---:|
| sparse | 8 × 8 | 3.06 | 2.19–2.21 | 0.72 |
| sparse | 8 × 64 | 10.29–10.31 | 3.68–3.70 | 0.36 |
| sparse | 32 × 8 | 8.74–8.78 | 5.15–5.16 | 0.59 |
| sparse | 32 × 64 | 38.71–38.77 | 11.24–11.28 | 0.29 |
| dense | 8 × 8 | 17.16–17.35 | 18.40–18.41 | 1.07 |
| dense | 8 × 64 | 85.31–90.39 | 91.96–92.01 | 1.05 |
| dense | 32 × 8 | 65.36–68.93 | 70.48–70.50 | 1.05 |
| dense | 32 × 64 | 357.63–357.66 | 385.59–386.97 | 1.08 |

Without lights the pass is bypassed and A and B do the same work, yet those rows still differ by up to a third (1.4 to
2.5 ms); they come first in each process. Differences below about 1 ms are therefore noise here; the effects above are
far larger and agree between the two runs of each variant. The phone has no screenshot comparison; image equality rests on
the desktop runs, which use the same shader source.

### Result and open points

- Per-light occluder preselection is kept: up to 3.4× faster frames on the phone and 2× faster lighting on the desktop
  when lights reach only their neighbourhood, unchanged images, and a cost of about 1 % (desktop) to 5–8 % (phone) when
  every light reaches every occluder.
- **Open:** when every light reaches every occluder the phone stays far from interactive: 32 × 64 takes about 360 ms per
  frame, 8 × 64 about 90 ms. This needs a different measure, for example lighting at reduced resolution, and a new
  measurement.
- Not measured: iOS, Web, and a complete 6-run phone lane on a stable USB connection.
