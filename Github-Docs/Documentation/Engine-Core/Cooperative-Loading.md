# Cooperative loading and spike capture

The asynchronous loader separates file preparation from main-thread publication.
Its budgets are cooperative: they limit when another unit starts, not how long an
individual driver call, component loader or user callback can take.

On Web builds without threads, each pump can start several small asset decodes.
After the first decode it uses the average cost so far in that pump to estimate
whether another fits. The publication count limit still applies. A single large
decode can overrun the budget. The [native scheduling experiment](Loading-and-Tools-Measurements-2026-12.md#cooperative-texture-loading)
measures this trade-off separately from browser frame timing.

Pending observer checks now use a per-work counter. The
[14 November CPU measurements](Remaining-Bottleneck-Measurements.md#pending-asset-queue)
describe its queue-management benefit separately from decode/upload latency.

## Texture publication

`AssetLoader::Pump(milliseconds, maxPublications)` advances publication **steps**
until the budget is spent: at least one step, at most `maxPublications`. An asset
keeps advancing within one pump (a 4096² texture's 1 MiB transfers no longer need
one frame each). Without arguments, `Pump` uses the frame budget from
`AssetLoader::SetFrameBudget` (2 ms by default) and no step limit. Up to half the
CPU threads (2–8) decode assets at once, and a loading scene keeps up to 64 asset
requests in flight. While the editor's startup splash covers the window, the asset
and scene budgets rise to 24 ms per frame and 4096 entities, then return to their
previous values. A texture progresses through:

1. Worker-side file decoding and metadata preparation.
2. Main-thread creation of a private texture.
3. Row transfers of at most 1 MiB, or one complete row if a row exceeds that size.
4. Mipmap completion. The asset loader always requests a full mip chain when the backend has a mip
   pipeline; the import `filter` selects only the sampler, so a texture asset has no no-mip path.
5. Registration of the complete texture in `TextureManager`.

No consumer handle exposes the partial texture. A valid existing cache entry is
reused. The prepared image and private GPU object remain owned by the pending
work until publication, cancellation or failure. Source, metadata and project
identity are revalidated before every publication step. Releasing the last
observer or cancelling it makes the unpublished resource eligible for cleanup
on the next pump; shutdown joins preparation work before releasing its state.

`Texture2D::CreateForUpload`, `UploadRows` and `FinishUpload` implement the resource
side. `PublishUploadedTexture` rejects incomplete resources and preserves their
source path for subsequent image-data access. This does not turn asynchronous
GPU validation errors into a synchronous upload-success guarantee.

Allocation, one transfer call, mip generation and publication bookkeeping remain
indivisible. Other asset types retain their existing publication behavior.
Splitting a large texture can increase load latency across many frames; the
1 MiB bound is a byte bound, not a maximum number of milliseconds.

## Scene and prefab construction

A pending scene is unpublished and suspended while it is materialized. A prefab
instance now retains explicit preparation, entity, parent-link and fixup state.
Individual entities and parent links consume separate batch units. Reference
remapping scopes are entered only during a step; none survives a frame boundary.
Instance fixups run after all its entities exist, preserving forward references
and stable child identities. Progress counts actual materialized entities and
expands its total when a prefab reveals additional children.

Cancellation or materialization failure discards the staged scene. Existing
loaded scenes remain available until the established activation/commit path
succeeds. Header processing checks the deadline before beginning entity work.

Template/variant preparation, a single entity's component deserialization,
instance fixups/identity pinning, final hierarchy setup, runtime initialization,
user callbacks and old-scene teardown remain indivisible. This change does not
add general world streaming or preempt user code.

## Loading capture

Open the Profiler's **Loading capture**, enable capture, clear the previous run,
perform one workload and choose **Copy capture CSV**. Capture is explicitly
opt-in and independent of the normal profiler's Play/panel/sample-rate gates.
Native callers can use `LoadingDiagnostics::SetEnabled`, `Reset` and `Snapshot`.

The bounded collector stores at most 64 phase names and the most recent 4096
durations per phase. P95/P99 use the nearest rank in that window. Calls, units,
total time, maximum and over-budget counts span the whole capture since Reset.
Budget warnings for positive budgets are throttled per phase; samples are not.
Units mean bytes for texture transfers and entity/callback counts for their
corresponding phases, not a common unit across the table.

`Frame.Interval` records the raw frame interval before fixed-step substitution,
long-frame reset or VSync snapping. `Assets.Decode` records worker preparation;
texture allocation/transfer/mips and publication have separate phases. Scene
preparation, materialization, prefab steps, activation, individual Awake/lifecycle/
destroy callbacks and entity release are also separated.

All durations are **CPU wall time**, including any time blocked in a driver call.
Nested phases overlap; adding their totals double-counts work. Keep GPU timer captures separate.
`Assets.TextureTransferGpuDone` and `Assets.TextureMipsGpuDone` are the exception: they run from
the transfer or mip call until the queue reports everything submitted so far as done, observed at
the next end-of-frame event poll. They are an upper bound that includes earlier queued frame work,
not the copy's own GPU time.

In Development builds the console command `loading.capture on|off|reset|save <folder>` does the
same without the editor, for automated runtime runs: `save` writes `loading-phases.csv` (the
statistics above) and `loading-samples.csv` (`phase,index,ms`: each phase's last 4096 durations,
oldest first, including the raw `Frame.Interval`).

## Reproducible acceptance protocol

Use a matching freshly built engine/editor and record build identity, CPU/GPU,
driver/backend, VSync/frame cap, cold/warm caches, input sizes and both budgets.
Capture each case separately, repeating it at least 30 times and keeping the CSV:

| Case | Input and primary observations |
|---|---|
| Large texture | A texture larger than one transfer chunk, with/without mipmaps; decode, allocation, transfer, mips, publication and frame intervals. |
| Many small assets | Fixed input set and request order; decode/publication/pump overhead and aggregate frame intervals. |
| Large prefab | Fixed wide/deep tree with forward entity references; preparation, per-entity/parent work and fixups. |
| Many lifecycle callbacks | Fixed callback count and deterministic work; individual callback, activation and frame intervals. |
| Scene teardown | Fixed loaded scene/component count; destroy callbacks, entity release and frame intervals. |

Report P95/P99, maximum block and over-budget counts per case and phase. Compare
the dominant measured phases before proposing further splitting. Include cancel,
mid-transfer failure, project switch and failed scene activation runs separately.

## Verification on 2026-11-14

The focused native runner passed **22 cases / 3467 assertions**. Its fixtures
include a 251-entity prefab with forward references and one-entity batches,
cancellation/error disposal, 512 lifecycle participants, 20,000-entity release,
small-asset asynchronous loading and bounded concurrent percentile collection.
The Null-backend resource run passed **3 cases / 80 assertions**, including five
transfers for a 1024×1025 RGBA image, cache invisibility, cancellation, source
invalidation/deletion and simulated backend unavailability after a partial transfer.

These are source-built focused tests with remaining dependencies from the
existing engine DLL, not a full matching editor build. Physics2D is disabled in
that runner. See [probe instructions](../../../Tests/Loading-Resource-Probe/README.md).

The full build's metadata gate cannot read `.git/modules/External/ImGuizmo`
(`Permission denied`). D3D12 device creation fails while loading
`d3dcompiler_47.dll` with Windows Error 87; Vulkan cannot load `vulkan-1.dll`
(Error 87). Null validates resource commands/lifetimes but executes no rendering. The
[7 December run](#real-gpu-measurements-on-2026-12-07) resolved the Error 87 and
covers the real devices.

### Windows editor scene activation

On 26 November 2026 four 801-entity prefabs were loaded through the real SceneManager in the Windows D3D12 Release editor. In three single-load attempts the driver requested cancellation at frame boundaries after observing prefab entity construction, parent linking, and the first completed fixup respectively. A fourth attempt failed on a duplicate persistent ID. First stayed active, no staged scene became visible and none of its scripts started in these four attempts. A successful additive retry produced 3,204 entities and 3,200 parent links over 53 creating-entity progress notifications. Keyboard input reached the driver during loading. All four prefab scripts started after publication. In the final local trace the longest prefab preparation, fixup and materialization pump were 0.75, 1.77 and 2.35 ms respectively. Releasing the failed staged scene took 1.00 ms. These single-run figures describe the fixture. The repeated workloads follow below.

## Real-GPU measurements on 2026-12-07

Build `2026.1.0-beta.1+e69530a095bd.dev.engine.dirty.18c507cadcc1`, Windows x64 Release runtime,
Ryzen 9 7900X, Radeon RX 7800 XT (driver 32.0.32029.2010), Dawn on Direct3D 12, VSync on at 144 Hz,
asset pump 2 ms with one publication step per frame, scene budget 2 ms. Each case ran in its own
runtime process, 30 repetitions, the first cold. Other processes were running on the machine, so
the figures describe this host, not a reference. Inputs, raw samples, CSVs, the fixture generator
and the driver are in the
[evidence archive](Evidence/loading-gpu-windows-x64-2026-12-07.zip).

| Case | Per repetition (cold / warm median) | Largest main-thread block | Over budget |
|---|---|---|---|
| 4096² texture (64 transfers) | 517 / 524 ms, 75 frames | `TextureAllocate` 3.5 ms (P95 3.5) | 30/30 allocations |
| 100 small textures | 2.84 s / 2.83 s, 402 frames | issuing 100 `LoadAsync` calls: 37–42 ms in one frame | — (outside the loader phases) |
| 2,001-entity prefab | 491 / 281 ms, 40 frames | cold first `Scene.Pump` 189 ms; `PrefabFixups` 10.8 ms every repetition | 30/30 fixups |
| 2,000 lifecycle scripts | 185 / 149 ms, 21 frames | `Scene.Activation` 16.4 ms cold, 3.5–4.3 ms warm | 30/30 activations |
| 20,000-entity teardown | 1.22 s / 1.18 s, 169 frames | `Scene.Release` 6.8 ms (P95), 9.1 ms max; `Scene.Finalize` 5.0 ms on load | 30/30 releases |

- **Worker versus main thread:** PNG decoding of the large texture took about 51 ms on a worker
  (`Assets.Decode`), the 20,000-entity scene file about 58 ms (`Scene.PrepareWorker`); neither blocks
  a frame. A 1 MiB transfer costs at most 0.21 ms of main-thread time (P99 0.09 ms).
- **GPU:** `TextureTransferGpuDone` and `TextureMipsGpuDone` sit at 13.8–14.4 ms, about two frame
  intervals. With VSync, that is the depth of queued frames, so the copies' own GPU time is below
  what this upper bound resolves.
- **Frames:** `Frame.Interval` P95 was 7.2–7.4 ms in every case. The 40 ms frames of the small-asset
  case occur once per repetition, with no garbage collection, and match the request loop's time.
  The cold 189 ms prefab pump is not covered by any of its sub-phases (preparation ≤ 3.2 ms,
  materialization ≤ 11 ms). The pump's completion callback into C# is not instrumented, so this
  capture cannot attribute it.

Next optimizations, by measured cost: make `LoadAsync` requests cheaper or spread them across
frames (about 0.4 ms each); split prefab instance fixups; instrument the remaining `Scene.Pump`
sections before changing cold prefab loading; and move texture allocation off the critical frame.
Cheap texture steps now share a pump (8 December); the figures above predate that change.

**Resource cases on real devices:** with the DLL preloading that `WebGPUApi` performs, the
[focused probe](../../../Tests/Loading-Resource-Probe/README.md) now creates real devices. On
D3D12 (86 assertions) and Vulkan (AMD driver 26.11.2, 86 assertions) the three resource cases
passed: chunked publication with cancellation, partial transfers interrupted by cache invalidation,
source deletion, an unavailable backend or a project switch, and mixed-script fonts. In every
interrupted case nothing was published and no backend error remained. A real device loss is
covered [since 2026-12-08](#device-loss-during-texture-publication-2026-12-08).

**Visible result:** an additive scene with two 4096² sprites, one imported with `Bilinear`
(mipmapped) and one with `Point`, rendered completely in the editor's play view. In the same
region the point-sampled checker kept a higher contrast (standard deviation 95.5 versus 79.7), so
the import metadata reached the sampler.

## Device loss during texture publication (2026-12-08)

`WebGPUBackend::ForceDeviceLoss` causes a real Dawn device loss (`wgpu::Device::ForceLoss`) on the
engine's own device; `WebGPUBackend::IsDeviceLost` polls the device's lost future. The GPU doctest
`GPU device loss during a chunked texture upload publishes nothing partial`
(`Tests/Funke-Engine-Tests/src/TextureDeviceLossTests.cpp`) publishes a small texture, starts a
1024×1025 texture (five 1 MiB transfers), stops it after the first transfer, forces the loss and
keeps pumping. Run it with `FUNKE_TEST_RENDER_GPU=1` and `FUNKE_TEST_GPU_BACKEND=Direct3D12` or
`Vulkan`. On the RX 7800 XT both backends passed (30 assertions each).

- **Before the fix:** after a loss Dawn turns every `WriteTexture` and mip pass into a silent no-op
  and reports no error. The loader therefore "finished" the four missing transfers and published
  the never-completed texture as `Success`; loads started later published textures that were never
  written.
- **Now:** `Texture2D::CreateForUpload`, `UploadRows` and `FinishUpload` fail on a lost device, and
  the loader checks the device before every texture step. The pending load ends as `Failed`
  ("GPU device was lost during the texture upload"), no transfer runs after the loss, no cache entry
  is created, and the private texture is released in the same pump (the live GPU texture count
  returns to its value before the load). Loads started after the loss fail the same way.
- **Existing cache entries:** the engine does not recreate a lost device. Entries published before
  the loss keep their handle, `Texture2D` object, GPU view and path lookup, and can still be
  unloaded. Their GPU memory belongs to the lost device, though, so neither old nor new textures can
  be drawn or read back until the application restarts. "Intact" means consistent bookkeeping, not
  renderable content.
- **Not covered:** device recreation with re-upload of the cache. Driver-initiated losses (TDR,
  adapter removal) reach the same Dawn lost state but were not triggered from outside.

## Platforms without threads (Web), 2026-12-09

Browser builds have no worker threads. Until now, asynchronous scene and asset loading failed there ("requires thread support"). The same operation IDs, progress, cancellation and failure rules now apply, with the worker steps run cooperatively on the main thread:

| Step | With threads | Without threads |
|---|---|---|
| Scene file parse | Worker | Deferred to the next pump, then run on the main thread: one scene load's files per pump |
| Prefab preparation | Worker | The same, one batch of the scene's pending prefabs per pump |
| Asset decode (texture, audio, font, mesh) | Up to the worker limit in parallel | One asset per pump on the main thread |
| Entity construction, texture upload, activation | Cooperative batches (unchanged) | Unchanged |

The frame loop runs between those steps, so the page stays responsive, but nothing is preempted: one large scene file, prefab batch or image blocks for its own parse or decode time. No frame-time figure is claimed for Web.

Checked in headless Chrome 158 on a real export without threads (`scripts/dev/WebSmoke.ps1`, case `async-loading`): a 300-entity additive scene loaded over 9 frames with all progress phases reported, `AssetManager.LoadAsync<Texture>` succeeded, a missing scene returned null with the loaded scenes intact, a cancelled load was reported as cancelled and activated nothing, and `PreloadSceneAsync` followed by `ActivateAsync` worked. A game streaming 36 additive chunk scenes through `Funke.WorldStreaming` ran with the same counts as on Windows. Desktop behavior is unchanged (39 async and scene-loading engine tests pass).
