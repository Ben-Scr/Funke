---
name: funke-packages-guide
description: "Overview of Funke optional packages and engine modules: what each kind is, how to list, add, remove and refresh them, how to check that a package is installed before calling its API, the table of existing packages with their release state, and what does not exist as a package. Use before writing code that needs tweens, tilemaps, audio groups, pathfinding, multiplayer, input actions, ads or 2D lights, and when a using directive for a package namespace does not compile."
---

# Packages and modules

## Four different things

| Kind | Examples | Lives in | Listed in `project.json` |
|---|---|---|---|
| Engine module | `Funke.2D`, `Funke.3D`, `Funke.Physics2D`, `Funke.Physics3D`, `Funke.Scripting.CSharp`, `Funke.Scripting.Bolt`, `Funke.TextShaping` | compiled into the engine | `modules` |
| Engine package | `Funke.UI`, `Funke.UI.CSharp` | `<engine>/packages/` | `packages` |
| Registry package | `Funke.Tween`, `Funke.Networking`, ... | `<project>/Packages/<Name>/` after install | `packages` |
| NuGet package | `Newtonsoft.Json` | the game's `.csproj` | no |

A module switches on code the engine already contains. A package adds code: a `funke-package.lua` manifest plus a `csharp` layer (builds `Pkg.<Name>.dll`), a `native` layer (C++ linked against the engine) or a `native_standalone` layer (C++ without the engine).

## Commands

| Command | What it really does |
|---|---|
| `funke package list` | modules and every package found in `<engine>/packages/` and `<project>/Packages/`; `*` marks enabled, `!` marks a name in `project.json` with no folder. `--json` gives `name`, `version`, `source` (`module`, `engine`, `project`), `enabled` |
| `funke package add Funke.Physics2D` | enables a module (and the dimension it needs) |
| `funke package add <Name>` | enables a package whose folder is already in `<project>/Packages/` or `<engine>/packages/`. Otherwise it downloads the package and its dependencies from the registry, verifies the checksum, updates `project.json` and `packages-lock.json`, and rolls back on failure. An unknown name fails with similar-name hints; an unreachable registry fails without changing the project. Older `funke` builds did not download and failed with `was not found in ...` |
| `funke package add C:\path\to\Funke.Tween` | copies a local package folder into `Packages/` and enables it. The path must contain a directory separator |
| `funke package add https://github.com/owner/repo.git` | clones a repository whose root is one package, then enables it |
| `funke package add nuget:Id@1.2.3` | runs `dotnet add package` on the game project |
| `funke package remove <Name> [--delete]` | disables a module or package; `--delete` also removes the folder |
| `funke package refresh` | regenerates `Packages/FunkePackages.props` so the C# project sees the packages |
| `funke package build` | compiles the project's packages whose native layer is missing or stale, without the editor |

`funke package add` does not compile the package; `funke package build`, the editor or the next game build does. A native layer loads only into the exact `Funke-Engine` binary it was built against, so after every engine rebuild the project's native packages stop loading ("package was built against a different Funke-Engine binary", components left unchecked by `funke validate`) until they are rebuilt: opening the project in the editor or Launcher and `funke run` do that on their own (a failed rebuild is shown once and not retried until the engine or sources change), `funke package build --project <root>` does it on demand. The editor's Package Manager installs the same way and additionally builds and loads the package and rolls back if that fails. With an editor you started yourself: `funke editor exec "package.install Funke.Tween"`, then poll `funke editor exec "package.status Funke.Tween"`; `package.update <name>` and `package.registry` (fetch the index again) exist too. A package that is not published in the registry is added by path from a checkout of the package repository (`packages/<Name>/`). See `funke-cli` and `funke-cli-editor-bridge`.

Installing a package also enables the modules its manifest lists and pulls registry dependencies. For installs from disk, add the dependency first (`Funke.Pathfinding` before `Funke.Pathfinding3D`).

## Check before you call

1. `funke package list --json` and look for the name with `"enabled": true`. Or read `packages` in `project.json` and confirm `Packages/<Name>/funke-package.lua` exists.
2. Read `version` in that manifest. Several packages have source revisions newer than the published release; members marked "source only" in the package skills are missing from the published archive.
3. A `using Funke.Tween;` that fails with CS0246 means the package is not enabled, or `funke package refresh` has not run since it was added.
4. Never edit `packages` or `modules` in `project.json` by hand; use the commands.
5. Commit `packages-lock.json`. `Packages/` is not committed; the editor restores locked versions on a fresh clone.

