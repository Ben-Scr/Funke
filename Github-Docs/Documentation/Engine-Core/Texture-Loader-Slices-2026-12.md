# Threadless texture loading

Measured on 26 December 2026 on a Ryzen 9 7900X running Windows x64. All durations are in milliseconds. The goal of PERF-27 is to keep an individual call to `AssetLoader::Pump(2.0)` short while a texture loads. The [earlier decoding measurements](Texture-Decoding-and-Preview-Dependencies-2026-12.md#png-decoding) cover throughput on in-memory images.

## Loader measurements

[Five alternating groups of four frozen Release builds](Evidence/texture-loader-slices-2026-12.csv) ran in fresh background editor processes with the engine loader compiled for no threads, a warm filesystem and WebGPU over Direct3D 12 on a Radeon RX 7800 XT. Each process loaded the fixtures in the order shown. A temporary probe kept up to 64 requests live, pumped until all succeeded and released completed handles. The ready interval includes requests, polling, file access, decode, graphics submission and release. It excludes frame waits and GPU completion. Each cell is the median of five runs. The longest call is the maximum within each run.

| Test | Fixture | Longest call before → final | Calls before → final | Ready before → final |
|---|---|---:|---:|---:|
| 0 | 500 × 16² RGBA, separate files | 2.26 → 2.24 | 228 → 225 | 502.61 → 492.59 |
| 1 | 2048² RGBA, solid | 5.30 → 2.84 | 4 → 5 | 9.28 → 8.95 |
| 2 | 2048² RGBA, Paeth | 16.90 → 2.72 | 5 → 12 | 22.98 → 23.30 |
| 3 | 2047 × 2049 RGBA, rotating filters | 8.79 → 2.55 | 5 → 8 | 15.42 → 13.92 |
| 4 | 1536² RGBA, stored blocks | 10.68 → 2.43 | 3 → 7 | 12.93 → 13.12 |
| 5 | 1536² RGB, Paeth | 12.72 → 2.15 | 3 → 9 | 14.17 → 14.99 |

Three changes address different parts of a long call.

1. `base` → `step` reduced the longest call for test 2 from 16.90 to 2.67. Large PNGs with at least 65,536 pixels can pause inside a compressed block. The decoder retains its bit position and Huffman tables. It targets 128 KiB of output per step, finishing the current match. It reconstructs about 64 KiB of RGBA rows per step once back-references can no longer touch the filtered bytes.
2. `step` → `read` reduced the longest call for test 4 from 7.89 to 2.49. The threadless loader reads loose textures in 256 KiB chunks and retains the stream until the last read or cancellation. Mounted bundles still use the existing whole-file reader.
3. `read` → `joined` reduced the longest recorded PNG step for test 4 from 1.07 to 0.42. Multiple IDAT chunks are concatenated in increments of at most 256 KiB. The longest whole call only moved from 2.49 to 2.43. A single IDAT still points directly into the input.

The 500-texture control had p99 of 2.1744 before and 2.1747 after. The CSV includes all pump durations in order, nearest-rank p99 and maxima of recent diagnostics. Zero represents an absent phase. `Assets.Decode` covers initial preparation, which includes the entire decode in the baseline. Later work can appear under `Assets.PngStep`. Diagnostic histories are bounded, so use the complete pump series for tail latency.

The budget is soft. Allocation, transfer, scanning chunk headers, fallback decoding and preparing a mounted file can still overrun it. For test 2 the median maximum allocation and transfer took 1.20 and 1.06 individually. With one pump per frame, extra calls can delay readiness even when busy elapsed time stays flat. Test 5 also took 0.82 longer to finish in the tight loop.

## WebAssembly decoder

[Per-iteration timings and pixel checksums](Evidence/wasm-png-slices-2026-12.csv) cover the standalone decoder compiled with MSVC /O2 and Emscripten 5.0.6 -O3 under Node 26.14.0. Each target ran seven process groups on logical CPU 4, alternating build order. The harness read the bytes first, discarded two warm-ups and timed five decodes into fresh storage per fixture. Each value is the median of seven process medians. Test 0 here is one 16² image. The cooperative loop checks the 2 ms deadline between steps, immediately starts the next interval and includes setup in the first interval.

| Test | Wasm longest interval before → final | Final intervals | Total before → final | Final synchronous total |
|---|---:|---:|---:|---:|
| 0 | 0.015 → 0.011 | 1 | 0.016 → 0.012 | 0.011 |
| 1 | 2.00 → 2.00 | 2 | 2.00 → 2.17 | 1.88 |
| 2 | 24.48 → 2.10 | 13 | 24.49 → 25.23 | 25.80 |
| 3 | 8.71 → 2.03 | 5 | 8.72 → 8.32 | 9.71 |
| 4 | 10.81 → 2.03 | 2 | 10.81 → 3.20 | 3.30 |
| 5 | 18.08 → 2.07 | 9 | 18.09 → 16.39 | 16.60 |

`before` is the original synchronous path. `current` is an intermediate synchronous build with shared parsing and row reconstruction. Its 4.88 for test 1 prompted a separate control. `drain` is the shipped synchronous path, which runs the job to completion for large unflipped images in Wasm. It brought test 1 back to 1.88. Synchronous Paeth and rotating filters still ran 1.32 and 0.99 slower than the original in this series. The native synchronous build keeps its bulk loop. `sliced` is cooperative decoding with a single IDAT consolidation pass. `final` also divides that pass across steps. Test 4 setup for these two builds fell from 2.782 to 0.006 in Wasm and from 1.20 to 0.023 on x64. These are setup costs. The copies still count toward total time.

These timings exclude browser scheduling, networking, upload and drawing. The Web 2D Development and 3D Release checks compiled the affected translation units. Frame p99 and readiness in a browser with and without C# remain open.

## Fixtures and correctness

All fixtures are non-interlaced, 8 bits per channel. Tests 0 and 1 use filter 0 and RGBA bytes 52, 120, 137, 255. Tests 2, 3 and 5 repeat the encoded residual bytes 1, 7, 3, 200 or the first three for RGB. Test 3 cycles filter 0 through 4 by row. Test 4 uses filter 0 and Python `random.Random(301).randbytes(1536 * 4)` per row from one generator. Use zlib level 0 for test 4 and level 6 otherwise. Tests 2 through 5 split the compressed stream into 64 KiB IDAT chunks.

The harness checked output size on every decode and compared the first full pixel checksum per fixture across all processes. Engine tests cover all row filters, RGB, RGBA, palettes, incorrect dimensions, truncated input, yielding within a block and restarting after dropping a job. A separate threadless loader check used two observers for tests 2 and 4. Cancelling one left the other pending. Changing the file timestamp cancelled the remaining request on the next pump. Cancelling and releasing the last observer on a fresh load also succeeded.
