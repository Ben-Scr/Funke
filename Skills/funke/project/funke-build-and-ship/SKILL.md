---
name: funke-build-and-ship
description: "Export a Funke game for desktop, mobile or web. Configure build profiles, scene inclusion, platform packages and shipped runtime settings."
---

# Building & Shipping a Funke Game

A shipped desktop Funke game contains **`Funke-Runtime`**, the required libraries, scripts and pruned project assets. Assets ship loose by default, or in optional **`.fbundle` archives** with optional lossless LZ4 or Zstandard compression. Serialized scenes, prefabs and data assets are converted to binary in the staged copy. Platform builders package that content into their target format. The **Build** panel exports it; **build profiles** select the platform, backend and packaging options.

## Build profiles (`.build`)

A profile is a tiny file under the project's `BuildProfiles/` folder, one per `.build`. Schema (`FunkeBuildProfile`):

```json
{
  "name": "Windows",
  "platform": "Windows",          // Windows | Linux | MacOS | Android | IOS | VisionOS | Web
  "renderBackend": "Direct3D12",  // must be allowed for the platform (else coerced on load)
  // optional test/QA switches; unset = follow project.json (FunkeBuildProfile::ApplyTo)
  "configuration": "Debug",       // Debug | Development | Release
  "defines": ["FUNKE_TEST"],      // added to customDefines for this build
  "showRuntimeStats": true, "showRuntimeLogs": false,
  "devConsole": true,             // ` console + F8 physics overlay
  "isolatedPrefs": true           // PlayerPrefs/SaveData under Profiles/<profile name>
}
```

- `FunkeBuildProfile::WriteDefaultProfiles` scaffolds **Windows + Linux + macOS** profiles on project creation (skips existing files; a project template's `BuildProfiles/` replaces them).
- **Allowed backends are per-platform** (`AllowedBackends`): Windows → D3D12/D3D11/Vulkan/OpenGL; Linux → Vulkan/OpenGL; macOS/iOS/visionOS → Metal; Android → Vulkan/OpenGLES; Web → OpenGLES. `FunkeBuildProfile::Load` coerces a backend outside the list to the first allowed entry and logs a `Build` warning — `Auto` is in no list, so a profile never keeps it. The Build Profiles panel only offers allowed backends and re-coerces when the platform changes. A build always ships the profile's backend.
- Platform enum values are **stable integers** — don't renumber (existing `.build` files depend on them).
- The active profile is `project.json` → `activeBuildProfile` (name) and the `buildProfile` (`Debug` | `Development` | `Release`) / `renderBackend` keys. `GameBuilder::Prepare` folds the active profile's switches into the build snapshot only; `Request::ConfigurationOverride` (CLI `--debug/--development/--release`) wins over the profile's `configuration`.
- Debug/QA tooling a profile can switch on (dev console, `[DevCommand]`, physics overlay, `--prefs-profile`, `--input-script`, `--screenshot-at`, `--fixed-step`) is described in `Github-Docs/Documentation/Editor/Testing.md`; engine code in `Funke-Engine/src/DevTools/`.

Manage profiles in the editor's **Build Profiles** panel (create / duplicate / delete / rename, pick platform + backend).

## What a build produces

From the **Build** panel: choose a profile, set the **scene list** (`buildScenes`, first enabled entry becomes the shipped startup scene), pick an output folder, **Build** (or **Build & Run**). The editor then:

1. **Compiles the C# script assembly** (`<Name>.dll`) with `FUNKE_BUILD` defines (below). Configuration follows the profile (`FunkeProject::GetBuildConfigurationFor`): **`Release` → `Dist`**; **`Debug` → `Debug`** (debug runtime + PDBs of runtime, engine, ScriptCore and the user assembly; needs engine sources or a `Runtime-Debug` folder, links the non-redistributable debug CRT); **`Development` → the editor's own configuration** (`FunkeProject::GetActiveBuildConfiguration()` = `FNK_BUILD_CONFIG_NAME`).
2. **Builds and stages native C++ scripts** when present. Android, Web, iOS and the experimental visionOS package compile project sources into the player with the target toolchain. These builders need the source SDK and a manifest with `nativeScripts = "1"`. The visionOS preview also requires the iOS package, C# disabled and no Bolt scripts. Desktop exports build on the matching host using an isolated `NativeScripts/build-export` tree and the export configuration. Release uses Dist with `FUNKE_BUILD_RELEASE`; other configurations use the development native profile. An installed engine needs native development support and a compiler.
3. **Copies the `Funke-Runtime` executable** for the target platform (`Runtime-Dist` for Release, `Runtime-Debug` for Debug, `Runtime-Development` for Development, when no freshly built runtime is found).
4. **Stages reachable assets** from `Assets/` and `FunkeAssets/`. `Editor/BuildAssetPruning.cpp` follows GUIDs, paths and scene names from enabled build scenes, `project.json`, C# literals and `AssetManager.FindAll<T>`. Unreferenced assets and source scripts are omitted. `Assets/StreamingAssets/` always ships loose for computed paths and direct filesystem access. If pruning fails, the build includes all assets and logs a warning.
5. **Converts serialized assets to binary** in the staged copy, then **writes the boot config** the runtime reads (scene list, startup scene, window/splash/branding). The project's source assets keep their format.
6. **Optionally bundles assets** after staging and conversion: `bundleAssets` and `compressAssetBundles` in `.build` both default to `false`; `assetBundleCompression` selects `"LZ4"` (default for older profiles) or `"Zstd"`. The standard runtime mounts bundles before loading the project; `File` and the asset APIs read their virtual paths. Bundle compression is lossless, not encryption.

The output is a distributable folder. Ship it in full, including runtime libraries, script assemblies, asset bundles or loose content, and licenses. Desktop profiles include the private .NET runtime by default (`bundleDotNetRuntime: true`), trimmed to what the game's assemblies reach (`trimDotNetRuntime: true`, about 12 MB instead of 76 MB; turn it off if a script reaches .NET types only by name and fails in the export).

**Without clicking (CI, agents):** `Funke-Editor.exe --project=<root> --build [--build-profile=<Name>] [--build-output=<dir>]` runs the same pipeline once the project has loaded and quits with exit code `0`/`1` (`Funke-UIEditor/src/UIEditorApplication.cpp`). Default profile: the active one, else the first profile for the host desktop platform; default output `<root>/Builds/<Profile>`. No Explorer window opens and no modal dialog blocks. Keep the output path short — Dawn's license tree can exceed Windows' 260-char limit under long paths. Built games accept `--scene=<Name>`, `--quit-after=<seconds>` (wall clock), and the game-clock test options `--input-script=`, `--screenshot-at=`, `--screenshot-dir=`, `--fixed-step=`, `--quit-at=`, `--exec=` and `--prefs-profile=` (`DevTools/RunAutomation.hpp`).

### Android, iOS, Web: platform packages

Only the editor's own desktop platform builds natively (`BuildPlatformSupport::IsHostDesktop`). Every other platform comes from a **platform package** (`platforms/Funke.Platform.{Android,iOS,Web}`, or `%LOCALAPPDATA%\Funke\Platforms`, or `FUNKE_PLATFORM_PACKAGES`), discovered by `Project/PlatformPackages.{hpp,cpp}`; without one the platform is greyed out. For those builds the editor stages platform-neutral content into `<output>/.funke-content` (project.json, Assets with binary scenes, FunkeAssets, `bin/<cfg>/*.dll`, Funke-ScriptCore.dll, Licenses) and runs the package's Python builder (`Editor/PlatformBuilder.cpp`, protocol in `scripts/platform/funke_platform_sdk/protocol.py`), which compiles the engine for the target via `cmake/FunkeEngine.cmake` and writes the artifact (APK / Xcode project or .app / static site).

- Per-platform settings: `"platformOptions": { ... }` in the `.build` file → `options` in the build request (keystore, `orientation`, `developmentTeam`, `dotnetSdk`, `debugSymbols`, ...). `env:NAME` reads a value from the environment — use it for passwords. Each builder's `describe` lists its options; the Build Profiles panel shows them plus the builder's `check` results.
- A package-platform profile's `renderBackend` goes only into the staged project.json; it must not change the live project, whose backend the editor uses for itself.
- Script languages are project modules (`Funke.Scripting.CSharp`, `Funke.Scripting.Bolt`; `funke package remove Funke.Scripting.CSharp`). With C# off an export has no `Funke-ScriptCore`, bundled `dotnet` folder or `nethost.dll`, Android links no Mono (APK 31.7 → 14.7 MB for an empty game), and leftover `.cs` files stop the build. The build request carries the enabled languages as `"scripting": ["csharp", "bolt"]` (`BuildRequest.uses_scripting`). iOS leaves Mono out the same way (`FUNKE_PLAYER_MONO`), not yet built on a Mac or run on an iPhone.
- C# off-desktop runs on Mono (`platforms/Funke.ScriptRuntime.Mono`, a `build-component`). Android Release builds AOT-compile the game assemblies, Funke-ScriptCore and their direct framework references (Mono AOT, `Builder/mono_aot.py`, cached in `PlatformCache/Android/aot`); options `aot` / `aotLlvm` (LLVM is opt-in: Mono's arm64 LLVM code passes stack-spilled float structs differently from its JIT/AOT code, which broke Ion Relay's rendering); the player log says `Mono runtime started (android-arm64, AOT: N ...)`. Web + C# needs the .NET 11 SDK with `wasm-tools`: the engine is compiled to `FunkeWeb.a` with that SDK's Emscripten and `dotnet publish` relinks it with the runtime. `Builder/WasmCalliSignatures` turns every `delegate* unmanaged` / `[UnmanagedCallersOnly]` signature into a placeholder `[DllImport]` so the SDK generates the wasm trampolines — a new function-pointer signature needs no manual step. The Web option `precompileScripts: true` compiles all C# to WebAssembly (Mono AOT) instead of interpreting it: 2 to 5 times as fast, engine file about twice as large (17 → 36 MB in Fuseline), export 1–2 minutes longer; off by default.
- The Android builder currently targets API 36 (`Builder/android_toolchain.py::TARGET_SDK`) and links for 16 KB pages (`ANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES`). Check current store requirements when preparing a publication. Release also writes `<Game>.aab` for Play (`Builder/android_bundle.py`: aapt2 `--proto-format` → base module → bundletool → jarsigner with the profile keystore); option `appBundle` forces it on/off. A Play upload needs the user's own keystore (`keystore`, `keyAlias`, `keystorePassword: "env:..."`) and a growing `versionCode`; the debug key only warns.
- Packages contribute Android code through `android = { java, maven, manifest, placeholders }` in `funke-package.lua` (`Builder/android_libraries.py`, `android_maven.py` with `Android/maven.lock.json`, `android_manifest.py`); scripts call it via `AndroidBridge.Call` / `Subscribe`. Ads: `Funke.Ads` source in the package repository (AdMob + UMP consent, simulated in the editor); add it locally until a release appears in the registry index. App ID = profile option `admobAppId`. Details in `funke-author-package`.
- First build per platform compiles SDL3/Dawn and caches them in `%LOCALAPPDATA%\Funke\PlatformCache`. Builder logs: `PlatformCache\<Platform>\work\<hash>\build.log`.
- Testing a Web build: serve the folder over HTTP (not `file://`). The editor's Web preview (`platforms/Funke.Platform.Web/Builder/preview.py`) serves on loopback with `Cache-Control: no-store`; use equivalent cache behavior when serving manually.

User docs: `Github-Docs/Documentation/Editor/Platform-Packages.md`.

At runtime, `Funke-Runtime` reads the project's `buildScenes` + `startupScene` and registers/loads scenes as in `funke-project-structure` → *How scenes register at runtime*. List every intended shipping scene explicitly. `SceneManager.LoadScene` can also register other shipped `.scene` files by name; pruning follows reachable GUID/path/name references in serialized assets and C# literals, so those references can retain additional scenes. Arbitrary computed names do not ensure inclusion.

## Shipped-game settings (in `project.json`)

These control how the built game looks and behaves (full list + defaults in `funke-project-structure`). The ones that matter most for shipping:

| Field | Effect |
|---|---|
| `buildScenes` / `startupScene` | shipping roots and startup; the builder sets startup to the first enabled scene |
| `buildWidth` / `buildHeight` (+ min/max) | window size |
| `buildFullscreen` / `buildFullscreenMode` | `Exclusive` \| `BorderlessWindowed` \| `Maximized` |
| `buildResizable` / `buildRunInBackground` | window behavior |
| `executableName` / `buildVersion` / `buildCompany` | exe name + metadata |
| `appIcon` | window/exe icon (project-relative image) |
| `splashScreen { … }` | startup splash (image/text/colors/durations/fades) |
| `showRuntimeStats` | FPS/frame-time overlay in the shipped build (unset = on for Development, off for Release) |
| `showRuntimeLogs` | log console in the shipped build (unset = on for Development, off for Release) |
| `graphics { postProcessingEnabled, renderScale, … }` | quality defaults (block written only when non-default; a top-level `enablePostProcessing` is legacy, read only when `graphics.postProcessingEnabled` is absent) |
| `mobileGraphics { … }` | Android/iOS only, same keys as `graphics`; absent = `graphics` without MSAA and the costly 3D effects, missing keys keep those automatic values |
| `renderBackend` | the editor's own backend (`Auto` = engine picks); a build overwrites it in the shipped copy with the profile's backend |
| `assetSerializationFormat` | source-project save format: `Json` (new projects) \| `Binary` (also the missing-key default); shipped serialized assets are converted to binary |
| `profiler.enableInRuntime` | include the profiler panel in the shipped build |

For a public release set `buildProfile: "Release"` (or `funke build --release`); the overlays are then off unless `project.json` sets them explicitly.

## Three axes — don't mix the words

| Axis | Values | Lives in | Controls |
|---|---|---|---|
| **Engine configuration** | `Debug` / `Release` / `Dist` | MSBuild `-p:Configuration` | How the engine + script DLLs are compiled; `FNK_DEBUG` / `FNK_RELEASE` / `FNK_DIST` |
| **Build profile** (`FunkeProject::BuildProfile`, Build window "Configuration") | `Development` / `Release` / `Debug` | `project.json` `buildProfile` (written only when not Development), or a `.build`'s `configuration` | `FUNKE_BUILD_*` define, shipped binaries (Release → Dist, Debug → Debug), overlay + dev-console defaults |
| **Platform profile** (`FunkeBuildProfile`, `.build` file) | platform + render backend | `BuildProfiles/*.build`, active name in `activeBuildProfile` | Target platform / backend (section above) |

## Editor vs shipped — the build defines

The C# `-p:DefineConstants=` value is assembled by `FunkeProject::BuildManagedDefineConstants(primarySymbol)` (editor contexts) or `BuildManagedDefinesForSnapshot` (`Funke-EditorCore/src/Build/GameBuilder.cpp`, ship builds from the Build panel, `--build` and `funke build`) — `%3B`-joined, in this order:

| Compile context | Primary | Config | Profile | Platform | Custom |
|---|---|---|---|---|---|
| Editor hot-reload (`ScriptSystem`), package restore (`PackageManager`), Launcher new-project starter-script compile | `FUNKE_EDITOR` | `FNK_<editor cfg>` | **always** `FUNKE_BUILD_DEVELOPMENT` | the **active build profile's** platform (`FUNKE_ANDROID`, …; `FunkeProject::GetEditorScriptTarget`), else the editor's own | `customDefines` + the active profile's `defines` |
| Build panel ship build | `FUNKE_BUILD` | `FNK_DIST` (Release), `FNK_DEBUG` (Debug), or `FNK_<editor cfg>` (Development) | effective build snapshot's `FUNKE_BUILD_DEVELOPMENT` / `FUNKE_BUILD_RELEASE` / `FUNKE_BUILD_DEBUG` | selected build profile's target platform | `customDefines` + the profile's `defines` |
| Launcher "launch runtime" | `FUNKE_BUILD` | `FNK_<launcher cfg>` | project's profile define | host platform | `customDefines` |

Editor preview **never** sees `FUNKE_BUILD_RELEASE`, whatever the project profile — Release-only code is only exercised by a real build.

**Platform simulation:** the editor plays scripts as the active build profile's platform so `#if FUNKE_ANDROID` code can be debugged without a device. `ScriptSystem::PollScriptDefines` rebuilds within a second when the define string changes (profile switch, profile platform/defines, custom defines) and rewrites `FunkeDefines.props`; the defines of the loaded assembly are stamped in `bin/<cfg>/<Name>.dll.defines`. The toolbar shows a **Simulating <Platform>** badge. C# `Application.Platform` is the simulated platform in the editor (`Funke_Application_GetPlatform`), `Application.IsSimulatingPlatform` flags it, `Engine.Platform` stays the real OS. Native `FNK_PLATFORM_*` never change.

**Native C++ scripts** (generated `NativeScripts/CMakeLists.txt`) get a different set: `FNK_DEBUG;_DEBUG` / `FNK_RELEASE;NDEBUG` / `FNK_DIST;NDEBUG` per CMake config, `FUNKE_ALL_MODULES=1`, `FNK_PLATFORM_WINDOWS` / `FNK_PLATFORM_LINUX`, `FUNKE_BUILD_${FUNKE_BUILD_PROFILE}` (CMake default `DEVELOPMENT`; editor hot-reload passes `-DFUNKE_BUILD_PROFILE=DEVELOPMENT` explicitly), and `customDefines`. There is **no `FUNKE_EDITOR` / `FUNKE_BUILD` and no `FUNKE_WINDOWS`** for native code — branch with `Application::IsEditor()` instead. The Build panel rebuilds native scripts in `build-export` and stages their library; Dist exports use the RELEASE native profile (`funke-engine-scripting`).

Generated files — **don't hand-edit**:
- `Packages/FunkeDefines.props` — rewritten by every `FunkeProject::Save()` (`WriteManagedDefinesProps`) with `$(DefineConstants);FUNKE_EDITOR;<active profile define>;<platform>;<custom>` for VS IntelliSense; older `.csproj`s get the `<Import Project="Packages/FunkeDefines.props" …>` line patched in. Real compiles pass `-p:DefineConstants=` and override it, so with profile=Release IntelliSense greys out `#if FUNKE_BUILD_DEVELOPMENT` code that the editor actually compiles.
- `NativeScripts/FunkeNativeScripts.cmake` — refreshed by `EnsureNativeScriptProjectFiles`, including project defines. The generated `CMakeLists.txt` includes it and permits project-specific additions; customized entry files are preserved, while recognized legacy generated files are migrated with source backups. Do not delete a customized CMake file to refresh defines. Pass an explicit `-DFUNKE_BUILD_PROFILE=` when configuring manually because CMake caches it.

**Custom defines** are added in the Build panel's **Defines** row (trimmed, de-duplicated, saved immediately) and stored as `"customDefines": [...]` in `project.json` (written only when non-empty). Names only — no `NAME=value` form.

## Compile-time `#if` vs runtime check

- **`#if`** when the code must not exist in the other binary: calls editor-only APIs, strips debug/cheat code from ship size, changes the assembly's surface.
- **Runtime** when the same assembly should behave differently:
  - `Application.IsEditor` (C#, `Funke-ScriptCore/Source/Funke/Core/Application.cs`) / `Application::IsEditor()` (C++, `Core/Application.hpp`). True only in the editor process: `UIEditorApplication`'s constructor and `CreateApplication` call `SetEditorHost(true)` (process-global static, so it works before the `Application` exists). Runtime and Launcher leave it false.
  - `Engine.BuildConfiguration` (C#, `Core/Engine.cs`) → `Editor` (0, editor play mode) / `Development` (1) / `Release` (2) / `Debug` (3, Debug game build), resolved at runtime from the shipped `project.json`'s profile (`Funke_Engine_GetBuildConfiguration` in `ScriptBindingsScene.cpp`). `Engine.ConfigurationName` gives the string.
- Designer-facing switches (stats overlay, logs) belong in `project.json` settings, not `#if`.

## Profile flip resets overlays

Changing the **Configuration** combo in the Build window (`Funke-UIEditor/src/BuildWindow.cpp`) resets `ShowRuntimeStats` and `ShowRuntimeLogs` to unset and saves the project, so they follow the new configuration (`FunkeProject::ResolveShowRuntimeStats/Logs`: off for Release, on otherwise) and a Release build doesn't ship the stats overlay by accident. Users can set them explicitly afterwards in Project Settings → Build (`Funke-UIEditor/src/SettingsWindow.cpp`). A new "should default differently in Release" toggle follows the same pattern: an `std::optional` on the project plus a `Resolve…()` default (like `DevConsole` / `ResolveDevConsole`), reset in that handler.

## Pitfalls

- For a missing scene, inspect the staged output and pruning report. Add an explicit build root for computed scene names.
- Distribute the complete output folder. Direct filesystem reads require loose files under `Assets/StreamingAssets/`. Use Funke's file or asset APIs for bundled paths. After loading a profile, check the resolved backend if the requested pair was invalid or set to Auto.
- **`Packages/` is git-ignored**, but the *build* still needs the compiled assembly + `Funke-ScriptCore`; build from the editor (which restores them) rather than from a bare clone.
- **Don't renumber `BuildPlatform`/serialized enums** — old `.build` and `project.json` files decode by value.
- **"Works in the editor, broken in the Release build"** — usually logic inside `#if FUNKE_EDITOR` that the game needed at runtime (move it out, or use `Application.IsEditor`), or a Release-only `#if FUNKE_BUILD_RELEASE` path that editor preview never compiled. Test by building and running the output.
- **Native scripts in a build** require the native SDK/toolchain. The Build panel compiles and stages them separately from editor hot reload. Native packages additionally need compatible `.funkeabi` sidecars and all transitive dependencies (`funke-author-package`).

## Files to know

| File | Purpose |
|---|---|
| `Funke-Engine/src/Project/FunkeProject.hpp` | `BuildProfile` enum, `ActiveBuildProfile`, `ActiveBuildProfileName`, `CustomDefines`, `ShowRuntimeStats/Logs` |
| `Funke-Engine/src/Project/FunkeProject.cpp` | `BuildManagedDefineConstants`, `GetActiveBuildProfileDefine`, `GetActiveBuildDefineConstant`, `GetManagedPlatformDefine`, `WriteManagedDefinesProps`, `BuildNativeScriptCMakeLists`, `BuildProjectJson` |
| `Funke-Engine/src/Project/FunkeBuildProfile.{hpp,cpp}` | `.build` platform/backend profiles |
| `Funke-EditorCore/src/Build/GameBuilder.cpp` | Build pipeline shared by the Build panel, `--build` and `funke build` (`Prepare`, `ResolveProfileName`, `BuildManagedDefinesForSnapshot`, runtime/asset staging) |
| `Funke-UIEditor/src/BuildWindow.cpp` | Build and Build Profiles windows (Configuration dropdown + overlay reset), `StartCommandLineBuild` |
| `Funke-Engine/src/Scripting/ScriptSystem.cpp` | Editor hot-reload `dotnet build` / `cmake -DFUNKE_BUILD_PROFILE=DEVELOPMENT` |
| `Funke-Engine/src/Core/Application.hpp`, `Funke-UIEditor/src/UIEditorApplication.cpp` | `IsEditor()` / `SetEditorHost(true)` |
| `Funke-ScriptCore/Source/Funke/Core/Application.cs`, `Core/Engine.cs` | `Application.IsEditor`, `Engine.BuildConfiguration` |

## Related skills
`funke-project-structure` (project.json + `.csproj` configs + scene registration), `funke-assets-and-content` (loose and bundled assets), `funke-make-a-game` (the end-to-end flow), `funke-engine-scripting` (how the script compiles/hot-reload run, native scripts, adding a runtime binding like `Application.IsEditor`).
