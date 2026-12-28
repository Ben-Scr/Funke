# Verification and benchmarks

For a gameplay regression, start with the guide for the affected workflow. For a release decision, use the report for the target, graphics backend and build configuration you intend to ship. A report records the fixtures and binaries used on the stated date.

## Workflow acceptance

| Question | Where to look |
| --- | --- |
| What passed in the Windows Editor on 20 November 2026? | [Workflow acceptance](Acceptance-2026-11-20.md) covers repeated Play/Stop/recompile, a stripped animated-model export with live reimport, and saved scene and prefab state through compile errors and Undo/Redo. |
| What was run on a real Mac? | [macOS verification](macOS-Verification-2026-12.md) records the Metal GPU gate, editor, scripting, input, save, audio and relocated export checks on an Apple M5 Pro, the problems found, and what was not verified. |
| Which desktop systems run the same exported game? | [Desktop runtime matrix](Desktop-Runtime-Matrix-2026-12.md) lists OS, CPU, graphics backend, GPU driver and .NET per row with Pass, Fail or Unconfirmed for each check, and the hash of the export that was run. |
| How was memory growth measured? | [Memory lifecycle verification](Memory-Lifecycle-Verification.md) records warmup, cycle counts, private and managed memory, budgets and the conditions for repeating the run. |
| Do imported materials survive export? | [3D asset workflow verification](../Engine-Core/3D-Asset-Workflow-Verification.md) records external and embedded resources, slot overrides, reimport and D3D12 pixel comparisons. [Build asset validation](Build-Asset-Validation.md) describes export diagnostics. |
| Which scripting and module boundaries were tested? | [Native script verification](../Scripting/Native-Scripting-Verification.md), [physics module variants](../Engine-Core/Physics-Modules-Verification.md), [package compatibility audit](../Packages/Compatibility-Audit-2026-11.md) and [registry download verification](../Packages/Download-Verification-2026-11.md). |
| What evidence applies to distribution? | [Standalone verification](Standalone-Verification.md) covers installed tools and relocated players. [Platform export testing](Platform-Export-Testing.md) covers browser, Android and iOS checks. [Release operations](Release-Operations.md) describes the release workflow. |

The [November contract inventory](Verified-Contracts-2026-11.md) records individual checks and their limits. To run a new gameplay fixture, see [test builds and scripted runs](Testing.md) and the [Editor bridge](Editor-Bridge.md).

## Performance and rendering

