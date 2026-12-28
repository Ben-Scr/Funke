# Texture decoding, prefab dependencies and Player startup

Measured on 26 December 2026 on a Ryzen 9 7900X running Windows x64, working tree at `de1be363`. The graphics measurements used Release builds, WebGPU on a Radeon RX 7800 XT over Direct3D 12 and a warm filesystem. Each comparison alternated frozen builds. All timings are milliseconds.

## PNG decoding

The decoder now inflates unflipped RGBA8 rows into the destination buffer. Each filter byte leaves a one-byte gap. Removing the gaps in forward order preserves unread data and makes the previous decoded row available to the next predictor. Flipping still requires separate storage. For a 2048 × 2048 image the two original pixel buffers totaled about 32 MiB. The compact path needs about 16 MiB including the row flags, plus a zero row. These are buffer sizes, excluding input bytes, allocator overhead, tables and GPU storage.

On targets without SSE2, the decoder adds four channels per word for the Sub, Up and Average filters. Paeth compares the target with the midpoints between predictors. The SSE2 implementation still processes Paeth by pixel. The reference check compared all 16,777,216 possible predictor triples and 6,000 overlapping rows against scalar arithmetic in both binaries. The engine tests check flipped and unflipped output and the exact size of the published RGBA buffer.

[Individual measurements](Evidence/png-row-decoding-2026-12.csv) cover the original decoder (`pngbase`), compaction alone (`inplace`) and the final implementation with a separate RGBA loop (`separate`). Each target ran seven process groups, alternating forward and reverse order on logical CPU 4. Each process discarded two warm-ups per image and measured nine decodes into fresh vectors. The table gives medians of the process medians. Output dimensions and whole-buffer checksums agreed across all variants and targets.

| RGBA workload | MSVC /O2 before → final | Wasm before | Wasm compaction alone | Wasm final |
|---|---:|---:|---:|---:|
| 2048², no filter | 5.89 → 3.45 | 3.56 | 1.70 | 1.64 |
| 2048², Sub | 5.95 → 4.85 | 9.37 | 9.28 | 4.19 |
| 2048², Up | 6.57 → 4.85 | 7.79 | 7.02 | 3.98 |
| 2048², Paeth | 16.57 → 15.02 | 30.80 | 31.48 | 21.43 |
| 2047 × 1025, rotating filters | 4.33 → 3.59 | 6.08 | 5.88 | 3.71 |
| Same image flipped | 4.37 → 4.43 | 6.21 | 6.20 | 4.21 |

The harness compiled the decoder source without the engine precompiled header and timed `DecodePngFast` on compressed bytes already in memory. Emscripten 5.0.6 used `-O3` and Node 26.14.0. Browser scheduling, file access and texture publication are outside the timed interval. The longest cases still exceed the 2 ms cooperative loading budget. The native flipped control showed no reliable gain.

CSV cases 0–3 use the four filters above. Case 0 repeats RGBA (52, 120, 137, 255). For the other cases, the first filtered pixel is (7 × (row mod 5), 25, 72, 255), followed by repetitions of (3, 5, 8, 1). Cases 4–6 cycle through filters 0–4 at 2047 × 1025 RGBA, 1023 × 1024 RGB and 1 × 395 RGBA. Case 7 uses 16² RGBA without filtering and case 8 flips case 4. Each file has one zlib-compressed IDAT chunk. The three 2048² filtered inputs are synthetic predictor workloads.

## Prefab preview dependencies

[Five paired Editor runs](Evidence/prefab-preview-dependencies-2026-12.csv) used twelve OBJ tiles and twelve prefab tiles in the background Project panel. Prefab 2 inherited from prefab 0 and prefab 3 referenced OBJ 0. OBJ 1 used an external PNG via an MTL. A temporary probe requested all thumbnails, changed file timestamps and called `ReloadAssets` directly. Each phase ran for 18 frames after initial warm-up. The probe checked render indices, job counts and 24 valid runtime texture IDs at each phase boundary.

| Change | Prefab + model jobs before → after | Sum of preview calls before → after | Longest preview call before → after |
|---|---|---:|---:|
| Standalone prefab 7 | 12 + 0 → 2 + 0 | 17.34 → 3.30 | 1.60 → 1.75 |
| Base prefab 0 | 12 + 0 → 2 + 0 | 17.24 → 3.59 | 1.77 → 1.73 |
| OBJ 0 | 12 + 1 → 1 + 1 | 20.11 → 4.42 | 2.88 → 3.00 |
| Linked PNG | 12 + 1 → 12 + 1 | 19.34 → 19.24 | 3.34 → 3.38 |
| Manual refresh | 12 + 12 → 12 + 12 | 33.19 → 33.55 | 3.06 → 3.14 |

Both project panels distinguish model and prefab source changes from broader visual changes. A mesh edit refreshes prefab scenes with mesh or skinned mesh components. Prefab edits refresh matching filenames and any linked, nested or unresolved instances, including variants. Thus the standalone edit also refreshed variant 2. Same-name files in other folders are conservative matches. Textures, material dependencies, metadata, registry changes and manual refresh still use broader invalidation. The savings come from fewer frames with render work. The probe measured UI-thread calls in the main editor, excluding watcher delivery, input and presentation.

## Player texture creation

[Five paired launches](Evidence/player-texture-creation-2026-12.csv) used the [startup scene fixture](Startup-and-Prefab-Measurements-2026-12.md#startup-scenes) with a warm registry manifest, no splash and no game scripts. A temporary probe timed API calls on the CPU. With 500 different texture paths and nine defaults, the original median allocation stage including pipeline lookup took 291.87 ms, base upload 7.63 ms, mip generation 53.06 ms and view construction and registration 1.79 ms. Canonicalizing the texture paths took another 54.06 ms. The CSV's load and sampler column includes the first four stages. The path-inclusive column covers scene UUID loads after metadata lookup, excluding the default textures. None of these intervals measures GPU completion.

An experimental CPU path for mip levels of small RGBA images reduced the mip stage to 4.89 ms. The median time from process creation to the first completed scene frame moved from 897.85 to 792.60 ms, but two of five pairs were slower. The one-sprite control changed from 353.37 to 359.67 ms. The experiment was removed because startup varied substantially and allocation remained dominant. The shipped path still generates these mipmaps on the GPU.
