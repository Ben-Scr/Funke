---
name: funke-debug
description: "Diagnose Funke crashes, rendering failures and performance regressions using tagged logs, assertions, dumps, memory tracking or a debugger."
---

# Debugging Funke

Start with the failing session. [Funke logs](../ai-debug-logs/SKILL.md) lists platform paths, rotations, filters and run capture.

## Where output goes

| Sink | What lands there |
|---|---|
| Native file and stdout | All loggers and levels. `Core/Log.cpp` sets up the file on a best-effort basis. The console uses color to indicate severity. |
| Editor **Log** panel | All loggers, `FNK_CORE_*` included (`LogBuffer`, the `Log::OnLog` subscriber in `Funke-UIEditor/src/EditorContext.cpp`). The source column shows the line's `[Tag]`, otherwise `Game` for client lines and `Engine` for the rest. |
| Shipped runtime | Stats, logs and profiler visibility depend on `showRuntimeStats`, `showRuntimeLogs` and `profiler.enableInRuntime`. See Overlays below. |
| `funke editor logs` (Editor Bridge) | The last 4000 lines of **one open editor** (core + game), per process: `--level warning`, `--contains <text>`, `--since <n>` (number from the previous answer), `--follow`. The shared `Funke-Editor.log` mixes every editor instance; this doesn't. Reproduce in that editor with `funke editor play` / `input` / `exec` (`funke-build-engine`). |

## Logging macros (`Core/Log.hpp`)

```cpp
FNK_CORE_WARN_TAG("Renderer2D", "No pipeline for format {}", fmt);  // engine
FNK_WARN_TAG("Game", "Player {} spawned", id);                      // client
```

- Levels: `TRACE`, `INFO`, `WARN`, `ERROR`, `FATAL` (→ spdlog critical). There is no `CRITICAL` macro.
- Families: `FNK_CORE_<LVL>[_TAG]`, `FNK_<LVL>[_TAG]`, `FNK_CONSOLE_LOG_<LVL>` (no `_TAG` variant).
- Format strings are compile-time checked fmt. A prebuilt `std::string` may only be passed alone (`FNK_INFO_TAG("Window", msg)`); never concatenate and then add `{}` args.
- C# `Log.Info/Warn/Error` → client logger with tag `Script` (`ScriptBindingsScene.cpp`), so it shows in the Log panel and the log file.
- Use a `_TAG` with the subsystem/class name so the file is greppable.

## Assertions — live in every config

`Core/Assert.hpp` / `Core/Assert.cpp`:

```cpp
FNK_ASSERT(ptr, FunkeErrorCode::NullReference, fmt::format("Widget {} was null", id));
```

- `FNK_ASSERT`, `FNK_CORE_ASSERT`, `FNK_VERIFY`, `FNK_CORE_VERIFY` are all compiled in all configurations and behave the same: log `<KIND> failed: (expr) | [Code] msg @ file:line (function)` as a core error, then
  - **Debug and Release:** `FNK_DEBUG_BREAK` (`__debugbreak()` on Windows, `raise(SIGTRAP)` elsewhere), followed by `std::terminate()` if execution resumes. Windows failures are captured by the crash reporter; POSIX `SIGTRAP` is not among its installed fatal-signal handlers.
  - **Dist:** log and **continue**. Code after the assert still runs in shipped builds.
- Grep the log for `ASSERT failed` / `VERIFY failed` to find the site.

## Exceptions

- `FNK_THROW(code, msg)` → `FunkeException` (`Core/Exceptions.hpp`). Notable thrower: `Scene::GetComponent<T>` on an invalid entity (`Cannot get component from invalid entity.`) or a missing component (`Component of type '...' not found on entity.`).
- `Application` wraps layer callbacks and renderer/gizmo/gui begin/end in `FUNKE_TRY_CATCH_LOG`, so these usually surface as a core `Exception: <what>` line, not a crash. The frame keeps going with partial work.
- Exceptions thrown from script callbacks log `Exception in OnUpdate(): ...` in full three times per callback + type + throw site, then a `... repeated N more time(s) in the last 5s` summary (`ScriptExceptionLog.cs`); the first report is the one to read.
- Native script bindings go through `FNK_GUARDED_BINDING` (`Scripting/ScriptBindingGuard.hpp`): a throw logs `[ScriptBinding] exception in <signature>: ...` and returns a default value to C#.

## Crash dumps (`Core/CrashReporter.{hpp,cpp}`)

- Installed by `InitializeCore()` (`Core/Base.cpp`) right after `Log::Initialize()`.
- Windows: unhandled SEH exceptions, `std::terminate`, pure-virtual calls, CRT invalid-parameter and `SIGABRT` all write a minidump (data segs + indirectly referenced memory + thread info) to
  `%LOCALAPPDATA%\Funke\CrashDumps\<exe-stem>_<FNK_BUILD_ID>_<timestamp>.dmp`
  and log `[CrashReporter] Wrote minidump to <path>` (FATAL) before flushing. Only the first crashing thread writes a dump. `FNK_BUILD_ID` (e.g. `2026.1.0-beta.1+29bd8b4d6bdb.dirty.<hash>`) names the commit the binary came from.
