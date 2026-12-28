# Startup Processes

This page explains **what happens, step by step, when you launch a game made with Funke** — from double-clicking the `.exe` to the first frame your player sees.

If you just want the short version: the runtime boots the engine's subsystems in a fixed order, finds your project, loads your starting scene, runs your scripts, and then enters the main loop that draws every frame.

> This describes the **Runtime** (the shipped game), not the Editor. The Editor follows a very similar path but adds its tools on top.

---

## The big picture

A launched game goes through three stages:

1. **Boot** – start the engine and all its subsystems (window, graphics, audio, physics, …).
2. **Load** – find the project, load the startup scene, run packages and scripts.
3. **Run** – the main loop: read input, update the game, draw a frame, repeat — until the window closes.

```
Launch .exe
   │
   ▼
[1] Boot the engine ── window, graphics, audio, physics, jobs, assets …
   │
   ▼
[2] Load the game ──── project file → packages → startup scene → scripts
   │
   ▼
[3] Main loop ─────── input → fixed update → update → render → present  (every frame)
   │
   ▼
Window closed → shut everything down cleanly
```

---

## Stage 1 — Boot

### The entry point

Every Funke program (game or editor) starts in the same place: a single `Main()` function (in `EntryPoint.hpp`). The very first things it does are:

1. **Initialize the core** – low-level setup (memory, assertions, logging).
2. **Check the native ABI** – reject an incompatible engine/application binary combination.
3. **Capture the command line** – arguments like `--project="C:/path"` are stored so the rest of the engine can read them.
4. **Create the application** – calls `CreateApplication()`, which builds the game's `Application` object.

If anything throws an error during the whole run, it is caught here and logged, so the game fails cleanly instead of crashing silently.

### Finding your project

Before the engine fully starts, the runtime decides **which project to run** (in `RuntimeApplication`):

- If you pass `--project="<path>"`, that folder is used.
- Otherwise it looks **next to the `.exe`** for a project.

The runtime mounts any asset bundles before reading `project.json`. This file supplies the window, splash and scene settings. A malformed project, or a missing project explicitly selected with `--project`, fails startup. Only when no project was explicitly requested and no project file exists beside the runtime does it warn and use the built-in sample scene.

### Starting the subsystems

`Application::Run()` first initializes the asset loader. Then `Application::Initialize()` starts the configured subsystems **in a fixed order**. Later systems depend on earlier ones; the renderer, for example, needs the window and graphics device.

| # | Subsystem | What it does |
|---|-----------|--------------|
| 1 | **Profiler** | Performance measurement (only in profiling builds). |
| 2 | **Job System** | The worker-thread pool for multithreaded work. See [Job System](Job-System.md). |
| 3 | **Frame Arenas** | Fast per-frame scratch memory. |
| 4 | **Window** | Opens the OS window and input via **SDL3**. |
| 5 | **Render API** | Starts the graphics device — **WebGPU (via Dawn)**, which picks Direct3D 12 / Vulkan / Metal under the hood. |
| 6 | **Texture Manager** | Loads built-in textures, manages GPU textures. |
| 7 | **Shader Manager** | Loads and manages shaders. |
| 8 | **Scene renderers** | Renderer2D and Renderer3D, according to the active engine modules. |
| 9 | **Gizmo Renderer** | Debug shapes/lines (optional in runtime). |
| 10 | **GUI Renderer** | The ImGui layer used for on-screen UI/overlays. |
| 11 | **Physics 2D** | The Box2D service. Jolt's 3D worlds are created per scene when physics first runs. |
| 12 | **Font Manager** | Loads and bakes fonts for text rendering. |
| 13 | **Built-in asset registration** | Registers engine assets; project assets are indexed when the project loads. See [Assets](../Assets/Assets.md). |
| 14 | **Audio Manager** | Starts the audio device (via miniaudio). |

Some of these can be turned off through the application's configuration (for example, a headless server build may disable the window and audio).

### Caches that keep starts fast

