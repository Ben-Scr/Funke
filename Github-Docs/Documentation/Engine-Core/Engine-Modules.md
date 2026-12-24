# Engine Modules

World rendering, physics, the two script languages and complex text shaping are separate optional modules. A project's `modules` selection activates compiled features; it cannot add code missing from the installed engine.

| Module | Features | Requires |
| --- | --- | --- |
| `Funke.2D` | 2D transforms, sprites, cameras, particles, world-space text and picking | Core |
| `Funke.3D` | 3D transforms, cameras, meshes, materials, lights and particles | Core |
| `Funke.Physics2D` | Box2D bodies, colliders, joints, queries, events and debug drawing | `Funke.2D` |
| `Funke.Physics3D` | Jolt bodies, colliders, queries, events and interpolation | `Funke.3D` |
| `Funke.Scripting.CSharp` | C# scripts, C# Data Assets and packages with a C# layer | Core |
| `Funke.Scripting.Bolt` | [Bolt scripts](../Scripting/Bolt.md) | Core |
| `Funke.TextShaping` | [Text shaping](../Assets/Text-Shaping.md) with HarfBuzz and SheenBidi: ligatures, Arabic, Hebrew and Indic scripts, right-to-left text. Off in new projects | Core |

UI, audio, input, assets, native C++ scripts and the general fixed-update lifecycle remain available without world physics or a script language. See [Script languages](#script-languages) for what the two scripting modules switch off. `modules: []` selects the Application/UI runtime, not the separate minimal `core` build profile. Each dimension can be absent, present without physics, or present with physics: nine combinations in total. Selecting physics automatically includes its dimension; selecting a dimension does not enable physics.

## Project selection and migration

New projects use project format **4** and explicitly store `modules`, including the script languages and `Funke.TextShaping` when it is on. These are excerpts of `project.json`; each row describes a separate project:

| Project | `projectFormatVersion` | `modules` |
| --- | --- | --- |
| 2D rendering with C# and Bolt | 4 | `["Funke.2D", "Funke.Scripting.CSharp", "Funke.Scripting.Bolt"]` |
| 2D with physics, C# only, Arabic text | 4 | `["Funke.2D", "Funke.Physics2D", "Funke.Scripting.CSharp", "Funke.TextShaping"]` |
| 3D rendering, Bolt only | 4 | `["Funke.3D", "Funke.Scripting.Bolt"]` |
| 3D with physics, no script language | 4 | `["Funke.3D", "Funke.Physics3D"]` |

Mixed worlds can enable both dimensions and either, both or neither physics module. IDs are case-sensitive; unknown IDs and malformed lists fail validation. The **2D** (`Funke.2D`) and **3D** (`Funke.3D`) project templates enable the corresponding world and physics modules and contain only a camera; 3D also includes a directional light. All shipped templates are script-free.

Loading a project of format 3 or older adds `Funke.TextShaping`, because those projects always shaped their text. The migration backs up the original as `project.json.pre-v3.bak` before saving version 4, and an older editor refuses a version 4 project. Templates do not add it: a project created from a template has text shaping only when the template's `modules` list names it.

Loading a project of format 2 or older adds both scripting modules, because those projects always ran both languages. The migration backs up the original as `project.json.pre-v2.bak` before saving version 3, and an older editor refuses a version 3 project. Remove a language afterwards if the project does not use it.

Loading a project of format 1 or older also expands each selected dimension to include its physics. A missing legacy `modules` field becomes all four modules; an explicit empty list stays empty. Read-only loading performs the same interpretation in memory without rewriting files. The existing project migration backs up the original before saving version 2. Once migrated, removing physics is permanent until explicitly enabled again; subsequent loads do not add it back.

Packages and templates independently declare `moduleRequirementsVersion = 2` (Lua) or `"moduleRequirementsVersion": 2` (JSON). Without it, or with version 1, dimensional requirements retain their legacy physics meaning, including transitive package dependencies. Version 2 separates them. An explicit empty template selection stays empty; it is not a missing recommendation. New package scaffolding writes version 2.

Templates also accept version **3**, which lists the script languages explicitly. A template of version 1 or 2 starts its projects with both languages. The shipped templates and templates saved from a project use version 3. Package manifests stay at version 1 or 2: a package with a `csharp` layer needs `Funke.Scripting.CSharp` whether or not its `modules` list names it, and a package that only works with Bolt lists `Funke.Scripting.Bolt`.

## Editor and command line

The Package Manager's **Engine Modules** section installs/removes modules. Project Settings links there. A changed selection takes effect through the existing editor reload prompt; **Later** leaves **Reload pending** and **Reload Now** available. CLI examples:

```text
funke package add Funke.Physics2D
funke package remove Funke.Physics2D
funke package list --json
```

Enabling physics also enables its dimension. A dimension cannot be removed while its physics or an installed package requires it. Package requirements are checked before installation and loading. JSON module rows expose `enabled`, `compiled`, `status` and `message`; statuses are `enabled`, `disabled`, `not_compiled` and `unknown`.

Add Component and world creation menus hide unavailable components. In a full editor, existing inactive physics components remain serialized and their inspector is disabled with an explanation. They create no bodies, worlds or module-owned systems. Loading a scene or prefab that contains them logs one warning per module and process (`... needs engine module Funke.Physics2D, which project.json does not enable`), and `funke validate` reports every file that uses them; projects made by `funke create` or the Empty templates start without physics, so enable it with `funke package add Funke.Physics2D` (or `Funke.Physics3D`) first. Physics binding calls return safe empty values and initialize their output buffers; generic script component queries and pointer access also treat inactive components as unavailable. Native direct registry access remains possible and is not a sandbox.

**Disabled and compiled out differ for data preservation.** A full build can load and save inactive physics data, including joints, polygon paths and mesh references. If a reduced build encounters a serialized physics component whose implementation was compiled out, scene/entity serialization is refused with a diagnostic. The original asset is left intact. This conservative scene-level restriction remains until the scene is reopened in a build containing the required module; deleting the offending entity alone does not clear it.

## Script languages

`Funke.Scripting.CSharp` and `Funke.Scripting.Bolt` choose which script languages a project runs. Both are on in new projects and in projects migrated from an older format. Switch one off in the Package Manager's **Engine Modules** section or with `funke package remove Funke.Scripting.CSharp`.

With **C#** off:

- The .NET runtime never starts, in the editor, in the runtime and in exported games. The editor does not compile or watch C# sources and writes no C# IntelliSense files.
- Exports carry no `Funke-ScriptCore` files, no bundled `dotnet` folder, no `nethost.dll` on Windows and no .NET notices. macOS exports keep `libnethost.dylib`, which the engine library links.
- Android and iOS exports link no Mono backend and carry no Mono runtime, framework assemblies or AOT images. Android, iOS and Web builds also compile the engine without the host of a language that is off. Web exports already leave Mono out when a game has no C# assemblies. The iOS path has not yet been built on a Mac or run on an iPhone, so its size and memory savings are not measured.
- **Create > C# Scripting** is hidden in the Asset Browser.
- C# cannot be switched off while an installed package has a C# layer; the message names the package. Installing such a package switches C# on.

With **Bolt** off:

- The editor writes no `bolt.proj` and no `.funke/Bolt` declarations, does not watch `.bolt` files and never loads the Bolt compiler.
- **Create > Bolt Script** is hidden and Bolt scripts are not offered under **Add Component**.

Scripts of a language that is off stay in the project and stay attached to their entities, but never run. `funke validate` reports each such file as an error and an export stops with the list of files. A Bolt script that is still attached logs `Bolt scripting is off for this project` when its scene loads.

An export also warns when C# is on but the project has no C# script and no package with a C# layer, because that game ships the .NET runtime without using it. Bolt on without a Bolt script is only logged; switching Bolt off removes about 2 MB of engine code from a desktop export (see [Export and native compatibility](#export-and-native-compatibility)).

**Measured on December 9, 2026** (Windows x64, Release runtime, RX 7800 XT, an otherwise empty 2D project, three runs each):

| | C# on | C# off |
| --- | --- | --- |
| Private memory after 5 s | 351 MB | 329 MB |
| Working set after 5 s | 134 MB | 113 MB |
| Threads / loaded DLLs | 41 / 111 | 37 / 92 |
| Development export with the bundled .NET runtime | 103 MB | 24 MB |

The same project on a Pixel 9a (Android 16, arm64 Release APK, one run each):

| | C# on | C# off |
| --- | --- | --- |
| APK | 31.7 MB | 14.7 MB |
| Total PSS 12 s after launch | 199 MB | 173 MB |

The C# APK held `libmonosgen-2.0.so`, ahead-of-time images and 174 managed assemblies (10 MB compressed); the other held none of them.

A Bolt-only project ran its script in the runtime with the Fast-JIT compiler and as a Windows Release export (26 MB, ahead-of-time compiled), both without `coreclr.dll` in the process. In the Development runtime the Bolt compiler added about 80 MB of private memory.

Native C++ scripts need neither module.

### Installing a script language

Both hosts are part of `Funke-Engine`; what an installation can leave out are the files a language needs beside it:

| Language | Component | Where it comes from |
| --- | --- | --- |
| C# | `Funke-ScriptCore` for the editor, the SDK and the exported runtimes, `ScriptCompiler`, and the .NET 10 SDK | **C# scripting** in the Windows setup, on by default. The Linux and macOS packages always contain it |
| Bolt | Bolt desktop SDK | [Bolt releases](https://github.com/Ben-Scr/Bolt-Language/releases), or `BOLT_SDK_ROOT` |

Without a component, projects that do not use the language open, run and export as usual, and new projects are created without C#. A project that uses the missing language still opens: the editor says once what to install, scripts of that language do not run, and an export stops with the same message. Bolt counts as used only if `Assets` contains a `.bolt` file. C# counts as used while its module is on, which it is in projects from before the language modules; remove `Funke.Scripting.CSharp` under **Engine Modules** if such a project has no C#.

`Funke-ScriptCore.runtimeconfig.json` records the engine version and interop layout it was built for (`Funke.EngineVersion`, `Funke.InteropLayout`). An engine of another version or layout refuses it before .NET starts and names both values. The Bolt compiler is refused when its host ABI differs.

## One world per entity

2D and 3D world components remain mutually exclusive, including physics components owned by their separate modules. Rect Transform 2D conflicts with world renderers, cameras and physics but can coexist with either world transform for a [world-space UI canvas](World-Space-UI.md). Transform 2D and Transform 3D cannot coexist. Supported add/paste/command-buffer APIs enforce these rules. Legacy mixed data remains loadable with diagnostics and without creating an incompatible body.

## Export and native compatibility

A desktop export of a project with a language off ships a runtime compiled without it (`v2-...-nobolt`, `v2-...-nocsharp`), and the exporter leaves the language's files out. An installed SDK without such a runtime uses the one with the language, which only skips loading it; that still counts as exact for `--exact-modules`. Platform packages receive the enabled languages as `"scripting": ["csharp", "bolt"]` in the build request, separate from `modules`; a request without the field means both.

Desktop source exports select a reduced runtime when possible. Android, iOS and Web forward the same resolved selection to CMake and use module-specific caches. Shipped scene/prefab data referencing disabled modules fails export validation.

New reduced runtime IDs use the `v2-` prefix and canonical order `2d`, `3d`, `physics2d`, `physics3d`; examples are `v2-2d`, `v2-2d-physics2d`, `v2-2d-3d-physics3d` and `v2-nomodules`. All four modules use `full`. Old SDK IDs `2d`, `3d` and `nomodules` remain readable metadata, but are not selected as replacements for new configurations. In particular, old `2d`/`3d` binaries contain physics.

Installed SDKs only offer variants whose payloads are declared and present. Current packaging provides full runtimes by default. Missing reduced variants may fall back to the full runtime. Native scripts and native engine packages also use the full runtime because their binaries were linked against it. The exporter explicitly reports this fallback, which leaves disabled backends compiled into the binary. Use `funke build --exact-modules` to require an exact selection; incompatible fallback fails with an explanation. Build JSON includes `runtimeVariant` and `fullRuntimeFallback`.

The managed `NativeBindings` field order and signatures remain unchanged. Native script ABI version 7 reflects the added scene-extension callback; rebuild native script binaries. Package engine fingerprints remain required. A full-runtime fallback makes no backend-size or simulation-speed claim.

## Engine development and verification

### Script language hosts

`ScriptSystem.cpp` only schedules: which script gets which event, in which order. What a language does with it lives in its `ScriptLanguageHost` (`Scripting/ScriptLanguageHost.hpp`). `ScriptHosts` fans a call out to every host or routes it to the host that owns the script type, system handle, data asset or type name. Scene loading, the developer console and project loading reach the languages the same way. `Scripting/ScriptHostRegistration.cpp` is the only engine file that names the built-in hosts and registers them in this order:

| Host | Runs | Where |
| --- | --- | --- |
| C# | `ScriptType::Managed`, and scripts of unknown language whose class it has | `ManagedScriptHost.cpp`, runtime and assembly loading in `ManagedScriptRuntime.cpp` |
| Bolt | `ScriptType::Bolt` | end of `BoltScriptHost.cpp` |
| Native C++ | `ScriptType::Native`, and scripts of unknown language C# did not take | `NativeScriptLanguageHost.cpp`, CMake builds in `NativeScriptBuild.cpp` |

A dispatch-style host such as Bolt keeps its own state per script and only implements `Dispatch`; the interface defaults cover it. C# and native C++ keep one object per `ScriptInstance` and also implement the instance hooks (`TryCreateInstance`, `OnInstanceCreated`, `SetInstanceEnabled`, `PrepareRemoval`, `CreateInstancesNow`), the scene hooks (`StartRuntime`, `StartProject`, `AwakeScene`, `TeardownScene`) and the rebuild hooks. The current scene for bindings is `ScriptContext`. A package can add a language with `ScriptHosts::Register` and remove it with `ScriptHosts::Unregister`.

The split moved the C# and native code without changing it. On December 9, 2026 three probe projects logged every callback on the runtime built before the split and on the one after it, and the logs were identical: 81 lines for the C# lifecycle (awake, enable, start, update, disable, add and remove during play, instantiate, destroy, quit), 19 for 2D and 3D collisions and triggers, 10 for native C++ scripts. A changed C# script was recompiled, reloaded and run in the editor, and the editor built and loaded a native script library. On December 23, 2026 the two hosts were separated and their state moved out of `ScriptSystem`; the same kind of comparison passed again, with projects that are now part of the repository (see below).

`EngineModules.json` lists the languages under `scripting` with their compile guard and source list:

| Language | Guard | Sources left out with the guard at 0 |
| --- | --- | --- |
| C# | `FUNKE_WITH_CSHARP` | `src/Scripting/DotNetHost.*`, `ManagedScriptCompiler.cpp`, `ManagedScriptHost.cpp`, `ManagedScriptRuntime.cpp`, and the engine links no `nethost` library |
| Bolt | `FUNKE_WITH_BOLT` | `src/Scripting/BoltScriptHost.*`, `src/Scripting/Bolt/**` and the embedded Bolt script library |

Both guards default to `FUNKE_WITH_SCRIPTING`. `EngineModules::IsCompiled` reads them, so a project that enables a language the build lacks gets the usual `not_compiled` diagnostic. `EngineModules::IsScriptingModule` tells the two apart from the world modules. The .NET runtime starts only in `ScriptEngine::GetCoreEntryPoint`, and the Bolt compiler loads only in `BoltScriptHost`'s `CompilerAPI::Open`; both check `EngineModules::IsActive`. On Windows the engine delay-loads `nethost.dll`.

`ScriptEngine` is the facade the engine, the editor and the bindings use for scripts of every language: application, input and scene events, scene and global systems, data assets and editor windows. It asks `ScriptHosts` and, for C#, the callback table a running .NET runtime filled; without one the table is empty and those calls do nothing. Everything that boots .NET, loads or swaps the game assembly, or drives a C# instance is in the `ManagedScript*.cpp` files. A build with `FUNKE_WITH_CSHARP=0` leaves them out, and short stand-ins at the end of `ScriptEngine.cpp` answer the few calls the editor and the module loader make. Each host keeps its own state (watchers, build tasks, paths, errors); what both share is in `ScriptBuiltInHostsShared.cpp`.

Three scripts check the hosts:

```text
python scripts/ci/script_host_lifecycle.py
python scripts/ci/script_hot_reload.py
python scripts/ci/script_host_matrix.py
```

The first runs one project per language from `Tests/Fixtures/ScriptHosts` in the runtime and compares every callback with the recorded order: 98 lines for C#, 78 for Bolt and 85 for native C++ (lifecycle, enable and disable, instantiate and destroy during play, systems, 2D and 3D contacts). The second edits a script while an editor plays it and waits until the new code runs without leaving Play mode. It turns off the editor preference that leaves Play mode on recompilation, which is on by default. The third builds the engine with and without each language, checks which sources each build compiles, and runs the part of the engine suite that holds without them; Windows CI runs it.

Desktop builds select a host-less runtime with premake:

```bat
vendor\bin\premake5.exe --without-bolt vs2022
vendor\bin\premake5.exe --without-csharp --without-bolt vs2022
```

The workspace id appends `-nocsharp` and `-nobolt` to the world part, for example `variant-v2-all-nobolt` or `variant-v2-2d-nocsharp-nobolt`; existing ids are unchanged. The editor always builds with both languages; desktop exports ask for the variant that matches the project (since December 13, 2026).

**Measured on December 23, 2026** (Release, all four world modules):

| Hosts compiled in | Windows x64 `Funke-Engine.dll` | Web: engine wasm | Web: whole export |
| --- | --- | --- | --- |
| C# and Bolt | 25.50 MB | not measured | not measured |
| Bolt only | 25.38 MB | 14.6 MB | 15.7 MB |
| C# only | 23.51 MB | 15.7 MB, includes Mono | 22.2 MB |
| Neither | 23.40 MB | 11.2 MB | 12.4 MB |

The Web columns are sizes before the server compresses them, from the same empty project with one script of the language. Sizes of an iOS build without the hosts are not measured; that needs a Mac.

A project that enables a language the runtime lacks logs `Engine module '...' is not compiled into this engine` at startup. Leaving out the C# host saves only about 0.1 MB in the desktop engine, because the binding layer is shared with Bolt and native scripts; the saving for C# is the runtime that is not shipped. The complete engine and editor suites run only against the full build; the host matrix runs the part that holds without a language.

On Android the same empty project built without either host (arm64 Release) had a 24.7 MB `libmain.so` and a 13.9 MB APK, against 27.3 MB and 14.7 MB with the Bolt host compiled in and C# already off. It started on a Pixel 9a.

`Scripting/ScriptLanguageComponents.cpp` answers whether an installation can run a language and what to install; the editor, the exporter and the C# host ask it. The hosts are not separate packages on purpose. They use engine internals that are not exported, and as DLLs of their own they would take 0.1 MB (C#) and 2 MB (Bolt) out of the engine while adding two binaries that must match it exactly. Publishing them in the package registry is worth another look once the C# binding table is generated from a single description and the host interface has stayed the same over several releases. Neither is the case: the interop layout went from 67 on December 9 to 88 on December 23, 2026.

CMake takes `funke_add_engine(... SCRIPTING csharp bolt)`, or `SCRIPTING none`; without the argument it reads the cache variable `FUNKE_SCRIPT_LANGUAGES`. Platform builders pass that variable from the build request through `BuildRequest.cmake_module_args()`, and `modules_key` gives a build without a language its own cache.

`Funke-Engine/EngineModules.json` owns the four source lists and dependency metadata. Premake and CMake read it. Compile guards are `FUNKE_WITH_2D`, `FUNKE_WITH_3D`, `FUNKE_WITH_PHYSICS2D` and `FUNKE_WITH_PHYSICS3D`; runtime activation uses the corresponding `EngineModule` value. Physics requires its dimension in both graphs. Backend include paths, source projects and links belong to the physics selection.

2D scene hooks live in `PhysicsScene2D`; the generic transform hierarchy uses a per-scene backend-free adapter registered only by active physics. Box2D retains its global world and Jolt its per-scene worlds. Fixed-step order is unchanged. Binding slot groups separately cover each module and supply signature-matched inactive stubs.

To generate a rendering-only 2D Windows runtime:

```bat
vendor\bin\premake5.exe --without-3d --without-physics2d vs2022
```

Build `premake/generated/variant-v2-2d/Funke-Runtime/Funke-Runtime.vcxproj`. CMake accepts explicit `MODULES Funke.2D` or `MODULES none` through `funke_add_engine`. Nine-way reference checks are repeatable with:

```text
python scripts/ci/physics_module_matrix.py --build
python scripts/ci/physics_cmake_matrix.py
```

The first command builds and runs native smoke tests on desktop platforms, auditing backend project references and source selection (MSBuild on Windows, Make on Linux/macOS). Use `--variant v2-2d-3d` for the rendering-only representative selected by Linux/macOS CI. The second configures all nine CMake graphs with dependency stand-ins; it is a graph check, not a cross-platform compiler or device test. Neither test establishes a physics performance improvement.

See [Physics Modules Verification](Physics-Modules-Verification.md) for executed builds, runtime checks, compatibility evidence and remaining qualification work.

The four `FNK_FOR_EACH_*_BINDING` lists in `Scripting/ScriptBindingModuleSlots.hpp` are the shared source for guarded registration and inactive-module stubs. Add a module slot there and implement its `Funke_<Slot>` function in the corresponding `ScriptBindings*.cpp`; do not maintain a second assignment list. Native/managed positional ABI declarations still need matching signatures and ordering, with the existing version handshake.