- Linux/macOS: fatal signals (`SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL`, `SIGBUS`, on an alternate stack) and `std::terminate` print `[Funke] fatal signal: ...` / `[Funke] std::terminate called` to stderr and write a text report `<exe-stem>-<timestamp>.crash.txt` (version, commit, reason, symbolized backtrace) into the same `Funke/CrashDumps` folder under the platform's local-app-data dir. No minidump. Other platforms only get the stderr line.
- Open a `.dmp` in Visual Studio (File > Open), "Debug with Native Only", symbol path = the matching `bin\<Config>-windows-x86_64\<Project>\` folder. Debug/Release always have PDBs; in Dist only `Funke-Engine` and `Funke-Runtime` (the shipped game) keep symbols, Editor/Launcher Dist don't.
- The editor also autosaves unsaved scenes every 30 s to `<project>/.funke/Recovery` and offers Restore on next open.

## Common failure modes

1. **Nothing renders / black view** — no main camera: `Camera2DComponent::GetMain()` resolves through the active scene (`Scene::GetMainCamera()`, first `Camera2DComponent` without `DisabledTag`); if it's null or `!IsValid()`, `Renderer2D::BeginFrame` returns early. A sprite with an invalid texture handle still draws (falls back to the default Square texture), so "invisible" usually means camera, culling, sorting layer, or alpha.
2. **WebGPU errors** — there is no OpenGL/`glGetError` anymore. Dawn errors arrive through the device callbacks in `Graphics/Backend/WebGPUApi.cpp`: `[WebGPUApi] WebGPU [Validation]: ...`, `[OutOfMemory]`, `[Internal]`, or `Device lost (...)`. Startup lines report `D3D compiler preload`, `Vulkan loader preload`, `RequestAdapter failed`, and the chosen adapter/backend. Pass-level causes and fixes: `funke-rendering`.
3. **Stale entity handle** — check `scene.IsValid(handle)`; use `HasComponent<T>` / `TryGetComponent<T>(e, ptr)` when absence is expected.
4. **Main-thread asserts** — `AudioManager`, `RenderSettings` and others assert or return `WrongThread` off the main thread; job-system workers (`Jobs/`) must not call them.
5. **Missing engine assets** — `FunkeAssets` resolves next to the exe, then one level up (`bin\<cfg>\FunkeAssets`) via `Path::ResolveFunkeAssets`. Log line: `FunkeAssets root not resolved — default textures unavailable`. Project assets resolve by GUID: `funke-assets-and-content`.
6. **"My fix has no effect"** — the editor loads `bin\<cfg>\Funke-Editor\Funke-Engine.dll`; building `Funke-Engine.vcxproj` alone leaves the old DLL there. Copy/rebuild per `funke-build-engine`.
7. **Cryptic compile errors in a new engine `.cpp`** — missing `#include "pch.hpp"` as the first line (`funke-code-style`).
8. **Startup assert about an EnTT group** — something else created an owning group over `Transform2DComponent` / `SpriteRendererComponent`; `Renderer2D` owns that pair (`funke-rendering`).

## Memory

- Global `new`/`delete` tracking only in **Debug on Windows** (`FNK_TRACK_MEMORY` + `FNK_DEBUG`, `Core/Memory.cpp`). `Allocator::GetAllocationStats()` returns `std::map<std::string, AllocationStats>` (per category; fields `TotalAllocated`, `TotalFreed`). `Memory::GetAllocatorRetention()` splits leak candidates (`LiveAllocations`/`LiveBytes`: compare equal cycles after a warm-up) from intended retention (`RetainedBookkeepingBytes()`: static control block + map sentinels, kept after shutdown by design).
- Cheaper signals in any dev build: profiler modules `Total Memory` (working set MB), `Texture Memory` (`TextureManager::GetTotalTextureMemoryBytes()`), `Entity Count`; the stats overlay shows process working set and private commit.
- Frame arenas (`Memory/FrameArenas`) reset every frame — spans built from them (e.g. gizmo geometry) must not be cached across frames.

## One-shot timing

```cpp
#include "Utils/Timer.hpp"
Timer t;  /* work */  FNK_CORE_INFO_TAG("Perf", "Took {} ms", t.ElapsedMilliseconds());
// also ElapsedSeconds(), ElapsedMicroseconds(), Reset(), Pause()/Continue()

#include "Utils/ScopedTimer.hpp"
{ ScopedTimer st("Perf", "Rebuild atlas"); /* work */ }  // logs "<desc> - <n>ms" via FNK_INFO_TAG (client → Log panel)
```

For anything that should stay in the code or show in the Profiler panel / Tracy, use `FUNKE_PROFILE_SCOPE` (`funke-add-profiler`).

## Overlays

`Funke-Engine/src/Diagnostics/StatsOverlay` (FPS, CPU main ms, render-thread ms, tris/verts, screen size, working set, private commit, playing audio, entities) and `LogOverlay`. Compiled into Editor and Runtime directly (excluded from the engine DLL). Runtime: F6 stats, F7 logs, Ctrl+F6 profiler. Editor: Ctrl+F6 opens the Profiler panel; the Game View hosts the stats/log overlays.

## Debugger

1. Open `Funke.sln` in VS2022. Set `Funke-Editor` as startup project; Debugging > Command Arguments: `--project="C:\path\to\MyGame"` (without it the editor logs `No project specified` and runs on fallback paths). `Funke-Runtime` takes the same `--project=`; `Funke-Launcher` needs none.
2. Debug = unoptimized; Release = optimized **with** symbols (best for perf issues); Dist = fully optimized, symbols only for Engine/Runtime.
3. C# scripts run on CoreCLR inside the editor process: attach to `Funke-Editor.exe` with the **Managed (.NET Core)** code type (or Native + Managed for mixed stacks).
4. Reproduce in the smallest relevant suite with `scripts\dev\Test.ps1`. See [engine builds and tests](../funke-build-engine/SKILL.md) for filters and CI equivalents.
