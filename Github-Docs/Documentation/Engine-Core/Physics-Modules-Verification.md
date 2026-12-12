# Physics modules verification — 9 November 2026

The four-module implementation is integrated and tested on Windows. Rendering-only Web and Android artifacts also compile; both Web selections start and render in Edge. Platform release qualification and a controlled performance comparison remain open.

## Scope and compatibility

Work resumed from the saved transform-adapter checkpoint on `master`, HEAD `ed9552a2e0a8269dd6d5322271fae0983c3b5ad9`, with substantial existing uncommitted changes. Those changes were retained. This report describes the local working tree, not a published release or a clean build of that commit. No branch or commit was created.

The implemented contract is documented in [Engine Modules](Engine-Modules.md), [Physics 2D](Physics-2D.md), [Physics 3D](Physics-3D.md), [Package System](../Packages/Package-System.md), [Writing Packages](../Packages/Writing-Packages.md) and [Building and Shipping](../Editor/Building-and-Shipping.md).

| Area / original tasks | Result and main implementation |
| --- | --- |
| PM-01–04: ownership and resolution | `EngineModules.json`, `Core/EngineModules.*`: four modules; physics implies its dimension, rendering does not imply physics. Existing dimension enum values are preserved. Runtime activation remains distinct from compilation. |
| PM-05–06, PM-21: compatibility | `Project/FunkeProject.*`, `Project/ProjectTemplate.*`, package manifest/registry readers, Premake package loader and Python protocol: project format 2 and independent requirement version 2. Legacy missing/empty selections, transitive package requirements, read-only loading and one-time migration are covered. The former Empty2D/Empty3D templates (removed 2026-12) started without physics. Existing package files are not rewritten on load. |
| PM-07–10: build and component ownership | Premake/CMake source, define, include and link selection uses the physics modules. Public header checks cover all nine feature combinations and the separate core profile. Component conflicts follow world dimension rather than module count. |
| PM-11–13: lifecycle | `Physics/PhysicsScene2D.*` owns 2D construction/destruction/reconstruction and enable hooks through `SceneExtensions`. The transform hierarchy uses its backend-free per-scene adapter. 3D physics/interpolation systems are registered only when active. The global Box2D world and per-scene Jolt worlds remain. |
| PM-14: stored data | Full builds retain inactive physics fields. Reduced builds refuse scene/entity writes after encountering compiled-out physics data; prefab caching does not bake that incomplete representation. Original files remain intact. This conservative restriction lasts until reopening with the required module. |
| PM-15–17: scripting | 2D physics bindings have a separate source/group; all four groups have signature-matched inactive stubs. Physics out-parameters are initialized. Generic component queries and pointer access exclude inactive modules while serialized data remains available internally. |
| PM-18: editing | Package Manager/CLI use the dependency rules; inactive inspectors explain their state. Selected collider gizmos and physics overlays respect activation. General FixedUpdate/tick-rate controls remain available. |
| PM-19–20: export and ABI | Versioned `v2-*` runtime/cache identities, exact-module export validation and explicit full-runtime fallback. SDK manifests validate actual payloads. Native script ABI is 7 for the added scene-extension callback; native scripts require rebuilding. The managed binding table remains unchanged by this work. |
| PM-22–25: tests and documentation | Regression tests, nine native variants, nine CMake graphs, native SDK probes, representative Web/Android builds and CI coverage were added or run. Remaining platform/interactive checks are listed below. |

No solver parameters, component serialization names, GUID formats or backend versions were intentionally changed. Comparing the resume snapshot byte-for-byte confirms that `Box2DWorld.cpp`, `Joints2D.cpp`, `Physics2D.cpp`, `PhysicsSystem2D.cpp`, `PhysicsWorld3D.cpp`, `TransformHierarchySystem.cpp` and `ScriptGlue.hpp` were unchanged during the resumed phase. The transform adapter itself belongs to the earlier checkpoint; it adds an indirect state call per visited transform. Scene-extension notifications retain an immutable callback snapshot instead of allocating a copied vector for every enable event.

## Executed verification

Native builds used VS2022/MSVC, Windows x64, Release. Builds were incremental. A running pre-existing editor held default debug-symbol files; command-local alternate PDB output allowed successful retries without closing that editor or deleting caches. An Android compile exposed zstd's use of unavailable NDK `qsort_r` through the PCH's `_GNU_SOURCE`; `Assets/Zstd.cpp` now selects the vendor's existing fallback on Android. Both Android configurations then built successfully.