| Cache | Where | What it skips |
|---|---|---|
| Compiled shaders and pipelines | `%LOCALAPPDATA%\Funke\ShaderCache` (the platform's local app data elsewhere; not on Web) | WGSL translation and the D3D/Vulkan/Metal shader compiler on every launch, 0.4–0.9 s in a 3D game or the editor. Pruned to 256 MiB once it passes 512 MiB, at most once a day. `FUNKE_NO_SHADER_CACHE=1` turns it off. |
| Engine DLL fingerprint | `%LOCALAPPDATA%\Funke\Cache\engine-sha256.txt` | Hashing `Funke-Engine.dll` for package compatibility, keyed by its path, size and write time. |
| Scene file index | in memory | Finding a scene's `.scene` file by name walked the whole Assets tree per scene; the index is re-checked through directory write times and rescanned on a miss. |
| Launcher script stamp | `<project>/.funke/build/play-scripts-<config>.stamp` | `dotnet build` on **Play** in the Launcher when no script, package, project file, define or SDK changed since the last one and the game assembly is untouched. A `.csproj` with own targets, project references or files outside `Assets` is always built. Delete the file to force a build. |
| MSBuild location | `%LOCALAPPDATA%\Funke\Cache\msbuild.txt` | Asking `vswhere` on every Open and Play; asked again when a Visual Studio installation changes. |
| Asset registry snapshot | `<project>/.funke/asset-registry.cache` | Reading every `.meta`; a directory walk supplies each `.meta`'s write time and size, so unchanged ones need no further file access. |

On a scan of at least 64 assets with workers available, the registry reads and parses uncached metadata files in parallel. GUID assignment, duplicate repair and publication still follow directory traversal order. Smaller projects and players without workers keep the sequential path. A valid shipped manifest still avoids the initial directory walk. See the [startup measurements](Startup-and-Prefab-Measurements-2026-12.md#startup-scenes).

Profiling builds (Debug/Release) use Tracy with the operating system's clock (`TRACY_DISALLOW_HW_TIMER`), which needs no 200 ms timer calibration when `Tracy.dll` loads.

---

## Stage 2 — Load

Once the subsystems are up, the runtime prepares your actual game.

### Configure scenes

The runtime calls `ConfigureScenes()`, which:

1. Puts the game into **play mode** immediately (a shipped game is always "playing").
2. Decides the **startup scene** using this priority:
   1. `StartupScene` from `project.json`, otherwise
   2. the last opened scene, otherwise
   3. a scene literally named `"SampleScene"`.
3. **Registers** every scene listed in the project's build scene list, and wires each one so that loading it reads the matching `.scene` file from disk.

At this point scenes are *registered* (the engine knows they exist and how to load them) but **not yet loaded**.

### Load packages

The runtime then calls `PackageHost::LoadAll()`. It discovers native package libraries, verifies their `.funkeabi` metadata against the running engine, and calls `FunkePackage_OnLoad()` on accepted libraries. Package filenames use the platform's shared-library extension.

**Packages must load before any scene loads**, because a scene may contain components that a package defines. If the package isn't loaded first, the engine wouldn't know how to recreate those components. See [Writing Packages](../Packages/Writing-Packages.md).

### Splash screen (optional)

If your project enables a splash screen, the runtime pushes a **splash layer** and defers startup-scene loading until that layer detaches. While the splash shows, the runtime already parses the startup scene on a worker and decodes its textures on the job system, so the load after the splash only uploads them. While the logo stands still, it also loads `Funke-ScriptCore.dll` and the game assembly. No scene, system or script runs early. The host can also call `RequestStartupLoad()` to start loading while its splash remains visible, as the editor/launcher loading flow does. The load runs on the first eligible frame; game time is reset after it completes.

### Load the startup scene

Whether immediately or after the splash, the engine loads the startup scene. Loading a scene means:

1. **Instantiate** the scene (create its systems and an empty entity world).
2. **Deserialize** the `.scene` file — recreate every saved entity and its components. The textures the file references are read (`.meta` and image) on job workers in parallel while entities are created; the main thread only uploads them.
3. Set up the default camera when needed, then fire `ScenePreStartEvent`.
4. **Awake** and **Start** enabled systems, commit the scene to the loaded set, and fire `ScenePostStartEvent`.

See [Scenes](Scenes.md) for the full scene lifecycle.

### Start scripting

For C# on desktop, the managed host starts CoreCLR via hostfxr on another thread as soon as the project is known, while the window and renderer start (projects without the C# module and the Launcher skip this). It then loads `Funke-ScriptCore.dll` and the game assembly, and connects the native and managed APIs. The [scripting guide](../Scripting/Scripting.md) describes application, scene and entity callbacks. Android, iOS and Web use the [Mono platform package](../Editor/Platform-Packages.md) for C#. Desktop projects with `.bolt` assets also use the [Bolt compiler host](../Scripting/Bolt.md).

---

## Stage 3 — The main loop

Now the game is live. The engine runs the same loop every frame until the window is told to close. Each frame does this, in order:

```
┌────────────────────────────── one frame ──────────────────────────────┐
│ 1. Input    │ snapshot last frame's input, poll OS events, update state │
│ 2. Fixed    │ run FixedUpdate as many times as needed (physics-rate)    │
│    Update   │ — a fixed timestep, independent of frame rate             │
│ 3. Update   │ audio · global scripts · game logic · scene systems       │
│             │ · transform synchronization · pre-render prep             │
│ 4. Render   │ 3D and 2D scenes · world/screen UI · gizmos                │
│ 5. Present  │ swap the buffers — the finished frame appears on screen    │
└────────────────────────────────────────────────────────────────────────┘
```

A few details worth knowing:

- **Fixed Update** uses an accumulator. If the game runs fast, fixed update might run zero or one time per frame; if a frame was slow, it may run several times to "catch up." This keeps physics and gameplay stable regardless of frame rate.
- **Update** is where most game logic happens — your scripts' `OnUpdate`, scene systems, and so on.
- Before variable updates, the engine publishes completed asset work and pumps asynchronous scene loads. See [Asynchronous loading](Scenes.md#asynchronous-loading) for the work spread across frames and the operations that can still block.
- If a splash was shown, the deferred scene load is triggered early in this stage on the first eligible frame.
- The loop ends when you close the window (or the game calls quit).

---

## Stage 4 — Shutdown

When the loop ends, scenes unload and systems receive `OnDestroy`; packages receive `FunkePackage_OnUnload`. Pending asset-loader work is stopped before the asset managers and graphics device are destroyed. The remaining subsystems shut down and the core shutdown guard runs last.

The native allocation tracker has process lifetime. Its final `Allocator::Shutdown()` disables tracking permanently and retains the one `AllocatorData` object, mutex and remaining map nodes so late allocator calls cannot lock freed storage. Later allocations use the raw allocator; calling `Init()` again does not create another tracker or restart its counters. Scene/project reloads occur inside this core lifetime. A shutdown report lists allocations still live at that instant, which must be distinguished from growth across repeated scene cycles and from this retained bookkeeping.

Native diagnostics should read `Memory::GetAllocationStatsSnapshot()` once and use both counters from that value. The legacy reference-returning `Memory::GetAllocationStats()` is deprecated because it races with allocation updates; its symbol remains available for compatibility. The snapshot describes tracked allocations, not total process or GPU memory.

`Memory::GetAllocatorRetention()` separates intended retention from leak candidates, read under the tracker lock and valid after shutdown:

| Field | Meaning |
| --- | --- |
| `LiveAllocations`, `LiveBytes` | Tracked blocks not yet freed. Growth between equal cycles (after a warm-up cycle) points to a leak. |
| `Categories` | Per-category statistics entries; bounded by the distinct category strings. |
| `BookkeepingHeapBytes` | Heap bytes of the tracker's own map nodes, including the empty maps' sentinels. Returns to the same plateau after balanced cycles. |
| `ControlBlockBytes` | The static `AllocatorData` storage; 0 before the first `Init()`. |
| `RetainedBookkeepingBytes()` | Control block plus remaining map nodes: what the tracker keeps after shutdown by design. |

After `ShutdownCore()` the live counts and categories are 0, and only the control block and the map sentinels remain. With `FUNKE_MEMORY_REPORT=1` the shutdown prints that byte count. The measured values are in [Memory and resource lifetime verification](../Editor/Memory-Lifecycle-Verification.md#allocator-retention-after-shutdown-13-december-2026).

---

## Quick reference: the boot order

```
Main()
 ├─ InitializeCore, ABI check, capture command line
 ├─ CreateApplication()  → mount bundles, load project.json
 └─ Application::Run()
     ├─ AssetLoader::Initialize()
     ├─ Initialize()
     │   ├─ Profiler → JobSystem → FrameArenas
     │   ├─ Window (SDL3) → Render API (WebGPU/Dawn)
     │   ├─ Textures → Shaders → Renderer2D / Renderer3D → Gizmos → GUI
     │   ├─ Physics2D → Fonts → Asset Registry → Audio
     │   ├─ ConfigureScenes()   (choose + register startup scene)
     │   ├─ ConfigureLayers()   (push splash if enabled)
     │   ├─ PackageHost::LoadAll()
     │   └─ Load startup scene (now, or after splash) → start scripts
     └─ Main loop:  input → fixed update → update → render → present
```

---

## Related pages

- [Scenes](Scenes.md) — how scenes load and what their lifecycle looks like.
- [ECS](ECS.md) — entities and components, the contents of a scene.
- [Assets](../Assets/Assets.md) — how textures, audio, fonts, etc. are found and loaded.
- [Scripting](../Scripting/Scripting.md) — the C# scripts that run during the loop.
- [Writing Packages](../Packages/Writing-Packages.md) — code loaded at the package step.
- [Job System](Job-System.md) — the worker threads started early in boot.

## Editor and Launcher source ownership

`LauncherSettings` owns persisted launcher values, their existing JSON format and legacy-file migration, plus project-directory naming conventions. `LauncherLayer` owns the UI and async project workflows and delegates settings load/save to this object.

The launcher's implementation is split by responsibility under `Funke-Launcher/src/`:

| Source | Responsibility |
|---|---|
| `Systems/LauncherLayer.cpp` | Layer lifecycle, main panel, navigation and error popup |
| `Systems/LauncherLayerProjects.cpp` | Project list/grid, thumbnails, sorting and project information |
| `Systems/LauncherLayerProjectDialogs.cpp` | Create, rename, duplicate and delete dialogs |
| `Systems/LauncherLayerProjectTasks.cpp` | Creation/duplication workers, Git initialization and deletion from disk |
| `Systems/LauncherLayerLaunch.cpp` | Prepare/build/start workflow, progress and automation reports |
| `Systems/LauncherLayerTemplates.cpp` | Template browsing, editing, saving and refresh workers |
| `Systems/LauncherLayerAssetLibrary.cpp` | Library manifest, download/import workers and library UI |
| `Systems/LauncherLayerSettings.cpp` | Settings page, theme application and language restart |
| `Gui/LauncherUI.hpp/.cpp` | Shared palette, form controls, buttons and thumbnail drawing |

Layer state remains in `LauncherLayer.hpp`; shared UI helpers have one implementation in `LauncherUI.cpp`, including the form-row state.

Project operations retain the public `Project/FunkeProject.hpp` API. Their implementation under `Funke-Engine/src/Project/` is separated into:

| Source | Responsibility |
|---|---|
| `FunkeProject.cpp` | Settings accessors, build/platform definitions and path resolution |
| `FunkeProjectSerialization.cpp` | Project JSON validation, preservation, migration, loading and saving |
| `FunkeProjectScaffold.cpp` | Project creation/duplication, template copying and generated starter files |
| `FunkeProjectManaged.cpp` | Managed SDK/solution migration, IntelliSense definitions and ScriptCore package refresh |
| `FunkeProjectNative.cpp` | Native script discovery, source migration and CMake/bootstrap generation |
| `FunkeProjectBuild.cpp` | Tool discovery, build invocation, package workspace preparation and build automation |

`FunkeProjectInternal.hpp` declares helpers shared between these translation units in `Funke::ProjectInternal`; it does not add exported engine API. Project JSON and generated project formats are unchanged by this source split.

The editor Inspector is `Funke-UIEditor/src/InspectorPanel.cpp`. Entities and Inspector script drops share `Scripting/ScriptAttachment`, so attachment behavior is maintained once.
