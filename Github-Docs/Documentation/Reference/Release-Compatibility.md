# Release compatibility contract

This page states which upgrades Funke promises between releases and which it refuses. It promises **only** the directions listed in the machine-readable [Release-Compatibility-Matrix.json](Release-Compatibility-Matrix.json). The engine doctest `Release compatibility matrix cases hold` (`Tests/Funke-Engine-Tests/src/ReleaseCompatibilityTests.cpp`) runs every case of that file against the fixtures in `Tests/Fixtures/ReleaseCompatibility/`, or checks that the named regression test still exists. A direction that is not in the matrix is not promised, even if it happens to work.

Release notes for a version link this page and the matrix. The matrix records the engine version it was reviewed for (`engineVersion`); the test fails when `Version.props` moves on without a review. See [Release operations](../Editor/Release-Operations.md).

## Existing version checks

Funke has no separate "release compatibility version". These are the existing mechanisms and their actual limits:

| Mechanism | Where | What it decides | Limit |
|---|---|---|---|
| Engine version `FunkeVersion` | `Version.props` → `FNK_VERSION` | Displayed version, project `engineVersion`, package `engine` ranges | Prerelease suffix is ignored for package `engine` ranges (`2026.1.0-beta.1` satisfies `>=2026.1.0`). Two builds of the same version are not distinguished. |
| Package `engine` range | `funke-package.lua`, registry `index.json`; `PackageManifest::IsCompatibleWithEngine` | Resolution, install planning and native load order block a package and its dependents outside the range | A missing range is no gate, not a promise that every older engine has the used APIs. |
| Native package sidecar `.funkeabi` | Written by the package build (`premake/package-loader.lua`, `scripts/BuildNativeSdk.ps1`, `scripts/packages/WriteNativeAbi.py`); read by `PackageHost` | `engine_cpp` packages must name the SHA-256 of the exact running engine library file (`Funke-Engine.dll`, `libFunke-Engine.so`, `libFunke-Engine.dylib`); `standalone_c` packages need no engine fingerprint | Enforced before loading on Windows, Linux and macOS desktop. The running library is found with `GetModuleFileName` on Windows and `dladdr` on Linux/macOS, and hashed byte for byte like the package build does, so re-signing or stripping the engine after a package was built also refuses that package. Android, iOS and Web link package layers statically and check only the architecture. |
| Native library architecture | PE/ELF/Mach-O header, `PackageHostDetail::DescribeNativeLibraryArchitectureMismatch` | A library for another OS format or CPU is refused on every desktop platform | Universal (fat) Mach-O binaries and unknown files are left to the OS loader. |
| Engine header ABI key | `Core/EngineAbi.hpp`, `Engine::GetAbiKey()` | Editor, Runtime, Launcher and tests report a stale executable next to a newer `Funke-Engine.dll` | Diagnostic only; it does not block. |
| Native script ABI | `k_NativeScriptAbiVersion` (`Scripting/NativeScriptField.hpp`) | Old, future or missing ABI exports are refused before use; the running DLL stays loaded | Exact match; no range. |
| C# interop layout | `k_ScriptInteropLayoutVersion` + table sizes (`Scripting/ScriptGlue.hpp`, `ScriptHostBridge.cs`) | A `Funke-ScriptCore.dll` that does not match the engine is refused | Exact match; copy ScriptCore with the engine. |
| Project format | `projectFormatVersion` in `project.json` | Older formats load and are migrated with a `project.json.pre-v<N>.bak` backup; newer formats are refused | Runtime players read old formats without rewriting them. |
| Scene / prefab documents | Document version and `FNKSCNB` storage version | See [Scenes: format compatibility](../Engine-Core/Scenes.md#format-compatibility) | Loading never rewrites the source. |

## Rules

- **Compatible fix.** No change to an exported engine header, the C# interop tables, a persisted format or a package manifest field. Engine packages and native scripts are still rebuilt with every engine build: the `.funkeabi` fingerprint is per binary, not per version.
- **Engine C++ API/ABI break.** Any change to a header that native packages or native scripts compile against. Funke does not keep the C++ boundary stable between builds; native `engine_cpp` packages are distributed as source and rebuilt for each engine. The fingerprint refuses a stale binary before it is loaded. Bump `k_NativeScriptAbiVersion` only when the native-script export contract changes.
- **C# API break.** Changing or removing a public ScriptCore member or the interop table layout. Bump `k_ScriptInteropLayoutVersion` together with `ScriptHostBridge.cs`; note removals in `CHANGELOG.md`.
- **Project, scene and prefab formats.** Bump the format version only with a migration that reads every older supported version. Keep loading read-only for runtime players, write a backup before the editor rewrites a file, and refuse newer versions without touching the file. Scene/prefab migration has exactly one path (EDT-019); do not add a second one.
- **Package manifests.** A package that needs an engine feature declares an `engine` range. Index-era packages (`index-package.lua`, `Pkg.Index.*`) are not read since the rename to Funke; install the Funke-named release.
- **Supported beta upgrade.** Open the project with the newer editor. It migrates `project.json` (with backup), rebuilds source packages under `<project>/Packages/` whose native build does not match the running engine, and keeps scenes and prefabs readable. Opening a project in an *older* editor than the one that last migrated it is not supported.

## Tested directions

The matrix is authoritative; this summary reflects it for `2026.1.0-beta.1`:

| Area | Allowed | Forbidden (refused with a message) |
|---|---|---|
| Project | `projectFormatVersion` 1 (real project from the 2026.1.0-beta.1 editor) and unversioned (format 0) → current, with backup | A newer format; the file stays unchanged |
| Scene / prefab | Unversioned, v0 and v1 documents; binary storage 0 and 1 (EDT-019) | Future or malformed versions, before contents are replaced |
| Package manifest | Published Funke.Tilemap2D 0.2.1 (no range); published Funke.Lighting2D 0.1.1 (`>=2026.1.0`) on a 2026.1.0 prerelease | Funke.Lighting2D on an older engine (2025.12.0); published Index.Tilemap2D 0.2.0 is not discovered |
| Native package binary | A sidecar naming the running engine; `standalone_c` | Windows x64: the real registry prebuilt `Pkg.Funke.Tilemap2D.Native.dll` 0.2.2 built against an earlier engine, and a 32-bit x86 DLL. Linux x64 and macOS arm64: a library whose sidecar names that earlier engine, and a library for the other CPU (arm64 ELF, x64 Mach-O). All are refused on the real `PackageHost` load path before the OS loader runs |
| Native script | — | Old, future and missing native-script ABI (EDT-011, see [Scripting](../Scripting/Scripting.md#native-c-scripts)) |

Each desktop CI lane (Windows x64, Linux x64, macOS arm64) runs the native cases for its own platform; the test fails if a lane has none. The Linux and macOS cases use header-only libraries because no Linux or macOS package build has been archived yet.

### macOS app bundles

A macOS export keeps native packages in `<Name>.app/Contents/Resources/Packages`; `PackageHost` looks there when the executable runs from `Contents/MacOS` (`PackageHostDetail::GetShippedPackageDirectories`, engine test `PackageHost finds shipped packages inside a macOS app bundle's Resources`). The export's ad-hoc `codesign --force --deep` rewrites `libFunke-Engine.dylib`, so the builder then replaces the old engine hash in every `engine_cpp` sidecar with the hash of the signed engine and re-seals the bundle without `--deep`, which leaves the engine untouched (`GameBuilder::SignMacBundleAndStampPackages`, editor test `macOS bundle signing restamps package sidecars with the signed engine's hash`). A sidecar naming any other engine keeps its hash and is still refused.

Still unverified on a real Mac: both tests run with a fake `codesign` on Windows. Before relying on native packages in macOS exports, export a project with one `engine_cpp` package on macOS arm64 and check that `codesign --verify --deep --strict <Name>.app` passes, the game log reports the package as loaded, and no "different Funke-Engine binary" refusal appears. Signing the bundle again yourself (Developer ID) changes the engine once more and makes every `engine_cpp` package refuse to load; package libraries in `Contents/Resources` are also not where notarization expects code.

Not covered and therefore not promised: running an older editor on a migrated project, native package checks on other desktop CPUs (Windows arm64, Linux arm64, macOS x64 run the validator but no matrix case), and any guarantee that a C# package compiled for one release runs unchanged on the next.

## Game save data is a separate contract

`SaveData.SaveVersioned` / `TryLoadVersioned` migrate a game's own `schemaVersion` (see [Scripting](../Scripting/Scripting.md)). That number belongs to the game. It is independent of the engine version, `projectFormatVersion`, scene versions and package versions, and an engine upgrade never migrates save slots. The matrix lists it under `separateContracts` only to keep its tests (EDT-020) visible.