| Check | Actual result |
| --- | --- |
| Full Engine suite | 925 passed, 0 failed, 16 skipped; 3,046,566 assertions passed. |
| Full Editor suite | Final rerun: 227 passed, 0 failed, 3 skipped; 3,902 assertions passed. The earlier run had 224 passing cases before other editor tests were added. |
| C# suite | 648 passed, 0 failed. |
| Python module/SDK/Web/Android/iOS builder tests | 38 total: 37 passed, 1 skipped. These are script tests, not device execution. |
| Full consumers | EngineTests, EditorTests, Editor, CLI, Runtime and ScriptCore built successfully. Editor rebuilt after the final collider-gizmo activation fix. |
| Real Editor / PM-23 | Isolated 2D and 3D scenes: disable physics through the existing installer/reload path, retain rendering and component data, show inactive inspector explanations, hide collider gizmos, re-enable through CLI and reopen. Three further Play/Stop cycles per dimension and save requests completed with no error logs. Original scene files remained unchanged. |
| Nine Windows feature combinations | Each engine built and its module smoke executable passed. Generated source lists, backend include/link settings and project references were audited. |
| Nine CMake graphs | All configured and passed source/define/link assertions, including physics-only requests resolving their dimension. SDL/WebGPU stand-ins are used for this graph check. |
| Staged native SDK | `CopyEngineSdk.py` succeeded. Generated four-source native scripts compiled and loaded with and without PCH; reload, intentional compile failure with retained DLL, and recovery passed. Convenience headers compiled for nine feature selections plus core. |
| Web / Emscripten 5.0.6 | Development `v2-2d` and `v2-2d-physics2d` artifacts built. Both loaded the project and rendered the expected magenta pixel in Edge 157.0.4341.42. The physics fixture also contains a collider. |
| Android / arm64-v8a | Development `v2-2d` and `v2-2d-physics2d` APKs built, aligned and signed. Actual Ninja graphs include Box2D only in the physics selection and include no Jolt in either selection. |

The nine native selections were:

| Runtime ID | Backends compiled/linked |
| --- | --- |
| `v2-nomodules` | None |
| `v2-2d` | None |
| `v2-3d` | None |
| `v2-2d-3d` | None |
| `v2-2d-physics2d` | Box2D |
| `v2-3d-physics3d` | Jolt |
| `v2-2d-3d-physics2d` | Box2D |
| `v2-2d-3d-physics3d` | Jolt |
| `full` | Box2D and Jolt |

The native smoke tests check metadata/stubs, backend-independent 2D transforms where available, refusal to overwrite compiled-out physics assets in JSON and binary storage, and headless service/body lifecycle. Full-suite coverage additionally exercises migration, inactive data round-trips, queries/pointers, joints, forces, triggers, hierarchy synchronization, scene transitions and 3D interpolation. Opt-in GPU/managed reload/fixture tests skipped by the normal suites are not counted as executed GPU or device coverage.

The existing fixed-step scene-snapshot regression test needed a test-only timing correction: later catch-up ticks after a quit request must not be confused with the tick that initiated the scene change. Its same-tick assertions remain; the engine's fixed-step loop was not changed.

Editor screenshots were inspected in both dimensions: the green collider outline disappears while the sprite/mesh remains; the inactive inspector preserves and disables its fields. Re-enabling restores the collider outline and editable inspector. The first 2D reactivation attempt correctly rejected a test-project ScriptCore DLL different from the editor's DLL. Only the isolated fixture's copies were synchronized, then clean processes passed the repeated lifecycle checks; the ABI guard was not bypassed. Expected missing-CJK-font and inactive-component warnings remain distinct from error results.

## Bounded performance capture

The existing CPU probe ran after compilation, without concurrent builds or browser captures:

```text
python scripts/benchmarks/performance/Run.py --output artifacts/physics-modules/2026-11-09/cpu-current --case-prefix physics- --samples 1000 --repeats 3 --warmups 20
```

All workload assertions passed: 28 physics cases, three repetitions each, 84,000 measured samples. Executable/DLL hashes remained unchanged during capture. These are isolated CPU calls with separated boxes at 60 Hz, not rendered frame times or contact-heavy games. Example observed median ranges across the three repetitions were 0.1619–0.2989 ms for a full 2D step with 2,048 moving bodies and 0.54525–0.8741 ms for a full 3D step with 1,000 moving bodies. The authored-teleport/editor-sync case with 2,048 changed 2D bodies measured 14.333–15.21835 ms. The wide variation precludes a tight performance claim.

