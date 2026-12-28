# Loading, physics and tools on Windows, 26 December 2026

Windows x64 Release on a Ryzen 9 7900X, Radeon RX 7800 XT, D3D12 for graphical tests.
The baseline and candidates were local builds from the working tree at `39f6a483dbb6`.
The engine was already modified. Each comparison used separate copies of the binaries,
alternating which ran first in successive pairs. All times are milliseconds, measured
with a monotonic clock. The [run data](Evidence/loading-and-tools-2026-12.csv) gives
the individual observations behind the medians. Disk caches were not flushed.
Treat small differences with overlapping ranges as inconclusive.

## Disabled 3D bodies

A scalar or batch runtime call on a disabled owner no longer tries to synchronize the
entire physics world. The guard applies immediately, even while the old Jolt record
still exists. New eligible bodies can still trigger synchronization before the next step.
The 2D and character controller bindings use their own state without this recovery path.

The same test executable ran against both engine DLLs. A detached scene held 1,024
active dynamic boxes and 32 disabled ones. Each of six processes per variant took
the median of 60 iterations after five warmups. The timed calls used
`PhysicsWorld3D::EnsureBody`, without script dispatch.

| Work per iteration | Before | After |
| --- | ---: | ---: |
| Normal sync and 32 disabled queries | 1.2523 | 0.0377 |
| Normal sync and 32 active queries | 0.03810 | 0.03765 |
| 100,000 active queries alone | 0.33335 | 0.51518 |

Checking for newly disabled entities costs about 1.82 ns per isolated active query.
The normal active workload stayed within measurement noise. The first row saves
1.215 ms per iteration in this scene. These measurements do not predict a game's frame rate.

## Missing asset references

Nested `SceneSerializer::PrefabReadScope` instances on one thread share a recovery
scan while the registry generation and build remain unchanged. A skipped miss does
not populate the global negative cache. End the outer read or explicitly mark the
registry dirty to see assets written after its scan. Independent lookups retain their
existing recovery behavior. Immutable exports keep their authoritative index.

Four process pairs loaded 10,000 prefab paths with distinct GUID sidecars.
After `AssetRegistry::Sync`, each case used a fresh scope and different IDs.
Queries alternated `ResolvePath` and `GetKind`, starting with the former.
The rebuild counts come from `GetRebuildCount` deltas.

| Query pattern | Before | After | Rebuilds before → after |
| --- | ---: | ---: | ---: |
| 100 hits | 2.753 | 2.761 | 0 → 0 |
| Same missing ID 100 times | 58.84 | 58.95 | 1 → 1 |
| 100 distinct missing IDs | 5,301.74 | 54.58 | 100 → 1 |
| One new miss | 51.87 | 53.96 | 1 → 1 |

The gain requires multiple distinct misses per read. A single miss was about 2 ms slower
in this sample. The test measures registry work only, excluding scene materialization.

## CLI validation

The validator shares one sorted project asset inventory across metadata, shaders,
materials, animations and serialized assets. Shader diagnostics still run concurrently.
The localization directory and separate native source roots retain their own checks.

Each sample timed a new `funke validate --project <dir> --json` process through exit,
including output collection. One pair warmed each size before six measured pairs.
The fixture used `Tests/Fixtures/BoltOnlyPlayer/project.json` with JSON serialization,
an empty Movement scene with metadata and 100 one-byte text files per folder with
unique GUID sidecars. Every process returned zero with no issues.

| Extra assets | Before | After | Time saved |
| ---: | ---: | ---: | ---: |
| 0 | 119.62 | 117.80 | Within noise |
| 500 | 200.28 | 171.75 | 14.2% |
| 5,000 | 972.42 | 607.91 | 37.5% |

## Project panel

For delivered file changes the editor checks affected parent folders against disk
and the existing tree. Unknown or missing folders still trigger a full scan.
The visible list, search and preview invalidation still run. Manual refresh always
scans. A directory-only edit that emits no watched file path can require manual refresh.

Four background editor smoke runs per variant used 10,000 text files, their sidecars,
100 data folders and a separate one-pixel PNG. Each process replaced the PNG 12 times
and timed `ReloadAssets` after the file copy. The first two calls warmed the path.
The rename measurement averages a rename and its reversal. Import created 500 JSON
files with metadata in a new directory and delivered their paths in one callback.
Tree membership was checked after the rename and import.

| Callback | Before | After |
| --- | ---: | ---: |
| Replace one PNG, median of ten calls per run | 25.22 | 0.576 |
| Rename a folder | 34.55 | 35.86 |
| Import into a new folder | 132.05 | 134.35 |

Only the replacement shows a clear gain. These times exclude watcher latency,
background preview work and the next paint.

## Cooperative texture loading