| Workload | Measurements and method |
| --- | --- |
| 3D body queries, asset lookups, CLI validation, project panel and cooperative texture loading | [Windows Release measurements and run data](../Engine-Core/Loading-and-Tools-Measurements-2026-12.md) |
| Android payload installation, Web pack retention and audio cleanup | [Pixel 9a, Chrome and Windows Release measurements](../Engine-Core/Platform-Loading-Measurements-2026-12.md) |
| Cold and warm startup, missing texture references and spawning 3D prefabs | [Windows Release measurements and run data](../Engine-Core/Startup-and-Prefab-Measurements-2026-12.md) |
| Registry recovery and script discovery at startup | [Catalog timings, first frames and scan counts](../Engine-Core/Registry-and-Script-Startup-2026-12.md) |
| Registry folder scans, snapshots and CPU affinity | [Paired recovery and scene startup measurements](../Engine-Core/Registry-Scan-and-Snapshot-2026-12.md) |
| Registry recovery with 10,000 files in one directory | [Scan costs, Player startup and the first accepted keypress](../Engine-Core/Flat-Registry-Scans-2026-12.md) |
| 2D compound group edits | [Moving, scaling, joining and splitting collider groups](../Engine-Core/Compound-Physics-2026-12.md) |
| 2D collider ownership and spinning bodies | [Mass, geometry restoration and physics controls](../Engine-Core/Compound-Ownership-2026-12.md) |
| Project panel refresh | [Folder scans, texture metadata and large tile lists](../Engine-Core/Project-Folder-Refresh-2026-12.md) |
| Project search and file notifications | [Result lists, folder changes and periodic checks](../Engine-Core/Project-Search-Refresh-2026-12.md) |
| Project search across many folders | [Parallel searches, full refresh and tile reuse](../Engine-Core/Project-Panel-Search-and-Listings-2026-12.md) |
| Startup with many small sprites | [D3D12 texture allocations and first scene frames](../Engine-Core/Scene-Texture-Startup-2026-12.md) |
| Threadless prefab preload and failure cleanup | [Chrome callback intervals and Windows scene manager timings](../Engine-Core/Threadless-Prefabs-2026-12.md) |
| One entity with 25,000 script records | [JSON and binary reads, reference collection and cleanup](../Engine-Core/Nested-Scene-Data-2026-12.md) |
| Async scene slices, Add Component and ZIP export | [Windows Release measurements and run data](../Engine-Core/Sliced-Loading-and-Tools-2026-12.md) |
| Jolt capacity, Box2D transforms, registry recovery and script FindAll | [Windows Release measurements and run data](../Engine-Core/Physics-and-Asset-Queries-2026-12.md) |
| Threadless scene preparation and Project panel preview jobs | [Windows Release measurements and run data](../Engine-Core/Scene-Preparation-and-Editor-Previews-2026-12.md) |
| PNG decoding, prefab preview dependencies and Player texture creation | [Native and WebAssembly measurements and run data](../Engine-Core/Texture-Decoding-and-Preview-Dependencies-2026-12.md) |
| Threadless texture loading and cancellation | [Loader calls, WebAssembly decode intervals and run data](../Engine-Core/Texture-Loader-Slices-2026-12.md) |
| Large JSON and binary scenes | [Preloading, cancellation and WebAssembly parser timings](../Engine-Core/Single-Scene-Preparation-2026-12.md) |
| Project panel texture, material and nested prefab edits | [Preview jobs, timing controls and raw measurements](../Engine-Core/Project-Preview-Dependencies-2026-12.md) |
| Compare benchmark runs | [FunkeBench result format](Benchmark-Results.md), [November verification](Performance-Verification-2026-11.md), [remaining performance checks](Performance-Remaining-2026-11.md) |
| Compare Funke and Godot | [Baseline scenes](../Engine-Core/Funke-vs-Godot-2026-12.md), [C#, collisions, animation, lighting and city scenes](../Engine-Core/Funke-vs-Godot-Workloads-2026-12.md), [Windows 3D optimization](../Engine-Core/Windows-3D-Comparison-2026-12.md), [small Windows scenes and C# transforms](../Engine-Core/Windows-Small-Scenes-2026-12.md), [Windows script dispatch](../Engine-Core/Windows-Script-Dispatch-2026-12.md) |
| macOS on Apple Silicon | [MacBook Pro, Apple M5 Pro reference values](../Engine-Core/Mac-M5-Pro-Measurements.md) |
| ECS and scheduling | [Entity movement](../Engine-Core/Entity-Movement-Measurements.md), [structural changes](../Engine-Core/Entity-Structural-Measurements.md), [parallel work](../Engine-Core/Parallel-Work-Measurements.md) |
| Renderer submission | [Sprite submission](../Engine-Core/Sprite-Submission-Measurements.md), [material batching](../Engine-Core/Material-Batching-Measurements.md), [remaining bottlenecks](../Engine-Core/Remaining-Bottleneck-Measurements.md) |
| GPU output and timing | [GPU regression tests](GPU-Regression-Testing.md), [GPU timer regression tests](GPU-Timer-Regression-Testing.md) |
| Script execution | [Bolt and C# benchmark fixtures, hardware and results](../Scripting/Bolt.md#entityscript-benchmark) |
| C# on the Web (Mono interpreter) against the desktop JIT | [Mono interpreter measurements](../Scripting/Mono-Interpreter-Measurements-2026-12.md): workloads, script dispatch, cold start, memory, culture checks and the Web AOT attempt |