This is a current-state capture, **not a controlled before/after result**. The older `artifacts/performance/PERF-10/physics-current` capture has a different harness hash (`3add4103…` versus `c81f3a99…`). The unchanged-workload comparison contract therefore does not match. No speedup, zero-overhead claim or regression pass is inferred from comparing these records. The [matched comparison below](#matched-transform-sources-on-2-december-2026) supersedes these older captures.

## Local evidence and reproduction

These local outputs are ignored build artifacts; retain them when handing this working tree to another developer:

- `bin-int/_agent/physics-modules-windows-evidence.json` consolidates the eight reduced successes in `physics-module-matrix-final` and the successful full retry in `physics-module-matrix-full`. The original PDB-lock failure log remains available.
- `bin-int/_agent/physics-modules-resume/final-Engine-tests.log` and `final-Editor-tests.log` retain the suite evidence independently of shared dev-script logs. `bin-int/_agent/physics-cmake-matrix/evidence.json` and `physics-native-scripting/` contain graph and native-script evidence.
- `bin-int/_agent/physics-web-matrix/` contains build requests/logs/artifacts and `v2-2d-runtime-d3d` / `v2-2d-physics2d-runtime-d3d` browser logs, screenshots and artifact inventories. The initial SwiftShader/ANGLE attempt had no WebGPU adapter; the successful runs used `--enable-unsafe-webgpu --ignore-gpu-blocklist`.
- `bin-int/_agent/physics-android-matrix/evidence.json` records both successful APKs and identifies the first failed compile; `physics-platform-graphs.json` records actual Web/Android graph hashes and backend selection.
- `bin-int/_agent/physics-editor-acceptance/` retains before/after scene files, inspected active/inactive/reactivated screenshots, reload logs and `play-stop-evidence.json` / `play-stop-3d-evidence.json`. The private editor processes were closed after testing; the pre-existing user editor was untouched.
- `artifacts/physics-modules/2026-11-09/cpu-current/` retains hashed raw timings, workload metadata, compiler identity and test results.

Repeat the native matrix with `python scripts/ci/physics_module_matrix.py --build`, the graph matrix with `python scripts/ci/physics_cmake_matrix.py`, and SDK tests with `python scripts/ci/native_scripting_test.py --help`. Use the existing `scripts/dev/Test.ps1` suite selector for Engine, Editor and CSharp. The Python command is:

```text
python -m unittest scripts.ci.test_physics_modules scripts.ci.test_sdk_manifest scripts.ci.test_web_builder scripts.ci.test_android_builder scripts.ci.test_ios_builder
```

## Matched transform sources on 2 December 2026

Two Windows x64 Release DLLs were linked against the same object and library inputs, replacing only the transform hierarchy translation unit. Its archived source comes from `ed9552a2` before adapter integration and `92e61d4a` with the adapter. The SHA-256 digest of the common-input manifest is `b2632f509d268340755ab0e251fadf2c1849b1e6f47910360a8f286900dbf582`. Both variants use the same test executable with SHA-256 `e4fe8bd9e877ef7e561fcacc3b80f6b601d89329d3ea1a06ec76487c4edb888b`. This comparison measures all changes to that translation unit. Runs overlapping other builds are excluded. The frozen inputs, manifests and raw captures are under `artifacts/backlog-20261202/pm26/`.

On a Ryzen 9 7900X with MSVC 19.44, each of the 55 workloads ran in four paired rounds, alternating which variant ran first. Each capture used 20 warmups and 120 timed samples. Both executables passed the harness checks. The archive contains 52,800 raw samples, hashes, compiler information and the per-workload paired spread. Blank percentages identify zero-duration baseline medians at timer resolution. [Raw measurements and paired summary](Evidence/transform-adapter-windows-x64-2026-12-02.zip)

Across the 14 workloads in each physics dimension, the median of the per-workload paired changes was −1.23% for 2D and −0.37% for 3D. No physics workload exceeded +3% in all four pairs. Individual timings varied substantially. For 2,048 moving 2D bodies the full-step differences ranged from −8.5% to +48.9%. For 1,000 moving 3D bodies they ranged from −28.4% to +12.2%. These data do not establish an overall physics slowdown or a tight overhead bound. Both fully dirty 10,000-entity hierarchies ran faster in every pair: shape 1 fell from 1.0002 to 0.7634 ms and shape 2 from 1.0857 to 0.7849 ms (medians across runs). This measures the integrated transform source, including its traversal changes.

**Result (closed 7 December 2026):** This comparison is the closing evidence for PM-26. None of the 55 workloads was more than 3% slower in all four pairs. Seven were faster in every pair: six dirty 2D hierarchies and the 100-body 2D sync with one changed transform. The largest physics median change, +4.4% for 2,048 moving 2D bodies with 100 changed transforms, ranges from −8.5% to +48.9% across pairs, so it is not a reproducible regression. The data rule out a consistent slowdown above 3% on this host and toolchain. They establish neither a speedup nor an overhead bound. Device and release acceptance remains with PM-24.

## Release SDK and Windows installer on 11 December 2026

Windows 11 x64, `9cad085a` with uncommitted changes. Five other agents were editing and building the same tree at the time. `scripts/BuildWindows.ps1 -PublishBundle` built Release and Dist fresh: Editor, Runtime, CLI, Dist Runtime without the profiler, and Launcher with SDK staging. Its final identity check, `verify_windows_release.ps1`, rejected the bundle because the dirty fingerprint had changed during the build. `Funke-Editor.exe` carries `….dirty.c9cbb9628809`, while the metadata says `….dirty.4c7a4d498590`. The bundle is therefore a fresh **test** SDK, not a release candidate. The release ZIP was created from it with `scripts/sdk_manifest.py --archive`, which includes the standalone check: SHA-256 `2211600b…`, 54.4 MB. `scripts/BuildInstaller.ps1 -DownloadCompiler` then built the unsigned `FunkeSetup-2026.1.0-beta.1-Windows-x64.exe` from it with Inno Setup 6.7.3: SHA-256 `4cea1d4b…`, 283 MB. Two layouts were checked:

- the extracted ZIP;
- a silent installation from the setup (`/CURRENTUSER`, components `core,templates,cli`) into a folder whose path contains spaces and `ü`. It was uninstalled afterwards, and no files or uninstall entry remained.

Both layouts gave the same result. The checks ran from the layout's own `funke.exe`, outside the repository and without `FUNKE_*` variables.

| Check | Result |
| --- | --- |
| Declared variants vs. files | `FunkeSDK.json` declares `runtimes` `Development` → `Runtime-Development` and `Release` → `Runtime-Dist`, and **no** `runtimeVariants`. Exactly these two runtime folders exist; nothing is undeclared or missing. `sdk_manifest.validate_sdk(require_binary=True)` passes. Both runtime `Funke-Engine.dll` files contain Box2D and Jolt, so they are full runtimes (Dist SHA-256 `ceebbba5…`). |
| Export `["Funke.2D", "Funke.Scripting.CSharp"]` (`v2-2d`), `funke build --release --json` | Succeeds with `runtimeVariant: "full"` and `fullRuntimeFallback: true`. The log contains `Using installed Release runtime (full engine) from <installation>\EngineSDK\Runtime-Dist` and `Full runtime fallback: inactive modules stay compiled …`. The shipped `Funke-Engine.dll` is byte-identical to the SDK's `Runtime-Dist`. The exported game starts, loads its scene and C# assembly, and uses its bundled .NET runtime. |
| The same export with `--exact-modules` | Exit 1: `Exact module export unavailable: this SDK does not include v2-2d for Release. A full runtime would retain disabled modules.` No executable is produced. |
| `["Funke.2D", "Funke.3D", "Funke.Physics3D", "Funke.Scripting.CSharp"]` (`v2-2d-3d-physics3d`) | Without the flag: full-runtime fallback, as above. With `--exact-modules`: rejected with the same message for `v2-2d-3d-physics3d`. |
| All four world and physics modules (`full`) | Succeeds with and without `--exact-modules`: `runtimeVariant: "full"`, `fullRuntimeFallback: false`. |
| First attempt `["Funke.3D", "Funke.Physics3D", …]` on the 2D starter scene | Refused with `Scenes use disabled engine modules`. This is correct: the scene requires `Funke.2D`. The case was therefore repeated with `Funke.2D` included. |

Exported games also carry the pinned `Licenses/DotNet/LICENSE.txt` (MIT), `Licenses/Premake/` and `Licenses/Fonts/OFL-NotoSansCJK.txt` from the [QAL-029 follow-up](../Editor/License-Inventory-2026-12.md#follow-up-of-11-december-2026). The bundled `dotnet/` folder keeps the exporting machine's ".NET Library" `LICENSE.txt` next to `coreclr.dll`.

Two problems in the publish script, both on Windows PowerShell 5.1, were fixed along the way. `BuildWindows.ps1` used `[IO.Path]::GetRelativePath`, which does not exist on that host, so the private-symbol manifest failed there. It and `VerifyRelease.ps1` loaded `System.Security.Cryptography.Pkcs`, which also does not exist on that host. CI runs PowerShell 7. Locked outputs of editors that other sessions were running had to be moved aside, as `scripts/dev/Build.ps1` does, because `BuildWindows.ps1` does not do this itself.

Evidence: `bin-int/_agent/release/pm-24/` contains `run_pm24.py`; `zip/` and `setup/` with `pm24-evidence.json` and per-build logs; and `setup-install.log`. The build logs are `bin-int/_agent/release/publish-bundle-5.log` and `installer-build.log`.

## C# physics calls in the browser on 11 December 2026

Windows 11 x64, `9cad085a` with uncommitted changes, Chrome 158.0.8127.108 headless, .NET 11.0.100-rc.1 with `wasm-tools` (Emscripten 6.0.3), Mono interpreter. `scripts/ci/web_smoke_lane.py` exported `Tests/WebSmoke` twice with the probe `Tests/WebSmoke/Variants/Physics/PhysicsProbe.cs`: once with the project default (`Funke.2D`, C#; no physics compiled into the WebAssembly engine) and once after `funke package add Funke.Physics2D` and `Funke.Physics3D` (Box2D and Jolt compiled in). Both ran on the SwiftShader adapter (software) and on the AMD RDNA 3 adapter (hardware). The probe calls the public API and, through the binding table, `Physics2D_GetGravity`, `Physics2D_Raycast`, `Rigidbody2D_GetLinearVelocity`, `Physics3D_GetGravity` and `Physics3D_Raycast` with NaN / `0xDEADBEEFDEADBEEF` in every out-parameter.

| | Without physics modules | With both physics modules |
| --- | --- | --- |
| `AddComponent<Rigidbody2D>()` / `<BoxCollider2D>()` | `null`, `HasComponent` false (after the fix below) | component |
| `Physics2D.Gravity`, `Physics3D.Gravity` | (0, 0), (0, 0, 0) | (0, −9.80), (0, −9.81, 0) |
| 2D/3D raycast onto the floors, `OverlapCircle(All)`, `CheckSphere` | miss, distance 0, empty, `False` | hit `PhysGround`/`PhysGround3D` at 9.50, normal (0, 1), one overlap, `True` |
| Dynamic box after 120 frames | no body | fell, `LinearVelocity.y` < −0.5 |
| Out-parameters of the five bindings | every sentinel overwritten with 0, return 0 | real values (hit point (40, −19.5)) |
| Log | one error per module: `A script used the Funke.Physics2D API, but this build was compiled without the Funke.Physics2D module. The call does nothing.` (same for 3D) | no error |

No exception, crash or other console error in either export. The lane compares these lines exactly; the off case passes the two module errors with `--allow-error`.

**Fixed on the way.** In an export compiled without Funke.Physics2D, `AddComponent<Rigidbody2D>()` returned a component and `HasComponent<Rigidbody2D>()` became true. ScriptCore found no native type id and sent the display name `Rigidbody 2D`; `Funke_Entity_AddComponent` (`Scripting/ScriptBindings.cpp`) did not know the name and stored a *managed* component under it. It now refuses names (display name or `type:Funke.<Name>` identity) of compiled-out physics components, so the call returns `null` as the [module contract](Engine-Modules.md) says. Full builds with the module merely disabled were not affected; they already rejected the add. Before the fix the probe logged `add=rb=ok,box=ok … velocity=still` and the case failed.

Evidence: `bin-int/_agent/web-qal018/sw-final/` (software, all lane cases) and `hw-physics/` (hardware), each with `summary.json` and per-case `result.json`, `runtime.json`, `game.log` and `game.png`. The CI job `web-export-smoke` runs both cases on every push (prepared; it has not run on GitHub yet).

## Remaining acceptance work

- **PM-24:** Linux/macOS representative native CI jobs are configured but have not run against these uncommitted changes. iOS needs an Apple/Xcode host. Android APKs have no device/emulator runtime result; the local ADB inventory contained zero available devices/emulators. The managed Web calls now have a real WASM/Mono run ([11 December 2026](#c-physics-calls-in-the-browser-on-11-december-2026)). The graph harness and script tests do not substitute for these runs.
- **PM-24:** The Windows release SDK and installer part passed [on 11 December 2026](#release-sdk-and-windows-installer-on-11-december-2026). Linux and macOS release SDKs were not built: there is no Linux or macOS host here. A clean-identity release bundle needs a tree that no one else edits during the build. Default full-runtime packaging and the documented fallback remain supported; reduced native SDK/runtime compatibility is not newly promised.

Track [platform and release acceptance (PM-24)](../../Funke_Agenten_Backlog.md#task-pm-24) in the engine backlog. The later [desktop CI run](../Editor/Testing.md#verified-desktop-ci-run) passed the representative Linux and macOS module jobs at its recorded commit.

Active time was not tracked separately from tool execution, so no per-ticket duration is claimed. Capture/build timestamps remain in the local evidence. The next acceptance step is PM-24 on the appropriate platform/release hosts.
