# Package System

This page explains how Funke's package system works **under the hood** — the loader, build outputs, runtime loading, the cloud registry, and the rules that aren't obvious from the outside.

If you just want to *write* a package, start with [Writing Packages](Writing-Packages.md). This page is the reference for how the machinery fits together.

If you want to **use an existing package**, start with the [package overview](../README.md#packages) or browse the [Funke Package Registry](https://github.com/Ben-Scr/Funke-PackageRegistry). Tilemaps (`Funke.Tilemap2D`) and input actions with saved rebinding (`Funke.Input`) are already available as external packages. This repository's `packages/` directory is not the complete catalog; use the editor's **Package Manager** to discover and install published packages.

> **Source of truth:** the loader/validator lives in `premake/package-loader.lua`. When anything here disagrees with that file, the file wins.

---

## The three install roots

A package can reach a project from three places:

| Root | Who ships it | When it's used |
|------|--------------|----------------|
| `<repo>/packages/<Name>/` | The engine itself | Always scanned. |
| `<project>/Packages/<Name>/` | The project (committed, or installed via the editor) | Used when project files are generated *for that project*. |
| Cloud registry | Third-party authors | Installed into `<project>/Packages/` by the editor's Package Manager. |

When generating project files for a specific game, the project path is passed to premake:

```sh
./vendor/bin/premake5.exe vs2022 --funke-project="C:/path/to/MyProject"
```

That absolute path tells the loader both where the project's `Packages/` folder is and where to read `project.json`.

---

## The layers, in detail

| Layer | Builds | Links engine? | Notes |
|-------|--------|---------------|-------|
| `native` | `Pkg.<Name>.Native` (C++ SharedLib) | Yes | Gets the engine include set, the import macro, and the matching EnTT entity-bits define. |
| `native_standalone` | the same `Pkg.<Name>.Native` SharedLib | No | Pure C++. No engine symbols — logging macros are unavailable; use `printf` or your own logger. |
| `csharp` | `Pkg.<Name>` (C# net10.0 SharedLib) | n/a | Always references `Funke-ScriptCore`. |

**`native` and `native_standalone` cannot coexist** in one package: they would both compile into the single `Pkg.<Name>.Native` DLL, but one links the engine and the other is explicitly the "no engine link" path. The loader rejects the combination at generation time, and the scaffolder refuses it upfront.

### Deprecated layer names

Older manifests used `engine_core` (→ `native`) and `standalone_cpp` (→ `native_standalone`). They still load but log a warning. Use the new names in new manifests.

---

## The project allow-list

When project files are generated for a project, `project.json`'s `packages` array decides which packages actually register as build projects:

```jsonc
{ "packages": ["Funke.Tilemap2D", "MyGame.Loot"] }
```

| State | Result |
|-------|--------|
| Field present, non-empty | The listed roots and their transitive dependencies register, in dependency order. |
| Field present but empty `[]` | No packages register (a fresh project). |
| Field absent / file missing | **No packages register** — fail-closed. Without an explicit list, intent is unknown. |
| No project passed at all | Engine-developer mode: scan everything under `<repo>/packages/`. |

Skipped packages produce a one-line log. A listed package with no matching manifest produces a warning.

> **Always regenerate project files after editing the allow-list** or adding/removing a package. The IDE solution does not update itself.

---

## Versions and dependencies

`version` is a [SemVer](https://semver.org) number: `MAJOR.MINOR.PATCH` with an optional pre-release (`1.2.0-beta.1`). Two optional manifest fields build on it:

```lua
engine = ">=2026.1.0 <2027.0.0",            -- engine versions the package supports
dependencies = {
    "MyGame.Core",                          -- any version
    "MyGame.Grid@^1.2.0",                   -- name@range
    { name = "MyGame.Ui", version = "~2.1" },
    ["MyGame.Audio"] = ">=0.3.0",
},
```

Ranges use npm syntax:

| Range | Means |
|---|---|
| `^1.2.3` | `>=1.2.3 <2.0.0` (below 1.0: `^0.2.3` is `<0.3.0`) |
| `~1.2.3` | `>=1.2.3 <1.3.0` |
| `1.2`, `1.x` | any `1.2.*` / `1.*` |
| `>=1.0.0 <2.0.0` | every comparator must hold |
| `1.0.0 - 2.0.0` | inclusive range |
| `^1.0.0 \|\| ^3.0.0` | either set |
| `*` or empty | any release |

A pre-release only matches when the range names that exact version with a pre-release (`>=2.0.0-beta`), so `^1.0.0` never picks up `2.0.0-beta`. For the `engine` check the engine's own pre-release suffix is ignored: `>=2026.1.0` accepts `2026.1.0-beta.1`.

The rules are checked in three places, all with the same resolver:

- **Project file generation** (`premake/package-loader.lua`) fails with an `[Funke Packages]` error naming the package, the range and the installed version.
- **Runtime loading** (`PackageHost`) pulls in dependencies that `project.json` does not list, loads dependencies before the packages that need them, and skips a package whose dependency is missing, outside its range or incompatible with the engine. Only that package and its dependents are skipped; the error is in the log.
- **The Package Manager** shows each package's requirements, marks unmet ones and lists dependency-only packages as *dependency*.

A package can also need [engine modules](../Engine-Core/Engine-Modules.md). Use `moduleRequirementsVersion = 2` and `modules = { "Funke.Physics2D" }` for 2D physics, or `modules = { "Funke.2D" }` for rendering alone. Installing enables these requirements and their dependencies; runtime loading and export reject unavailable requirements. Legacy manifests without the version retain implicit physics for each dimension. Registry releases use the same `moduleRequirementsVersion` field in JSON. The Package Manager lists all four modules under **Engine Modules**.

### packages-lock.json

The editor writes `packages-lock.json` next to `project.json` whenever packages change. It records the exact version of every loaded package and where it came from. Commit it: `Packages/` is not committed, and on a fresh clone the Package Manager lists the locked packages that are missing and offers **Restore locked versions**.

| Source | Recorded | Restore |
|---|---|---|
| `registry` | `url`, `sha256` | Resolves the exact version through the Funke registry and requires the registry's SHA-256 to match the lock. |
| `git` | `url` (credentials removed), `commit` (full id), `ref` (branch, informational) | Fetches exactly that commit into a staging folder and checks it out detached. A newer branch head is never used. |
| `local` | `path` (relative to the project when the folder is inside it, otherwise absolute), `contentSha256` | Copies the folder only when its contents still hash to `contentSha256`. |
| `engine` | — | Ships with the engine; nothing to restore. |

```json
"Game.Tiles": { "version": "1.2.0", "source": "git", "url": "https://github.com/owner/tiles.git",
  "commit": "3f1c…40 hex digits…", "ref": "main", "dependencies": [] },
"Game.Shared": { "version": "0.4.0", "source": "local", "path": "../Shared/Game.Shared",
  "contentSha256": "9b07…64 hex digits…", "dependencies": [] }
```

- The content hash covers every file's relative path and bytes; `.git`, `.vs`, `obj` and `bin-int` folders are skipped. Other build outputs (`Bin/`) count.
- User names, passwords and tokens in an `https://` URL are never written to the lock. Private repositories need git access on the restoring machine (credential manager or SSH key); restore never prompts.
- The lock follows what is installed: when a git package's checkout under `Packages/` moves to another commit (for example after `git pull` in that folder), the next lock write records the new commit.
- Restore runs as one transaction with the registry downloads. Every git and local package is fetched or copied into `.funke/restore-staging/` and checked (commit, content hash, package name and version) before any of them moves into `Packages/`. If one fails — offline, no access, a commit that no longer exists, a version that does not match, changed local contents — nothing is installed, registry downloads of the same restore are removed again, and the error names the package and the cause. A later build or load failure rolls the restored packages back like a registry update. An existing folder in `Packages/` is never overwritten.
- A package that cannot be restored stays listed as missing with the step to take, and is never replaced by another source: a local folder that is not on this machine (make it available at the recorded path or copy exactly that version into `Packages/<Name>`), a lock without a commit or hash (written by an older Funke: install the package again, which records them), or another source.
- Restore keeps the original lockfile through the package rebuild. This preserves pins for local folders still unavailable on the restoring machine. The editor command `package.restore` invokes the same handler. Poll `package.status` for the result.
- On 14 December 2026 a Windows editor sandbox displayed both the pinned Git commit and the recovery instructions for a missing local folder. Restore installed 1.0.0 even though the branch pointed to 1.1.0. A second sandbox with modified local contents rejected the transaction and left both packages uninstalled. Both retained the original lockfile.
- Windows editor acceptance on 14 December 2026 used an isolated project and a bare Git repository. The In Project banner showed the pinned commit and the absent folder with recovery instructions. The editor restored 1.0.0 while the branch pointed at 1.1.0 and kept both pins. In a second project, changed local contents caused the two-package operation to fail with neither package installed.
- The file keeps `lockVersion` 1. The new fields are optional: older editors still read the file, but drop them when they rewrite it.

---

## Build outputs

For each registered package:

- A **native** (or **native_standalone**) layer → one `Pkg.<Name>.Native` project (C++20 SharedLib).
  - Output: `bin/<config>/Pkg.<Name>.Native/Pkg.<Name>.Native.dll`
  - Compatibility metadata: the adjacent `Pkg.<Name>.Native.dll.funkeabi` file.
- A **csharp** layer → one `Pkg.<Name>` project (C# net10.0 SharedLib).
  - Output: `bin/<config>/Pkg.<Name>/Pkg.<Name>.dll`
  - Always references `Funke-ScriptCore` implicitly.

Configurations are **Debug / Release / Dist**. `Dist` strips symbols and is what shipped runtimes use.

---

## Runtime loading

The runtime side is `Funke-Engine/src/Core/PackageHost.{hpp,cpp}`:

- **`PackageHost::LoadAll()`** — resolves the project's package roots and dependencies, then discovers their native libraries in project package outputs, sibling development outputs and the shipped `Packages/` directory. It loads compatible libraries in dependency order and is idempotent. This runs during [startup](../Engine-Core/Startup-Processes.md), **before scene loading**, so package-defined components are registered for deserialization. Windows uses `.dll`; other desktop platforms use their shared-library extensions.
- **`PackageHost::LoadInstalled()`** — the editor's "I just installed a package, pick it up without restarting" hook. Filters against the project allow-list first.
- Each loaded DLL is queried for **`FunkePackage_OnLoad`** (called now) and optionally **`FunkePackage_OnUnload`** (called at shutdown). Both are plain C entry points. A non-zero return, or a crash, in `FunkePackage_OnLoad` means the package did not initialize: its registrations are removed, `FunkePackage_OnUnload` runs (non-zero return only), the library is unloaded and `PackageHost::IsPackageLoaded` stays false. `PackageHost::GetLoadFailures()` lists such packages with the reason, as does `package.status` (`loadFailures`) in the editor.
- **`PackageHost::UnloadAll()`** — runs `FunkePackage_OnUnload` and frees modules in reverse order at shutdown.

Before loading, PackageHost reads the library's PE/ELF/Mach-O header and refuses a
binary built for another OS or CPU (for example a 32-bit x86 DLL in the x64 editor),
naming the platform build it expects. It then validates the adjacent `.funkeabi` file. A `native`
package records the SHA-256 fingerprint of the exact engine library it linked
(`Funke-Engine.dll`, `libFunke-Engine.so` or `libFunke-Engine.dylib`);
a missing or different fingerprint is rejected with rebuild guidance before any
package code can run. `native_standalone` records an engine-independent boundary.
Keep the sidecar with the DLL whenever package binaries are copied or shipped.
The fingerprint is enforced on Windows, Linux and macOS desktop; Android, iOS and Web
link package layers statically and check only the architecture. Tested upgrade directions are listed in the
[release compatibility contract](../Reference/Release-Compatibility.md).

### Automatic rebuilds of stale packages

A package build is **stale** when no build of its native layer (workspace output,
`Bin/` prebuilt, or the engine's own `bin/<Configuration>/Pkg.<Name>.Native/` while the
workspace has none) passes this check for the running engine, or when its sources (C/C++ files and the manifest;
`bin/`, `obj/`, `tests/` and `examples/` don't count) are newer than the workspace build.
A C# layer is stale when its workspace assembly is missing or older than its `.cs`
sources. This covers project packages under `<project>/Packages/` and engine packages
such as Funke.UI, which the project workspace builds too
(`PackageHostDetail::FindStaleProjectNativePackages()`, `PackageAutoRebuild::Inspect()`).

Nobody has to rebuild them by hand after an engine update or rebuild:

| Who | When | What happens |
|---|---|---|
| Editor | opening a project | Rebuilds the workspace on a background thread while the start screen shows "Rebuilding &lt;packages&gt; for this engine" with progress, then loads the packages before the scene opens (scenes deserialize package components, so the scene waits for them). |
| Launcher | opening a project | Checks the package cache and prepares missing or changed outputs before it starts the editor or the game. |
| `funke run` | before the runtime starts | Rebuilds against the engine next to `Funke-Runtime`. |
| `funke package build` | on demand | Same check and build, with a result per package ([Command-Line Tool](../Editor/Command-Line.md#building-project-packages)). |
| Game builds | every build | Build the workspace as part of the export. |

On Windows, opening a project can reuse native packages built with the engine, even
on the first open. For example, a project using `Funke.UI.CSharp` can copy the
matching `Funke.UI` DLL and its `.funkeabi` file into the workspace and build only
the C# layer. Every native target must be an independent engine package. The
configuration, architecture, engine fingerprint, entity bit count, DLL contents
and package sources must match. A local native package, a missing fingerprint or
a mismatch triggers the regular workspace build. An unchanged reopen can skip
both generation and compilation. Set `FUNKE_DISABLE_PACKAGE_CACHE=1` to bypass
both optimizations when diagnosing a build.

If the rebuild fails, the project still opens without that package. The editor shows a
**Package rebuild failed** window with the first errors, the log path
(`.funke/build/packages/auto-rebuild-<Configuration>.log`) and the command for a manual
rebuild; `funke run` prints the same as a warning. A failed automatic rebuild is
recorded in `.funke/build/packages/auto-rebuild-<Configuration>.json` and is not
repeated on the next open until the engine binary or the package sources change, or a
manual `funke package build` succeeds. A build that succeeds but still does not match
the running engine (an editor that kept running while the engine was rebuilt) counts as
failed for that engine; restart it on the new engine.

A package library or symbol file that a running editor, game or test holds open is
renamed to `<file>.locked-<time>` before the build, as `scripts\dev\Build.ps1` does, so
the link no longer fails with LNK1104. The running process keeps its copy; a later
build deletes the leftover once it is free.

Shipped players never compile packages: exports contain the prebuilt package
binaries, and a mismatch there is only logged.

The game loads a package's C# layer (`Pkg.<Name>.dll`) from its own script output
folder (`bin/<Configuration>/`), not from the package workspace. Every package build
replaces the copies there that differ from the new build, and the editor recompiles the
game scripts on start when a copy still differs (for example after a build from
another tool), so a package change that keeps its public API is never hidden by an
old copy.

This guard detects C++ ABI drift; it does not make the C++ boundary stable.
Distribute `native` packages as source and rebuild them for each engine SDK/build.

On Android, iOS and the Web there are no package DLLs: the platform builder compiles
each native layer into the player (`funke_platform_sdk/native_packages.py` and
`funke_add_native_packages` in `cmake/FunkeEngine.cmake`) together with a generated
registry. The player calls it before startup, and `LoadAll()` then runs the linked
packages' `FunkePackage_OnLoad` in dependency order, before any DLL
(`Packages/StaticPackages.hpp`). Mono resolves `[DllImport("Pkg.<Name>.Native")]`
through `StaticPackages::FindSymbol` on Android and iOS; the Web relink generates its
own table from the package archives. See [Writing Packages](Writing-Packages.md#android-ios-and-web-native-layers-are-linked-statically).

### The package API surface

Inside `FunkePackage_OnLoad`, packages register their content through helpers:

- `Funke-Engine/src/Packages/PackageApi.hpp` — defines `FUNKE_PACKAGE_API` (the cross-DLL export marker) and the entry-point signatures.
- `Funke-Engine/src/Packages/PackageRegistration.hpp` — `Package::RegisterSerializableComponent<T>(...)`, `Package::DeclareComponentConflict<A, B>()` and `Package::SetRestoreContract<T>(...)`.

Package components take part in Editor Bridge batches and their undo/redo only after `Package::SetRestoreContract<T>({ .Version = 1 })`, called after registering `T`. Its snapshot is the component's serialize output, so the component must round-trip through serialize/deserialize. Bump `Version` when older snapshot payloads can no longer be restored; `Validate` can refuse a payload before the scene changes (for example when an external resource it names is gone) and `OnRestored` reacquires such resources after a restore. Without a contract, batches that touch the component are rejected ([Editor Bridge](../Editor/Editor-Bridge.md)).

A registered component behaves exactly like a built-in one: it shows up in the Add Component menu, draws in the Inspector, and round-trips through scene serialization.

---

## Cloud registry

End users install packages through the editor's **Package Manager**, which reads a static `index.json` from a public GitHub repo (the **Funke Package Registry**). There is no server — it's a static file served over the GitHub CDN.

Install flow:

1. Fetch the registry `index.json`. Each CLI lookup uses a private directory under the project's `.funke` folder. The package tool closes its own temporary file before replacing the output. If downloading or replacing fails, the previous file remains intact and the CLI stops before planning an install. Concurrent lookups read and clean up their own indexes.
2. Plan the install: pick the newest release that supports this engine, then the newest fitting release of each dependency that is missing or outside its range. A plan that would push an installed package outside a range another installed package declares is refused, with the reason.
3. For each release in the plan (dependencies first): download the zip, **verify its SHA-256**, extract it (rejecting path-traversal and zip-bomb tricks), move the single top-level folder into `<project>/Packages/`, and check that it contains the expected name and version.
4. Add the requested package to the project's allow-list (dependencies load transitively) and update `packages-lock.json`.
5. Regenerate project files, rebuild, and call `PackageHost::LoadInstalled()` to load the new DLLs live.

**Updates** use the same plan: when the registry has a newer release that fits the engine and every installed dependent, the package shows **Update to x.y.z**. The old folder is moved to `.funke/package-backup/` and kept until the new release has been built and loaded. If the download, extraction, the version check, the lock write, the package build or the native load fails, the editor puts the previous release back: package folders, `packages-lock.json`, `FunkePackages.props`, the `.csproj` and the package build outputs return to their earlier bytes, dependencies that the update added are removed, and the restored packages are rebuilt. The error dialog says what failed and whether everything was restored. An update the editor never finished (it was closed during the package build) is rolled back the same way when the editor shuts down.

The Package Manager's buttons are also available as console commands, for scripted tests through the [Editor Bridge](../Editor/Editor-Bridge.md): `package.install <name>`, `package.update <name>`, `package.registry` (fetch again) and `package.status [name]` (JSON with busy state, last status and error, installed and loaded version). `FUNKE_PACKAGE_REGISTRY_URL` points the editor at another registry `index.json`, for example a loopback test registry; it is cached separately from the real one.

To **publish**: zip your package folder (a single top-level folder containing `funke-package.lua`), host the zip somewhere fetchable, and add an entry to the registry's `index.json`:

```json
{ "packages": [ {
    "name": "MyGame.Grid", "description": "...", "layers": ["native", "csharp"],
    "version": "1.3.0", "downloadUrl": "https://.../grid-1.3.0.zip", "sha256": "<64 hex>",
    "engine": ">=2026.1.0", "dependencies": ["MyGame.Core@^2.0.0"],
    "versions": [
        { "version": "1.2.0", "downloadUrl": "https://.../grid-1.2.0.zip", "sha256": "<64 hex>", "engine": ">=2026.1.0" }
    ]
} ] }
```

The top-level `version` / `downloadUrl` / `sha256` describe one release; `versions` adds others, so projects on an older engine can still install a release that supports it. `minEngineVersion: "X"` is still read as `engine: ">=X"`. A release may list `"modules": ["Funke.2D"]`; the install then enables those modules, and a module this engine doesn't know or wasn't compiled with stops the install. Pushing that file is the only deploy step.

---

## The package CLI tool

`Funke-PackageTool` is a small stateless .NET command-line program the engine shells out to for network and archive work. It handles things like searching NuGet, downloading files with progress, zipping/unzipping projects, and the registry fetch/download/verify/extract operations above. The editor calls it behind the scenes — you rarely invoke it directly.

Archive/file downloads are limited to 512 MiB, 30 seconds without transfer progress, and 15 minutes overall; callers can impose shorter process deadlines. `github-download` stages beside its output and replaces the old file only after a successful transfer and any supplied SHA-256 check. `registry-download` requires SHA-256. Registry extraction and `unzip` share a 10,000-entry / 2-GiB budget, verify entry lengths and CRC-32, and reject duplicate paths, traversal, absolute paths, Windows device/stream names, links and special files. Extraction never follows an existing directory junction or symlink.

`unzip` accepts an absent or empty destination and publishes a fully extracted staging directory. It rejects a nonempty destination instead of partially merging files. Registry installs retain the existing no-overwrite rule. Handled failures clean staging files and do not emit a successful installation event; forcibly terminating the process can leave temporary files, but does not publish an incomplete download. See [download and archive verification](Download-Verification-2026-11.md) for the tested boundaries and deliberate trust differences between sources.

---

## Non-obvious rules (gotchas)

These break things in ways the error messages don't always explain:

1. **EnTT entity bits must match across DLLs.** The `native` layer automatically defines the engine's entity-bit width so the ECS types line up across the package boundary. A mismatch is undefined behavior that shows up as memory corruption when entities cross between the engine and a package. (Handled for you by the loader — only a concern if you hand-write a package project, which you shouldn't.)

2. **The native import macro is required.** The engine is a shared library; the `native` layer is set up to *import* engine symbols, not export them. The loader configures this automatically; `native_standalone` deliberately doesn't (it links nothing from the engine).

3. **Library paths are per-configuration.** The native layer links the WebGPU/Dawn library and `Funke-Engine.lib`, which live in per-config folders. The loader sets this up per configuration (Dist points at the Release Dawn library; each configuration links its own engine build first). A linker error here usually means a configuration mismatch.

4. **The csharp layer auto-references `Funke-ScriptCore`.** Don't list it in `dependencies` — that field is for *other packages*. Pure-managed packages pay nothing for the reference if they don't use it.

5. **The allow-list is fail-closed.** A missing `project.json` or absent `packages` field means *no* packages, not *all* packages.

6. **Regenerate after manifest/allow-list changes.** The scaffolder does this; manual edits don't.

7. **Native DLLs are tied to one engine binary.** The build writes a `.dll.funkeabi` sidecar and PackageHost refuses a missing or stale one. The editor, the Launcher and `funke run` rebuild stale package builds in the project workspace automatically (see [Automatic rebuilds of stale packages](#automatic-rebuilds-of-stale-packages)). Do not publish one generic native DLL for multiple engine builds.

---

## Where things live (quick reference)

| Concern | File |
|---------|------|
| Loader / validator / project registration | `premake/package-loader.lua` (read this first) |
| Runtime DLL discovery & lifecycle | `Funke-Engine/src/Core/PackageHost.{hpp,cpp}` |
| Component registration API | `Funke-Engine/src/Packages/PackageRegistration.hpp` |
| Cross-DLL export marker + entry points | `Funke-Engine/src/Packages/PackageApi.hpp` |
| Editor Package Manager UI | `Funke-UIEditor/src/SettingsWindow.cpp` |
| NuGet / registry management | `Funke-Engine/src/Packages/PackageManager.{hpp,cpp}` |
| Stateless CLI tool | `Funke-PackageTool/Program.cs` |
| Scaffolder / remover / version bump | `scripts/packages/NewPackage.py`, `RemovePackage.py`, `BumpPackageVersion.py` |
| Cloud registry (external repo) | the Funke Package Registry's `index.json` |

---

## Related pages

- [Writing Packages](Writing-Packages.md) — the practical authoring guide.
- [Startup Processes](../Engine-Core/Startup-Processes.md) — where `PackageHost::LoadAll()` runs during boot.
- [ECS](../Engine-Core/ECS.md) — the component model packages plug into.
