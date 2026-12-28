# Platform loading and scene cleanup, 26 December 2026

These comparisons use the locally modified working tree at `39f6a483dbb6`.
Each table reports medians. Pairs alternate which version runs first.
Measurements cover individual operations. They do not predict frame rate or total startup time.

## Android payload

On a Pixel 9a running Android 17, the installer replaced a whole-entry SDL allocation and string copy with one reusable 128 KiB buffer. It still stages each output and publishes the version marker last.

| Scenario | Extraction before → after | Sampled peak PSS increase before → after | Process peak RSS before → after |
|---|---:|---:|---:|
| Clean | 276.32 → 120.84 ms | 116.17 → 1.03 MiB | 189.87 → 62.05 MiB |
| Same manifest | 2.48 → 1.33 ms | 0.30 → 0.26 MiB | 61.72 → 61.82 MiB |
| Changed manifest | 246.86 → 134.72 ms | 116.63 → 1.14 MiB | 189.74 → 62.04 MiB |

[All 24 runs](Evidence/android-payload-2026-12.csv) used fresh instrumentation processes, four pairs per scenario. An arm64 NDK build with `-O3` included both versions of the extraction code, staged file writes and SDL3. A custom SDL stream read APK entries via Android's `AAssetManager` without launching the graphical activity. The test APK included both manifests and a DEFLATE-compressed 64 MiB synthetic bundle. In block *i* of 64 KiB, byte *j* was (*i* + *j*) modulo 256. The updated manifest changed one short text file and removed another. Both versions read the full bundle on update. An unchanged installation read only the 54-byte manifest.

The timer surrounded extraction. A separate thread sampled `smaps_rollup` at roughly 4 ms intervals. PSS increases subtract each process's initial value and may miss short peaks. The process high-water mark came from `getrusage` before verifying all blocks, text and removal. All runs passed verification. Clean extraction ranged from 192–465 ms before and 99–301 ms after. The median fell 56%, with overlapping ranges. Update time fell 45%, from 232–282 ms to 127–174 ms. The unchanged timing is noisy. Separate native tests exercise short reads, truncation, failed writes or closes and marker recovery. Two installed APK versions, device storage exhaustion, physical disk writes and time to first frame still need a player test.

## Web pack cache

The single-threaded player now defaults to a 64 MiB soft limit. The limit covers downloaded JavaScript pack buffers. It can be raised or disabled with `assetPackCacheMiB`.

| Checkpoint | Live buffers before → after | Cumulative HTTP requests before → after |
|---|---:|---:|
| Levels 1, 4 and 8 | 8, 32, 64 → 8, 32, 64 MiB | 1, 4, 8 → 1, 4, 8 |
| Level 16 | 128 → 64 MiB | 16 → 16 |
| Walk back to the first level | 128 → 64 MiB | 16 → 24 |
| Hold the first ten levels together | 128 → 80 MiB | 16 → 26 |
| Keep only level ten for 61 ticks | 128 → 64 MiB | 16 → 26 |

[Five pairs of browser runs](Evidence/web-pack-cache-2026-12.csv) used a fresh page per variant in headless Chrome 159.0.8154.113 on Windows with a Ryzen 9 7900X. The Web builder staged 16 levels with one 8 MiB synthetic material texture each. A loopback server returned the packs with `Cache-Control: no-store`. The real loader ran with a minimal filesystem adapter. Each step waited for scene readiness, supplied live scene names to the trim hooks and checked bytes from each active file. Weak references to response buffers were checked after three garbage collections across separate tasks at each checkpoint. No synchronous XHR occurred. The largest observed JavaScript trim took 0.2 ms.

Memory after the forward pass halved. Both variants downloaded 128 MiB on the way out. Forward wait times of 362.1 and 343.3 ms varied between runs. Across the whole route, payload traffic increased from 128 to 208 MiB and median cumulative pack wait rose from 362.1 to 557.9 ms. HTTP caching and the pattern of level revisits will affect this cost. The C++ integration compiled with Emscripten 5.0.6. Browser RSS, Wasm heap, GPU allocations and frame times in a complete export remain unmeasured.

## Scene cleanup

Windows x64 Release on a Ryzen 9 7900X. Five process pairs per test timed only the main-thread purge, excluding setup, file loading and verification.

| Workload | Before | After | Change |
|---|---:|---:|---:|
| 100 clips | 7.97 ms | 0.165 ms | −97.9% |
| 1,000 clips | 80.19 ms | 1.54 ms | −98.1% |
| 5,000 clips | 478.06 ms | 8.60 ms | −98.2% |
| 500 textures | 20.24 ms | 0.53 ms | −97.4% |
| 500 textures, one retained | 19.99 ms | 19.81 ms | Inconclusive |

The [audio runs](Evidence/audio-purge-2026-12.csv) used offline miniaudio with mono 48 kHz, 16-bit WAVs of 64 frames each. Each clip had an absolute Windows path and a forward-slash alias, with a registered built-in asset ID. Each process ran all three sizes in order and checked the number released. No clips were playing or retained. The old loop visited two raw keys per remaining clip for each removal. For 5,000 clips that implies 25,005,000 key visits versus 10,000 in one pass. These are counts derived from the fixture and loops. Reclaiming a batch now detaches all affected voices before unregistering the clips and releasing their PCM.

The [texture runs](Evidence/texture-purge-2026-12.csv) used 500 distinct 16 × 16 PNG files on a Radeon RX 7800 XT with D3D12 in the background application test. Each process first released all 500, then reloaded and retained one. The test checked each handle, released the survivor and verified a subsequent asynchronous texture readback on the GPU.

Both purges skip path-to-ID resolution for retention when no explicit asset holds exist. With one hold, the texture test still spent about 20 ms checking candidates and freeing 499 textures. Audio timings include both changes and do not isolate the effect of batching alone. Peak frame time during a full scene transition remains to be measured.