Packages with a `native` layer (`Funke.Tilemap2D`, `Funke.Lighting2D`, `Funke.Physics`) are compiled from source against the installed engine and rebuilt by the editor after an engine update. They need the C++ toolchain on the machine. A package with a `csharp` layer needs `Funke.Scripting.CSharp`.

## Packages that exist

Published means listed in the registry `index.json`. Source version is the manifest in the registry repository.

| Package | Namespace | What it gives | Published | Source | Skill |
|---|---|---|---|---|---|
| `Funke.UI`, `Funke.UI.CSharp` | `Funke.UI.Widgets` | widget UI runtime, ships with the engine | engine | engine | `funke-script-ui` |
| `Funke.Tween` | `Funke.Tween` | tweens, sequences, shakes, punches | 1.0.0 | 1.0.1 | `funke-package-tween` |
| `Funke.Tilemap2D` | `Funke.Tilemap2D` | chunked sparse 2D tilemap component and renderer | 0.2.1 | 0.2.2 | `funke-package-tilemap` |
| `Funke.AudioMixer` | `Funke.AudioMixer` | volume groups, mute, fades, snapshots, saved volumes | 1.1.1 | 1.1.2 | `funke-package-audiomixer` |
| `Funke.Pathfinding` | `Funke.Pathfinding` | native A* on grids and waypoint graphs | 0.1.0 | 0.1.0 | `funke-package-navigation` |
| `Funke.Pathfinding3D` | `Funke.Pathfinding3D` | ground height maps and flight volumes in world space | 0.1.0 | 0.1.0 | `funke-package-navigation` |
| `Funke.Navigation3D` | `Funke.Navigation3D` | Recast/Detour triangle navmeshes | no | 0.1.0, local working copy only | `funke-package-navigation` |
| `Funke.Networking` | `Funke.Networking` | host, server, client over UDP and WebSocket, messages, networked objects | 1.0.0 | 1.0.1 | `funke-package-networking` |
| `Funke.Input` | `Funke.InputActions` | input actions, bindings, rebinding, local players | 0.1.0 | 0.2.0 | `funke-package-input` |
| `Funke.BehaviorTree` | `Funke.BehaviorTrees` | behavior trees as assets, editor window, debugger, `[BehaviorAction]` methods | no | 0.1.0, local working copy only | none |
| `Funke.Physics` | `Funke.Physics` | `FastBody2D` and `FastPhysics2D`: many simple 2D bodies without rotation | no | 1.0.0 | `funke-package-fast-physics` |
| `Funke.Ads` | `Funke.Ads` | AdMob banner, interstitial, rewarded and consent on Android | no | 1.0.0 | `funke-package-ads` |
| `Funke.Lighting2D` | `Funke.Lighting2D` | components `Light2D`, `AmbientLight2D`, `ShadowOccluder2D`; needs `Funke.2D` | 0.1.1 | 0.1.1 plus unreleased edits | none |
| `Funke.Serialization` | `Funke.Serialization` | `Json`, `JsonSecure`, `ZipUtility` file helpers | 0.1.1 | 0.1.1 | none |
| `Funke.Cryptography` | `Funke.Cryptography` | `Crypto.Encrypt` and `Decrypt` (AES-GCM), key and password variants | 0.1.0 | 0.1.0 | none |
| `Funke.WorldStreaming` | not covered | chunk streaming around a focus point | no | 0.1.0, local working copy only | none |

For packages without a skill, read the package `README.md` and sources first.

## What is not a package

- Physics with rotation, joints and 3D: the modules `Funke.Physics2D` and `Funke.Physics3D`, see `funke-script-physics`. `Funke.Physics` is a different, simpler thing.
- Saves, `PlayerPrefs`, localization, particles, animation, audio playback: engine core, see `funke-script-assets-and-saves` and `funke-script-visuals`.
- Engine input (`Input.GetKey`, touch, gamepad): core, see `funke-script-input`. `Funke.Input` only adds named actions on top.
- Behavior trees written in C# (`Funke.AI.BehaviorTree<T>`): engine core. `Funke.BehaviorTree` adds assets, the editor and the debugger.
- There is no package for 2D navmeshes, dialogue, inventory, in-app purchases, analytics, leaderboards, store SDKs, relay servers or matchmaking. Write these in game code or add a NuGet library.

## Rules

- If a package is not in the table, it does not exist. Do not guess names from other engines.
- Tell the user when code depends on an unpublished package.
- Package and module changes need the reload prompt or a restart of an open editor.
- Android, iOS and Web link native package layers statically. Most packages have not been run on every platform.

Reference: `Github-Docs/Documentation/Packages/Package-System.md`, `Packages/Writing-Packages.md`, `Engine-Core/Engine-Modules.md`, `Funke-CLI/src/Commands/PackageCommand.cpp`.
