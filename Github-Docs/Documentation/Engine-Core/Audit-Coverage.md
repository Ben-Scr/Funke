# Engine audit coverage

27 December 2026 · Windows x64 · `0ca57efc` with local changes

All **16 findings** from the [latest audit](#verification-of-bug-094-through-bug-109) are closed (2 P1, 10 P2 and 4 P3). The matrix records the evidence for each area and the remaining checks.

## How to read the matrix

The [inventory script](../../../scripts/dev/audit_engine.py) scanned **2,773 files across 56 areas** and flagged **20,889 lines**. Each file has one primary area. The scanner counts a line once even if several patterns match. Review was selective. A hit is a lead. A zero means the search patterns did not match. Neither is a quality score.

A reproduced failure takes precedence over passing checks in the same column. Otherwise each cell describes the strongest evidence for one sampled behavior. **F** means a failure reproduced in a focused probe, **T** a relevant automated test passed, **R** a source path was traced and **–** no separate check was recorded for that risk. A related test can cover general functionality without exercising any of these five risks. Read the evidence column before drawing conclusions about a host, backend or platform.

- **Bounds** covers numbers, sizes, coordinates and empty inputs.
- **Life** covers ownership, destruction, cancellation and reload.
- **Parallel** covers workers, ordering and concurrency.
- **Data** covers persistence, parsing, compatibility and cross-system transfers.
- **Target** covers platform, host and build variations.

Evidence labels refer to executed test groups. **E** and **D** identify the file stem before `Tests.cpp` in the [engine](../../../Tests/Funke-Engine-Tests/src/) and [editor](../../../Tests/Funke-Editor-Tests/src/) suites. **M** identifies a [managed](../../../Tests/Funke-ScriptCore-Tests/) test class before `Tests`. **P** names a [Python check](../../../scripts/ci/) between `test_` and `.py`. **UI** and **SDK** are the separate opt-in runs below. The Findings column links open failures to the backlog.

The fingerprint is the first 12 hexadecimal characters of each area's SHA-256 over sorted records of area, path and file digest. CRLF is normalized to LF. This snapshot includes work in progress. The source inventory and test results are separate records. A later source edit or a matching fingerprint alone says nothing about which binary was executed.

## Engine services and content

| Area | Files | Hits | Fingerprint | Bounds | Life | Parallel | Data | Target | Evidence | Next check | Findings |
| --- | ---: | ---: | --- | :---: | :---: | :---: | :---: | :---: | --- | --- | --- |
| Core | 72 | 382 | 6ec98e044bac | – | T | R | – | – | E ApplicationLifecycle, shutdown in a child process. Reviewed nested Event locks. | Stop during pending app callbacks. | – |
| Input | 38 | 11 | 595af6330a7b | – | T | – | – | – | E Event, nested dispatch. Traced focus changes and controller removal through Window and Input. | Unplug a controller during focus loss. | – |
| Jobs | 9 | 31 | dc8ec93a8e5e | – | T | T | – | – | E Job, completion releases captures and workload switches gate parallel work. | Race shutdown with queued continuations. | – |
| Memory | 8 | 25 | 72a00271c767 | T | T | – | – | – | E Arena, allocation from an empty arena. | Fail a frame allocation during scene teardown. | – |
| Diagnostics | 32 | 160 | e2db1df579ea | – | T | T | – | – | E ProfilerThreadLifecycle, heap release after short jobs. | Rotate logs during process shutdown. | – |
| Math | 21 | 9 | 6cff2c7b2489 | T | – | – | – | – | E VectorMath and a native probe returned finite midpoints for opposite large values and preserved small and large 2D directions. | Compare subnormal inputs across supported compiler settings. | – |
| Storage | 26 | 245 | 8136eec773c5 | – | – | – | T | T | E GraphicsAssetRegression covered an external replacement before a move, with and without metadata. Occupied targets stayed intact. | Repeat across volumes with delayed watcher events. | – |
| Project | 25 | 409 | 91db72ebee63 | – | – | – | T | T | E GraphicsAssetRegression retained default profiles in a Unicode directory. Reviewed project font and fallback ID parsing. | Load malformed fallback IDs from a read-only project. | – |
| Assets | 13 | 212 | 2fc173ba8344 | – | T | T | T | – | Immediate lookup and a full sync kept the replacement and original GUIDs distinct. A rename also preserved GUID 30303. | Restart the editor with both assets and recheck reverse lookup. | – |
| Packages | 46 | 642 | b0ebfc0ef4b1 | – | T | – | T | – | P cli_backlog blocked reference writes, retried installation and removed Probe.Demo while retaining Probe.Demo.Extra and unrelated files. | Repeat with a locked manifest and several build configurations. | – |
| Scene | 98 | 1601 | ee16c786e472 | – | T | – | T | – | E EntityDestruction and E SceneManagerAsync, cancellation, lifecycle order and nested preload dependencies. | Destroy parents during additive scene unload. | – |
| SceneIO | 18 | 722 | 758049d1366b | – | – | – | T | – | D SceneRecovery and an isolated probe rejected a null entity and duplicate IDs before replacing the scene. Valid copies loaded. | Compare valid and truncated binary recovery files. | – |
| Localization | 10 | 87 | eb270e1ecb5d | – | T | – | T | – | E GameLocalization covered clearing and restoring a key, replacing a renderer and preserving a script override on unchanged frames. | Repeat with a live script reload during Play. | – |
| Animation | 23 | 260 | 9760ec9239d4 | – | T | – | T | – | E GraphicsAssetRegression. Invalid state and blend-motion references loaded as unset. A valid clip survived a save and reload. | Reload edited controllers during a running transition. | – |
| Audio | 24 | 84 | 708747de678f | – | T | – | – | R | E AudioStream, absent device. Traced path lookup and raw handle eviction. | Unplug a device with a looping stream. | – |
| Video | 11 | 42 | 6fb53b7e00bb | – | T | R | – | – | E VideoDecoder, seek and audio-only cases. Traced pending upload and worker seek. | Seek while paused across native and browser decoders. | – |
| Physics2D | 40 | 125 | 0d953370dfc9 | T | T | – | – | – | E Physics2DJoint and E Physics2DCompound, concave decomposition, transfer between owners, mass overrides and sensor attachment. | Rebuild a scaled collider while contacts are active. | – |
| Physics3D | 16 | 106 | e5cf0aac25cf | T | – | – | – | – | E Physics3DQuery, thin-wall casts. Compared capsule dimensions with debug drawing. | Change signed scale under a live joint. | – |

## Rendering and UI

| Area | Files | Hits | Fingerprint | Bounds | Life | Parallel | Data | Target | Evidence | Next check | Findings |
| --- | ---: | ---: | --- | :---: | :---: | :---: | :---: | :---: | --- | --- | --- |
| Cameras | 15 | 39 | 4358a48b8fbe | – | T | – | – | – | E CameraFollowRig, target loss and replacement. | Change view size during camera handoff. | – |
| Canvas | 54 | 186 | f68e1c91b4a8 | – | T | – | – | – | E UIMultiTouch, primary finger lifetime. | Destroy the pressed widget between two touches. | – |
| Import | 22 | 157 | ffeeb3e34f95 | – | – | T | – | – | E TextureDecodeAsync, parallel orientation and alpha. | Cancel a large mesh import during project close. | – |
| GPU | 40 | 105 | 22b27aa5fcd1 | – | T | – | – | – | E GpuTimer, callback after destruction without a device. | Recover a physical device after surface loss. | – |
| Render2D | 44 | 198 | 4de08e02ba78 | T | – | – | – | – | E MeshRenderer2D passed in the rebuilt engine. Reviewed the GPU timer setup separately. | Read back mirrored sprites with clipping on hardware. | – |
| Render3D | 38 | 191 | beb95abc05bb | T | – | – | – | – | E Rendering3D passed in the rebuilt engine. Live draw timing remains unverified. | Compare cached draws during an origin shift. | – |
| Shaders | 35 | 242 | d4c06d263d03 | – | – | – | T | T | E CustomShader and E GraphicsAssetRegression. Material reads reject partial shader IDs and invalid texture IDs. A full-width ID survives. | Recompile a changed shader on Metal and Vulkan. | – |
| Particles | 14 | 44 | 3b4daf30a814 | – | T | T | – | – | E ParticleSystem3D, serial vs parallel expiry and emission. | Compare CPU and GPU expiry after emitter destruction. | – |
| NativeUI | 25 | 314 | ae8b0bde1bc0 | – | – | – | – | – | UI bridge, camera views, file drops, code editor, control batches, duplicate keys and layers. | Drive keyboard focus through native popups at two scales. | – |
| Widgets | 51 | 225 | b579124358b4 | T | T | – | T | – | UI checked ripple deletion and drag trims with and without a locked neighbour. Carousel events matched Index across loop boundaries. | Change a lock during a drag and resize a looping page list mid-turn. | – |

## Script runtimes and tools

| Area | Files | Hits | Fingerprint | Bounds | Life | Parallel | Data | Target | Evidence | Next check | Findings |
| --- | ---: | ---: | --- | :---: | :---: | :---: | :---: | :---: | --- | --- | --- |
| Interop | 72 | 315 | 9762a4066ab7 | – | T | – | T | – | E SceneIsolation checked stale 2D handles. P binding_contract passed again after the position call signatures changed. The new native and managed pair was not run together. | Run a rebuilt native host with matching managed and Bolt bindings. | – |
| Managed | 8 | 70 | f5969b20d090 | – | T | – | – | T | M ScriptAssemblyReload, discarded preflight. E ScriptCoreArtifact, local discovery. | Swap the active assembly during a pending load. | – |
| Native | 14 | 97 | 62818c7e5b84 | – | T | – | – | – | E NativeScriptFault, throwing update and retry. | Unload a native extension with outstanding callbacks. | – |
| CSharp | 158 | 549 | 13911696847c | T | T | T | – | – | M JobDispatch covered teardown. The focused run checked position access, camera helpers and spawning after binding changes. | Check position access across scene unloads with a rebuilt native host. | – |
| CSMath | 39 | 114 | 9be8c48baf29 | T | – | – | T | – | M Math and a Release probe checked tiny and very long 2D steps against 3D and compared large rotations with reduced angles. | Check non-axial rotations near half-turn boundaries. | – |
| Bolt | 248 | 454 | b55499029354 | T | – | T | – | – | SDK checked both angle units and interpolation. Standalone Debug and LLVM Release returned 32 degrees for the stored float nearest 1e11. | Compare both backends close to the half-turn boundary. | – |
| BoltMath | 21 | 30 | 2de467b58d71 | T | – | – | – | – | The SDK fixture and standalone Debug and LLVM Release probes covered bounded steps, large angles and opposite vector midpoints. | Compare the same inputs during a script reload. | – |
| Compiler | 13 | 87 | b5f0dc87b478 | – | – | – | T | – | M ScriptCompiler and a separate probe checked warm and saved evaluations after marker changes and edits with unchanged size and write time. | Change a nested import during an active build. | – |
| CLI | 46 | 792 | 9ab44ab7ebc7 | T | – | – | T | – | P cli_backlog checked partial conversion in both directions, retry, single targets, --keep-setting and failed package updates. | Interrupt a write while two projects share a package source. | – |
| Tooling | 18 | 325 | df39aec3ecbe | – | – | – | T | – | E EditorBridge, malformed request lines. | Disconnect the editor midway through a multi-file copy. | – |
| Build | 15 | 318 | 86aca206fa1d | – | – | – | R | T | D GameBuilder covered runtime selection. Traced reference generation failures to the build result. | Build a project with an unwritable package reference file. | – |
| History | 20 | 71 | f5612e127487 | – | – | – | T | – | D SceneRecovery and a Release probe kept the prior scene loadable and the invalid recovery copy available after a failed restore. | Exercise several recovery files with a write failure on the last one. | – |
| EditorCore | 125 | 740 | ff565f0abc20 | – | T | – | T | – | D AssetSaveDialog and a native probe skipped a name reserved by orphan metadata. D AsyncTexturePreview passed on rerun. | Try an external file change while the save dialog is open. | – |
| Editor | 66 | 1025 | 45095f714df9 | – | R | – | R | – | Traced recovery and package changes to the shared helpers. The main editor built and the helper tests passed. | Verify both error messages in the running editor. | – |
| Redesign | 93 | 1325 | f1e1d9d6d3f0 | – | R | – | R | – | Traced recovery and package changes to the same helpers as the main editor. The helper tests passed. | Build the redesign and exercise the recovery and package dialogs. | – |
| Launcher | 41 | 345 | af9a3a88c61f | – | – | – | T | – | D LauncherSettings, directory conventions. | Move a project between roots and reopen from recent items. | – |
| Player | 19 | 37 | c9a800adce81 | – | T | – | – | – | Earlier startup probes covered SDL and WebGPU failure recovery. Reviewed the new uncapped benchmark setting in source only. | Force device loss after startup in a packaged player. | – |
| Sandbox | 12 | 32 | dde81f717416 | – | R | – | – | – | Read CreateEntityJobSample playback and cleanup. | Run the sample parallel spawn and reload its scene. | – |

## Platforms, distribution and verification

| Area | Files | Hits | Fingerprint | Bounds | Life | Parallel | Data | Target | Evidence | Next check | Findings |
| --- | ---: | ---: | --- | :---: | :---: | :---: | :---: | :---: | --- | --- | --- |
| Android | 33 | 107 | 4add9bb44a3e | – | – | – | T | T | P android_builder covered interrupted multidex output and reuse. D8 and dexdump confirmed a same-size JAR replacement in two minimal APKs. | Install a signed multidex build on a device and check the new library. | – |
| Apple | 13 | 21 | 38a4d4433767 | – | – | – | T | T | P ios_builder. Exporting twice removed the old scene and deleted DLL while keeping unrelated project files. External tools were mocked. | Inspect the final bundle after an incremental Xcode build and repeat on visionOS. | – |
| Web | 10 | 80 | ba524bf3c674 | T | T | – | T | T | P web_builder kept startup assets for padded and integral numeric IDs in loose and bundled exports. Node tests checked both polling orders after a shared failure. | Repeat failed downloads and reconnect in a browser with a real export. | – |
| Mono | 9 | 30 | 579e6b1389a3 | – | – | – | R | R | Reviewed assembly lookup and file fallback. P mono_bench_lane covers the job configuration. | Run an actual interpreter build with native callbacks. | – |
| BuildGraph | 28 | 329 | 8085d8ede86e | – | – | – | – | T | P premake_architecture and physics_modules, target selection. | Build reduced modules from an empty build tree. | – |
| Templates | 4 | 0 | a466d35081ab | – | – | – | T | – | E ProjectTemplate, repository 2D and 3D starters. | Create and reopen each template from an installed launcher. | – |
| Distribution | 21 | 214 | eae20261cb4e | – | – | – | T | – | P installer_payload and sdk_manifest, bundle contents. | Install then upgrade a real packaged SDK. | – |
| Automation | 146 | 712 | ae417e0ded6e | – | – | – | T | – | Python policy, packaging, binding and export tests passed. Reviewed the Web comparison scene selection in source. | Run the comparison and timing lanes in a browser on hardware. | – |
| Tests | 556 | 5404 | 19358fdf2635 | T | – | – | T | T | Native Release, ScriptCore, UI, Bolt SDK and native XML checks passed. The new cases include move identity, recovery and pointer-driven trims. | Repeat in Debug and with a non-MSVC toolchain. | – |
| Benchmarks | 57 | 412 | 03a82629cde1 | T | – | – | T | – | P performance_compare and seven cross-engine fixture cases passed, including the managed workload comparison. | Compare the same workload on controlled hardware. | – |

## Follow-up audit of 27 December 2026

The opening inventory differed from the previous snapshot only in `SceneIsolationTests.cpp`. The review therefore also covered unchanged paths. A second scan across all 56 areas matched **38,700 distinct lines** involving completion or cancellation, failure handling, cache identity, collection changes, arithmetic or ID conversion. These categories overlap with the standard scan and with each other. Reviewers should use the two counts independently.

| Area of review | What this pass checked |
| --- | --- |
| Engine services, assets and scenes | Ran the native suites. Traced event and input cleanup, asset moves, animation cache reloads, localization and staged scene loading. Replaced an indexed source before a move, reloaded a fallback during preview and compared recovery with normal loading. |
| Rendering, UI and simulation | Checked the native test results for rendering, audio, physics, cameras, particles and input. Traced light probe cache matching, character settings and widget state. Compared a locked Timeline neighbour with an unlocked one and recorded Carousel events alongside the current index. |
| Script runtimes and tools | Compared finite boundary inputs across native, C# and isolated Bolt methods. Compared warm, saved and fresh MSBuild evaluations. Used disposable projects for CLI conversion, binary prefab commands, package references and cleanup. Traced both editors to the same recovery helper. |
| Platforms, distribution and verification | Ran builder, packaging, policy, XML, automation and comparison fixtures. Varied reference spelling for the same Web texture. Delayed the second of two failed downloads while another scene still needed it. Checked the Android resource cache and the Web tool cache in source. |

### Verification of BUG-094 through BUG-109

| Check | Result | Scope |
| --- | --- | --- |
| Native engine and editor | 1,435 and 410 passed | Windows x64 Release. The default selections skipped 83 and 4 cases respectively. |
| ScriptCore and UI | 945 passed and UI bridge passed | .NET 10 Release. The bridge run included pointer-driven trim tests with and without a locked clip. |
| Bolt | 2 opt-in SDK cases passed | Also ran isolated math probes in Debug and LLVM Release. |
| Python | 250 passed, 1 skipped across 23 scripts | Includes 13 CLI integration tests and native XML. The POSIX shared-library symlink case skips on Windows. |
| Web content and benchmarks | 28 Node tests and 7 comparison fixtures passed | Simulated fetches and fixture data. |

- **Asset identity (BUG-094).** Replacing a registered file before a move preserved the replacement’s GUID 202. Without a sidecar the replacement received a fresh ID. After a full sync, GUID 101 still resolved to the original file at its new location.
- **Recovery (BUG-095).** Before replacing a scene, recovery deserializes the snapshot in a detached scene. Null entities and duplicate identities left the target and snapshot intact. A valid snapshot restored and loaded.
- **Package changes (BUG-096, BUG-097).** Blocking the props path or preventing insertion of the project import caused the CLI to fail without publishing a new package list. Retry succeeded. Removing `Probe.Demo` kept `Probe.Demo.Extra` and unrelated files.
- **Conversion (BUG-098).** A failed project-wide conversion reported completed files and kept the previous default. Retrying completed the change in each direction. Single targets and `--keep-setting` preserved the default.
- **Compiler inputs (BUG-099, BUG-109).** The compiler checked file and directory markers outside imports and compared project and import contents. Both caches discarded stale results after marker changes or same-size edits with the write time restored.
- **Localization (BUG-100).** Restoring a cleared key and replacing a renderer each applied the current translation. A script override survived subsequent frames with unchanged inputs.
- **Widgets (BUG-101, BUG-102).** A locked clip stopped ripple deletion and limited trim growth to the available gap. Unlocked clips followed the edit. The public Carousel index matched the event on a loop from page 0 to page 2.
- **Web delivery (BUG-103, BUG-104).** Padded strings and integral JSON numbers kept startup dependencies through prefabs and material slots. In both polling orders, the remaining waiter received the old failure and the new load could retry on its first request.
- **Script math (BUG-105, BUG-106).** C# and Bolt respected zero and sub-epsilon step limits. A step of `1e38` from `-2e38` toward `2e38` reached `-1e38`. Reducing the angle before computing half-angle trigonometry gave the expected 32-degree rotation for `1e11f`.
- **Interpolation and vectors (BUG-107, BUG-108).** Native and Bolt interpolation between `-2e38` and `2e38` returned zero at the midpoint. Native 2D lengths and normalized directions remained usable at large and tiny finite scales. Squared length still has the range of its return type.

The inventory includes concurrent renderer, GPU timing and Web comparison changes. The main UI editor built. The redesign received source review only. No interactive editor session, browser export, hardware timing, mobile device, signed export or long concurrency run was part of this verification.

## Verification of BUG-077 through BUG-093

The Windows x64 Release build included the engine and editor test targets and the CLI. Launcher SDK staging succeeded on retry after a file lock. The editor tests used shared helpers and separate preference loaders. Neither editor was driven interactively.

| Run | Result | Scope |
| --- | --- | --- |
| Native engine Release | 1,433 passed, 83 skipped | Default console selection |
| Native editor Release | 410 passed, 4 skipped | A video thumbnail timed out during concurrent testing. The full suite passed on its own. |
| ScriptCore Release, .NET 10 | 939 passed | Includes compiler output and math checks |
| UI bridge | Passed | Managed controls with the local native library |
| Bolt SDK | 2 opt-in cases passed | Math, collections and scheduled jobs |
| Python | 247 passed, 1 skipped across 23 scripts | Includes 11 CLI integrations and native XML. The POSIX symlink case in `sdk_manifest` skips on Windows. |
| Cross-engine comparison fixtures | 6 passed | Synthetic results and generated scenes |
| Web content, Node | 27 passed | Simulated fetches |

The inventory also includes concurrent changes to Web audio, graphics, device recovery, player startup and smoke tests. The native suites and inventory do not verify those changes in a browser. This pass did not include a signed export, device run, live browser, physical GPU readback or performance measurement.

### Regression evidence for the 17 fixes

- **Asset identity (BUG-077, BUG-078, BUG-090).** The Release probe kept GUID 101 after a folder rename. Recreating a deleted path produced a fresh sidecar. A move onto a stale destination kept the incoming GUID 123 after a rescan. Moving out of the project cleared the lookup. A live duplicate received its own ID.
- **Metadata and animation (BUG-079, BUG-080, BUG-082).** A texture edit refused damaged metadata and the subsequent scan recovered an ID. With `orphan.anim.meta` present, the editor suggested `orphan 1.anim`. Failed controller writes left the old bytes intact. Failed imports left no new clip, controller or sidecars.
- **Prefab commands (BUG-081, BUG-083).** With a read lock on the scene, creating a new prefab, overwriting an existing one and applying overrides all failed without committing changes. The unlocked retry succeeded. A long decimal entity name followed name lookup when it exceeded the UUID range.
- **Project evaluation (BUG-084).** Creating a flag file changed the compiled class from `Disabled` to `Enabled` despite an empty watcher list. Removing it after discarding the in-memory evaluation restored `Disabled`.
- **Managed controls (BUG-085, BUG-086).** Wizard navigation and validation respected the visible steps after a removal. A 0.1-second clip fit between 0.2 and 0.3 on the same track and across tracks. A 0.11-second clip kept its original position and track.
- **Web delivery (BUG-087, BUG-091).** A second download failed after the scene had reported the first failure. The first retry after reconnection succeeded. Other scenes and assets still waiting received their failure. The builder kept the startup texture through a prefab base identified by path or GUID, including material references. Removing the startup reference allowed deferral.
- **Math (BUG-088, BUG-089).** C# and Bolt returned 32 degrees for `DeltaAngleDegrees(0, 1e11f)` and 16 for the reverse midpoint. Reflecting a component of `2e38` around a unit normal remained finite. Two diagonal reflections returned the original vector within float tolerance.
- **Android (BUG-092).** A failed D8 run did not publish partial outputs. With JDK 21, API 36 and build-tools 35, two 413-byte JARs produced distinct DEX files. Extracting each from its unsigned APK and inspecting it with `dexdump` showed only the expected method from the replacement pair.
- **Preferences (BUG-093).** Both editors accepted `9007199254740993` as a JSON integer and a decimal string, then saved and reloaded the exact value. Signs, trailing characters and overflow selected the default font.

### Regression evidence for the 12 fixes (BUG-065 to BUG-076)

- **Asset operations (BUG-065 to BUG-067).** Disposable projects covered occupied paths, orphan sidecars, a locked destination sidecar, case-only renames and free destinations. The tests compared bytes and ID ownership after a rescan. A locked asset triggered rollback of its staged sidecar. A locked sidecar left the asset intact. Invalid GUIDs could no longer take another asset’s numeric ID in either import order. Repair kept import settings and the original metadata, and stopped when a different backup existed.
- **References (BUG-068 and BUG-069).** With ID `1` already registered, `01base.prefab` supplied the inherited transform and the variant applied its own override. Malformed clip, font, shader and texture references stayed unset. The text test covered component updates and a full entity round trip.
- **Search and widgets (BUG-070 and BUG-073).** Both project panels use `ProjectFolderListing`. It rechecks the current file type when consuming asynchronous results. Tests switched files and folders in both directions around the 32-entry threshold. The C# bridge rebuilt an open and closing sheet after the detent list changed.
- **Bolt (BUG-071 and BUG-072).** With seed 12345, Debug and LLVM Release each counted 86,104 of 170,000 draws below 86 for `NextByte(170)`, matching C#. The earlier count was 114,165. The job probe completed 100 draws in `[-2000000000, 2000000000)`. Separate probes replaced the raw generator with controlled inputs to exercise rejection and both ends of the signed range.
- **Compiler (BUG-074).** A nested conditional import changed the emitted class from `None` to `One` or `Two`. The test edited, removed and recreated imports with an empty watcher list and without a watcher. It repeated checks after discarding in-memory state.
- **Exports (BUG-075 and BUG-076).** Node simulated three failed fetches followed by recovery, including simultaneous callers and an eviction after a synchronous read. The iOS fixture reused an Xcode output directory after renaming a scene and removing a DLL. The native copy phase was reviewed in source.

The inventory covers all 56 areas. A second search on the opening snapshot sampled index arithmetic, bounded draws, number parsing, ignored results, collection mutation, completion, cache identity and platform paths. Both template manifests and sample scenes were also inspected. The scan does not establish line-by-line coverage. No signed export, device run, live browser, physical GPU readback, long-running concurrency stress or controlled performance comparison was performed.

## Regression evidence from the preceding audit

All 13 findings from the preceding pass were closed before this search. These notes describe that verification.

### P1 regression evidence

- [Asset GUIDs](../Assets/Assets.md#the-meta-file) are checked in `GraphicsAssetRegressionTests.cpp`. The tests block a sidecar path, fail a collision repair, retry import and verify the persisted ID after a rescan. Failed moves and renames preserve the source in the tested scenarios.
- [Data assets](../Assets/Data-Assets.md#hot-reload) use a local script host in `DataAssetTests.cpp`. Invalid containers and non-string values fail cold loading and saving before and after reload. The live instance survives, the bytes stay intact and a repaired empty map restores defaults.
- [Bolt jobs](../Scripting/Bolt.md) exercise `ForFrame` and `GetRng` with both seed modes in `AdvancedGameplay.bolt` at frame 2. `MathCollectionsParity.bolt` checks the low 32 bits for frames 0, 1, 2 and 2,147,483,647. An isolated run used those four frame values in both compiler modes.

### P2 regression evidence

- [Animation](Animation.md) uses per-entry versions. Both clips and controllers updated exactly once after a direct inspector read. Malformed files kept the previous value, failed attempts did not advance the revision and the repaired file loaded immediately.
- [Job sequences](Job-System.md) varied across frames and repeated on the same worker with identical inputs. The scheduled Bolt test used both seed modes. Isolated Debug and LLVM Release checks included the maximum signed frame number.
- [Curve edits](../Packages/Funke-UI.md) rejected occupied times and preserved selection. An isolated managed probe ran 66 serialization and field-validation round trips.
- [Screenshot comparisons](../Editor/Testing.md) ran through the CLI and background editor at 320×180. Fully masked runs failed with `fully_masked` even during baseline updates. The baseline digest stayed unchanged and the partial mask compared one pixel.
- [Android manifests](../Packages/Writing-Packages.md) retained literal XML characters and scoped removal rules by parent and element type. This covered builder output before packaging.
- [Build profiles](../Editor/Building-and-Shipping.md) retained the original Windows file byte for byte in a Unicode directory with and without the UTF-8 manifest. The first call created two missing profiles and the second created none.
- [Player UI](../Packages/Writing-Packages.md) cleared the published context and balanced initialized backends after each simulated startup failure. A successful retry retained the context until the second user released it.

### P3 regression evidence

- [Native XML reports](../Editor/Testing.md#native-doctest-xml) reproduced the crash in a two-case MSVC probe with the precompiled header object linked last. Initializing the empty suite before registration fixed both link orders. A separate failing case returned exit code 1 and reported one failure and two skips.
- Both runners passed the one- and two-case XML checks on stdout and with `--out`. Child-process output stayed out of stdout XML. The full XML reports agreed on case identities and skip decisions. In each report, case and assertion totals matched the individual results.

## Repeat the audit

Run the following from the repository root with Git and Python 3.10 or later. `--check` reports new, missing or changed areas and exits unsuccessfully on drift. It never rewrites the matrix or grants test credit.

```powershell
python scripts/dev/audit_engine.py --out bin-int/audit --check
```

`files.csv` contains each area, repository path and SHA-256. `review.csv` adds line numbers and signal names for matching lines. The eight signals cover discarded writes, path conversion, numeric conversion, limits, lifetime, parallel work, serialization and platform branches. The rules include first-party native, managed and Bolt sources, platform packages, build definitions, automation, installer code, tests, benchmarks and template inputs. See `ROOTS`, `EXTENSIONS`, `ENGINE` and `OTHER` for the precise boundary. Third-party trees, generated build outputs, example projects outside the sandbox, art sources, media and the scanner itself are outside this snapshot.

1. Save the previous CSV files before rescanning. Compare path and digest pairs, then inspect changed callers, related implementations and each row's next check. Classify any `UNMAPPED` paths. Review new repository roots and source extensions explicitly.
2. Start with changed areas and open cells. Prioritize recoverability after partial writes, module transitions, shutdown during active work and real target runs. Follow a flagged line through its caller and test a normal case alongside the failure. Compare both editors and all relevant script runtimes.
3. Rebuild changed targets before claiming verification of those changes. For the native defaults run `Funke-Engine-Tests.exe --duration=true` and `Funke-Editor-Tests.exe --duration=true` in their respective Release output directories with separate temporary `FUNKE_USER_ROOT` values. For the two additional Bolt cases set `FUNKE_TEST_BOLT_SDK=1` and select `"--test-case=Bolt math and native collections*,Bolt advanced jobs*"`. Use the existing [build and test guide](../Editor/Testing.md) for prerequisites.
4. Run the managed and Python checks below with matching local binaries. Retain the logs, including skipped cases. Run the UI check with the native UI and runtime directories on `PATH`.
5. Link a confirmed failure to one issue with preconditions, observed and expected results, priority, dependencies and a regression check. Keep hypotheses in the next-check column. After a fix, replace the finding link with rerun evidence when closing its ticket. Refresh counts and fingerprints only after reviewing changes. Clear evidence for changed behavior until verified again.

```powershell
python scripts/benchmarks/performance/cross-engine/test_suite.py
if ($LASTEXITCODE) { throw "Comparison fixture check failed" }
node --test scripts/ci/test_web_content.mjs
if ($LASTEXITCODE) { throw "Web content check failed" }
python scripts/ci/native_xml_test.py
if ($LASTEXITCODE) { throw "Native XML check failed" }
dotnet test Tests/Funke-ScriptCore-Tests/Funke-ScriptCore-Tests.csproj -c Release -p:Platform=x64 --logger trx
dotnet run --project packages/Funke.UI.CSharp/tests/BridgeTests.csproj -c Release -p:Platform=x64 --no-restore
$env:PYTHONPATH = "$PWD"
$checks = @(
    "android_builder", "ios_builder", "web_builder", "web_content", "installer_payload",
    "binding_contract", "platform_export_smoke", "premake_architecture", "physics_modules",
    "native_packages", "sdk_manifest", "release_policy", "cli_field_values", "cli_backlog", "gpu_render",
    "gpu_timer", "performance_compare", "mono_bench_lane", "bolt_aot",
    "ci_evidence", "build_export_evidence", "posix_setup_identity"
)
foreach ($check in $checks) {
    python "scripts/ci/test_$check.py"
    if ($LASTEXITCODE) { throw "Failed check $check" }
}
```

Inventory SHA-256 `b2aa8133c99e55f33b29912e8b9de224c5a378971b3dd228ff694f439c67c7b9`
