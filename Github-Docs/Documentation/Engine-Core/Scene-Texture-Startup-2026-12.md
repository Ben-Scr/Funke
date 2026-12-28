# First scene frame with hundreds of sprite textures

On Windows x64 Release, the Player completed its first scene frame with 500 distinct 16 × 16 PNGs in **426 ms**, down from **658 ms**. The Editor reached that frame in **522 ms**, down from **714 ms**. D3D12 texture creation was the largest measured cost. The mipmap pipeline lookup took about 1 ms in the original Player.

## Startup measurements

Ryzen 9 7900X, 16 engine workers, Radeon RX 7800 XT, WebGPU over Direct3D 12, 27 December 2026. Player resolution was 2560 × 1440 and Editor resolution was 1600 × 900. Values in milliseconds are the median ± median absolute deviation across paired launches. Each row uses only rounds containing both the original and the final variant, in alternating order.

| Scene | Pairs | Original | Final | Change |
| --- | ---: | ---: | ---: | ---: |
| 1,000 different PNGs, Player | 7 | 1,029.21 ± 36.53 | 663.12 ± 15.83 | −35.6% |
| 500 different 16 × 16 PNGs, Player | 17 | 658.21 ± 26.66 | 426.09 ± 14.48 | −35.3% |
| 500 different 16 × 16 PNGs, Editor | 17 | 713.72 ± 15.43 | 522.48 ± 27.25 | −26.8% |
| 500 mixed sizes, Player | 10 | 657.41 ± 13.30 | 498.04 ± 11.16 | −24.2% |
| 500 mixed sizes, Editor | 10 | 714.45 ± 23.23 | 567.74 ± 4.40 | −20.5% |
| One sprite, Player | 10 | 278.30 ± 4.15 | 281.27 ± 6.19 | +1.1% |
| One sprite, Editor | 10 | 333.45 ± 7.45 | 330.72 ± 3.48 | −0.8% |
| 500 references to one image, Player | 10 | 283.68 ± 4.84 | 286.12 ± 2.22 | +0.9% |
| 500 references to one image, Editor | 10 | 335.95 ± 2.80 | 335.30 ± 5.55 | −0.2% |

The final build was faster in all 17 Player and 16 of 17 Editor comparisons with 500 equal-sized images. The one-image controls remained within a few milliseconds. Timing starts immediately before process creation and ends after the first frame with startup complete. It excludes the smoke test's subsequent scene reload. Display presentation and input latency require separate measurements.

## Changes measured separately

The [430 individual launches](Evidence/scene-texture-startup-2026-12.csv) include controls, intermediate builds and a rejected experiment. Each series identifies one set of interleaved launches. Match series, run, app and case when comparing variants. The following breakdown uses the seven `dense` Player rounds, with all four retained builds in each round.

| Cumulative build | First frame | GPU texture allocations | Creation | Path resolution on main thread | Metadata on main thread |
| --- | ---: | ---: | ---: | ---: | ---: |
| `base` | 1,029.21 | 1,009 | 408.63 | 81.05 | 78.25 |
| `layers` | 785.72 | 315 | 131.06 | 79.16 | 86.10 |
| `keys` | 676.79 | 315 | 132.27 | 0.88 | 89.55 |
| `cached` (final) | 663.12 | 315 | 131.22 | 0.97 | 45.36 |

Durations measure CPU time in the named calls, including any waits. GPU completion was outside the timers. The allocation counts cover image loads and nine default textures. With 500 equal-sized images they went from 509 to 75, with the same 509 logical loads. With mixed sizes they went from 509 to 253.

- During synchronous scene import and material preloading on D3D12, the first three images of a size stay separate. Subsequent RGBA8 images at most 32 × 32 with mipmaps can use eight layers per allocation. Up to 16 sizes participate per scope. Each texture keeps a separate 2D view, sampler, handle and mip chain. Updates target that layer. The allocation lives until its last user releases it, so some layers can be unused. Partial allocations never transfer to a later scene. Physical GPU memory use was not measured.
- Image prefetch jobs now compute the canonical path for hot reload alongside decoding. Other image uploads still resolve it on the calling thread.
- An immutable Player can reuse cached import settings for the exact registered path and ID. Explicit invalidation and writes clear cached entries. The Editor still checks file stamps. In the five `round2` Player comparisons for the 500 equal-sized textures, the last change reduced metadata time from 44.64 to 21.93 ms and first-frame time from 456.87 to 425.04 ms.
- The separate `parallel` experiment released the registry lock during file reads and parsing. Over 12 paired Player launches with 500 equal-sized images the metadata interval fell from 22.45 to 0.42 ms, but total startup went from 434.62 to 445.01 ms. Only six pairs improved. The experiment was removed.

## Reproduction and limits

Use a Funke.2D project with a single JSON scene, one camera, distinct texture GUIDs and a warm asset registry. The 1,000 PNGs consist of 500 at 16 × 16 and 500 cycling through square sides of 8, 12, 16, 24, 32, 48, 64 and 96 pixels. The files have different RGBA patterns including partial transparency. The scene uses one sprite per selected image or a single shared texture in the repeat case. Launch the Release executables with the project path, `--ci-smoke-test` and `--background`. A temporary probe recorded the first completed scene frame and image loading stages. Every run checked the renderer, scene, entity count, image counts and prefetch count.

The comparison used a disabled splash and no game scripts. Splash, game code, asynchronous scene preparation and other backends or platforms need separate measurements.

Four Player screenshots at 2560 × 1440 covered the 500-image equal-size and mixed-size scenes at sprite scales 0.4 and 0.065. All RGB pixels matched the original in both the measured build and the clean build after removing timing probes. The D3D12 camera texture test additionally rewrites a layer, releases it and checks a neighboring sprite through framebuffer readback.