For this experiment only, a Windows build selected the deferred branch of
`AssetLoader::Pump` in both DLLs. Five background editor process pairs used the
real native PNG decoder and D3D12 uploads. Each queued 500 separate local 16×16
RGBA PNGs, kept up to 64 requests outstanding, then loaded one 2,048×2,048 PNG.
All requests had to succeed. Every pump used 2 ms and the default count limit.
Total time includes submitting requests, polling results and releasing handles.
There was no rendering or waiting between calls. Each p99 is the nearest-rank
percentile in one process, followed by the median across processes.

| 500 small textures | Before | After |
| --- | ---: | ---: |
| Pump calls | 501 | 252 |
| Total elapsed, back-to-back calls | 515.97 | 517.46 |
| p99 per pump | 1.038 | 1.972 |
| Maximum per pump, median across runs | 1.508 | 2.060 |

Simply checking the deadline before starting each asset reduced the median count
to 168 in a separate trial, but p99 reached 2.74 ms. The retained version estimates
whether another decode fits from elapsed time per decode so far in this pump.
It saves 249 scheduling turns at the cost of longer individual calls. It does
not reduce total CPU work. Two of five runs still exceeded 2 ms at p99.
The large image required five calls in both versions, with the longest call
at 10.04 and 10.26 ms respectively. Individual decodes still cannot yield.

Browser timings, network fetch, WebGPU driver behavior, prefab preparation,
time to scene readiness and actual frame pacing remain unmeasured by this experiment.

## Web pack reads

Chrome 159.0.8154.113 ran the published JavaScript loader against a loopback
HTTP server. The Web builder staged a 2 MiB byte pattern as a deferred material
texture for Play. The test mounted it with a minimal filesystem adapter, read
all bytes through the real stream handler and verified each byte. There was no
image decoding or Wasm runtime. Each page used a fresh URL and no-store
responses. The server delayed the pack response by 20 or 150 ms. One warmup
pair preceded six alternating pairs. [Browser run data](Evidence/web-pack-reads-2026-12.csv)
includes the time to the second animation callback after drawing a canvas marker.
That timing is a responsiveness check, not a game's first visible frame.

| Read path | HTTP requests | Blocking read at 20 ms | Blocking read at 150 ms |
| --- | ---: | ---: | ---: |
| Direct synchronous read | 1 → 1 | 37.10 → 36.85 | 166.40 → 168.40 |
| Async request and sync read in the same JavaScript turn | 2 → 1 | 57.05 → 35.85 | 317.05 → 166.45 |
| Sync read 5 ms after starting fetch | 2 → 2 | 50.50 → 51.05 | 312.70 → 311.70 |
| Read after scene preload | 1 → 1 | 0.30 → 0.30 | 0.30 → 0.30 |

The loader yields to the microtask queue before starting a fetch. If the synchronous
read already supplied the pack, no fetch is needed. A late response cannot replace
those bytes. A synchronous read still blocks and may duplicate an already active
request. A completed preload avoided synchronous HTTP in all trials.

## Large selections in Funke.UI

The asset grid and graph visit each candidate once. A temporary bit per index
records the selection at the start of an additive gesture. The selection vector
still determines the order. The dopesheet and curve editor index selected keys
by track and original key number. This lets a curve remap the selection when
dragged keys are sorted. Empty and single selections need no bit storage.

The same headless C++ host drove both Windows Release package DLLs. It sent
pointer and scroll events to the controls and built widget trees without GPU
rendering. Four alternating pairs measured 35 iterations after five warmups at
100, 1,000 and 10,000 items. For each column below the result is the median
of four process statistics. The [full results](Evidence/ui-selection-2026-12.csv)
use **microseconds**. The table uses **milliseconds** for 10,000 items.

| Work | Median before → after | p95 before → after |
| --- | ---: | ---: |
| Asset grid, move box over all tiles | 2.363 → 0.024 | 2.429 → 0.048 |
| Asset grid, scroll during box selection | 2.329 → 0.024 | 2.425 → 0.049 |
| Asset grid, Shift from first to last | 2.297 → 0.009 | 2.335 → 0.009 |
| Asset grid, Ctrl box with two existing selections | 2.302 → 0.029 | 2.339 → 0.050 |
| Node graph, move box over all nodes | 2.316 → 0.026 | 2.373 → 0.030 |
| Dopesheet, release box over one row | 14.302 → 0.043 | 14.843 → 0.046 |
| Dopesheet, build one fully selected track | 19.123 → 4.712 | 19.415 → 4.770 |
| Curve editor, build one fully selected curve | 24.984 → 5.991 | 26.383 → 6.123 |

Building either animation control with 100 keys changed by less than 2%.
The advantage grows with selection size. The native kit tests cover additive
selection order, range anchors, event callbacks and sorting after a drag.
