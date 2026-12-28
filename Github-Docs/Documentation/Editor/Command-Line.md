# Command-Line Tool (`funke`)

`funke` creates, inspects, edits and builds Funke projects without opening the editor. It runs the same code as the editor: `funke build` is the editor's Build button, `funke prefab apply` is the Inspector's Apply, `funke sprite slice` is the Sprite Editor's slice buttons. That makes it the tool of choice for CI pipelines, scripts and AI agents.

`funke.exe` ships next to `Funke-Launcher.exe` and `Funke-Editor.exe` (`funke` on Linux and macOS). In a source checkout it is built to `bin/<Config>-windows-x86_64/Funke-CLI/funke.exe` (`scripts\dev\Build.ps1 CLI`), or `bin/<Config>-<linux|macosx>-<arch>/Funke-CLI/funke` (`make Funke-CLI`).

To call it from any terminal, run it once with `setup-path`. On Windows this adds its folder to **your user** `PATH`; on Linux and macOS it installs a small `funke` launcher script in `~/.local/bin` (and tells you if that folder is not on your `PATH` yet). Nothing else changes. `funke setup-path --remove` undoes it.

```powershell
& "C:\path\to\Funke\funke.exe" setup-path
```

```bash
~/Funke/funke setup-path
```

## Conventions

- **Which project:** a command acts on the project that contains the working directory (it looks upward for `project.json`). `--project <dir>` picks another one.
- **Where output goes:** results go to **stdout**. Progress, warnings and engine log lines go to **stderr**, so `funke info --json > info.json` stays parseable.
- **Global options:**

  | Option | Effect |
  |---|---|
  | `--json` | Machine-readable output, for `info`, `build`, `validate`, `assets list`, `sprite`, `prefab list`, `package list` and `package build` |
  | `--verbose` | Show the engine's full log; for `build` this includes the time each step took |
  | `--quiet` | Hide progress lines |

- **Exit codes:** `0` success, `1` failure, `2` usage error. Unknown options are an error, never silently ignored.
- **Help:** `funke help` lists the commands. `funke help <command>` shows all options of one command.

## Projects

```powershell
funke create MyGame                         # ~/Funke/Projects/MyGame
funke create MyGame --path D:\Games --no-git
funke info                                  # name, format, scenes, build profiles, packages
funke open                                  # open in the editor
funke run --scene Level2 --seconds 10       # compile scripts, play in Funke-Runtime, quit after 10 s
funke run --input-script Tests\level5.json --fixed-step 60 --prefs-profile qa   # scripted, reproducible test run
funke run --headless --input-script Tests\level5.json --fixed-step 60 --prefs-profile qa   # the same without a window or GPU work
funke test Tests\core-loop.test.json --json  # owned editor, compile, gameplay assertions and evidence
```

`funke run` passes `--prefs-profile`, `--input-script`, `--screenshot-at`, `--screenshot-dir`, `--fixed-step`, `--quit-at`, `--exec` and `--headless` to the runtime. They are described in [Test Builds and Debug Tools](Testing.md).

To test in an editor that is already open instead, without restarting anything, use `funke editor` ([Editor Bridge](Editor-Bridge.md)): `funke editor play --size 1080x2400`, `funke editor tap 0.5 0.4`, `funke editor screenshot shot.png`, `funke editor recompile`, `funke editor logs`. `funke mcp` offers the same to AI agents as an MCP server ([MCP Server](MCP-Server.md)).

For structured authoring use `editor scenes`, `entities`, `inspect`, `schema`, `apply` and `apply-status`; query fresh session/instance/revision tokens before changing a scene. See [Editor Bridge](Editor-Bridge.md) for the batch format and [Testing](Testing.md#isolated-gameplay-suites) for `funke test`. Bridge exit codes are 0 success, 1 business failure, 2 usage, 3 busy/timeout and 4 unreachable editor, identically in text and JSON. `--no-wait` returns `completion: "accepted"` and does not certify completion.

`funke create` starts a 2D project whose scene contains a camera. Use the [Launcher templates](Editor.md#project-templates) for a 3D project, enabled physics or a custom template. With the default options, the CLI performs these steps.

1. Writes an empty 2D project (a scene with no entities and no starter scripts). Add a camera and enable physics in Package Manager when needed.
2. Compiles its scripts once.
3. Runs `git init`.
4. Adds the project to the Launcher's project list.

If the Launcher list is unreadable, locked or changed since it was loaded, `create` keeps the new project on disk and prints a registration warning. Open the existing folder in the Launcher after resolving the conflict.

The steps can be skipped with `--no-compile`, `--no-git` and `--no-register`. New projects store scenes and prefabs as **JSON**. Pass `--format binary` to select binary storage.

`funke create` also writes an `AGENTS.md` into the project root. It tells AI coding agents that this is a Funke project, how to look things up (`funke api`, `funke schema`, `funke editor schema`), how to check their work (`funke validate`, `funke run`, `funke test`, `funke editor`), the few API traps (world or local positions, degrees or radians, Contact Events) and which agent skills to start with. It is an ordinary file: edit it for your project, or pass `--no-agent-files` to skip it. Projects created in the Launcher do not get one.

## Scripting API reference

`funke api` answers "does this exist, and what is its exact signature?" for the C# scripting API. It reads an index that ships with the tool, so it needs no editor, no project and no network.

```powershell
funke api search position                    # every type and member whose name, signature or docs match
funke api search "ray cast" --kind method    # every word must match; --kind narrows the list
funke api search Transform2D.Rot             # Type.Member matches the qualified name
funke api show Rigidbody2D                   # declaration, docs and all public/protected members, then inherited ones
funke api show Transform2D.Rotation          # one member: all overloads with parameter docs
funke api show KeyCode                       # enums list their values
funke api show EntityScript --json           # the same as JSON
```

| Option | Effect |
|---|---|
| `--kind <kind>` | `search` only: `type`, `class`, `struct`, `interface`, `enum` (enum types and their values), `delegate`, `method`, `property`, `field`, `event`, `constructor`, `operator`, `value` |
| `--limit <n>` | `search` only: results to print (default 25, `0` = all). The output says how many more matched |
| `--no-inherited` | `show` only: leave out members of base types |
| `--index <file>` | Read this index instead of the installed one |
| `--json` | `search`: `{ query, total, results[] }`. `show`: the type with `members[]` and `inherited[]` (`{ from, members[] }`) |

Search is case-insensitive and ranks a name match above a signature match above a match in the docs. `show` accepts a short name (`NativeList`), a full name (`Funke.Collections.Native.NativeList`) or `Type.Member`; when a short name exists in two namespaces it lists them and asks for the full name. Obsolete entries are marked with the replacement to use.

Exit code `0` means something was found. `1` means nothing matched: the API has no such name, so do not call it. `2` is a usage error.

The index is `Funke-ScriptCore.api.json`. It is written next to `Funke-ScriptCore.dll` whenever ScriptCore is built (in a source checkout: `scripts\dev\Build.ps1 ScriptCore`), ships next to `funke` and in `EngineSDK/Funke-ScriptCore/`, and is copied into each project's `Packages/Funke-ScriptCore/` together with the DLL, where it can also be searched as plain text (one member per line). It lists every public and protected type and member except the interop layer (`Funke.Interop`, `InternalCalls`), with the doc comment where one exists. Types of packages such as `Funke.Tween` are not part of it; read their sources under `Packages/`.

## Building

```powershell
funke build                                  # active profile, Development or Release as set in the Build panel
funke build --release                        # Release build (Dist binaries, FUNKE_BUILD_RELEASE)
funke build --platform Android --release     # the project's Android profile (needs the platform package)
funke build --profile Steam --output D:\Out
funke build --release --run                  # build, then launch the game
funke build --debug                          # Debug binaries + PDBs for a debugger (needs the engine sources)
```

The pipeline is the editor's own, including:

- the scene checks
- the script compile with build defines
- asset pruning
- the binary scene conversion
- optional asset bundles and LZ4 or Zstandard compression from the selected profile
- icon embedding
- the staged, all-or-nothing publish to the selected output (by default `Builds/<Platform>`)

`--debug`, `--release`, `--development`, `--platform` and `--profile` apply to **this build only**: `project.json` is not modified. A profile's own `configuration`, `defines` and test switches apply too. `--debug`, `--development` and `--release` override the profile's configuration ([Test Builds and Debug Tools](Testing.md)).

With `--json` the result is one object. It contains `succeeded`, `stage` (the failure reason), `profile`, `configuration`, `output` and `executable`.

## File format schemas

`funke schema` prints JSON Schemas (draft 2020-12) for the JSON files that are written by hand or by a generator. Validate a file before you run it: the parsers ignore unknown keys, so a typo otherwise goes unnoticed.

```powershell
funke schema list                                # kinds with a one-line description (--json adds the file paths)
funke schema test-suite                          # print to stdout
funke schema input-script --output Tests\input-script.schema.json
funke schema scene --output scene.schema.json    # generated from the engine's components
funke schema scene --project Games\MyGame          # plus the components of that project's packages
```

| Kind | File it describes |
|---|---|
| `test-suite` | Suite for `funke test` ([Testing](Testing.md#isolated-gameplay-suites)); includes the input-script definitions |
| `input-script` | `funke run --input-script`, `funke editor input`, the `input` step of a suite ([Testing](Testing.md#input-scripts)) |
| `editor-apply` | Batch for `funke editor apply --file` ([Editor Bridge](Editor-Bridge.md#transactional-scene-changes)) |
| `material` | `.material` assets ([Custom Shaders](../Engine-Core/Custom-Shaders.md)) |
| `scene` | `.scene` files in JSON: file keys, systems, entity keys and every built-in component (with `--project`: and package component) with the keys its reader accepts |
| `prefab` | `.prefab` files in JSON: the same entity and component rules |

`scene` and `prefab` are not files: `funke` builds them from the engine it runs on. Each built-in component is created with its defaults and written by the scene serializer, which gives the value types. The keys come from what the component's reader looks up while it loads that component, including keys it reads only for other values of a mode switch. A key outside that list is never read: it does nothing and is dropped when the editor saves the scene. `funke validate` runs the same check and reports such keys as warnings, so a misspelled or invented key shows up without a separate schema step.

Components of optional packages (`Funke.Tilemap2D`, `Funke.Lighting2D`, `Funke.UI`, …) are covered the same way once their package is loaded. With `--project <dir>`, `funke schema scene|prefab` loads the native layers of the project's packages and their dependencies the way the editor and the player do, in a headless engine host (no window, graphics, audio, physics or scripts), and lists their components with exact keys; the component's description names its package. `funke validate` always does this for the project it checks. Without `--project` the schema covers the built-in components only, and package components are accepted as any object.

A package loads only from a native build made against the running `Funke-Engine` binary, the same rule the editor applies. When there is none (never built, or built against another engine build), or its `FunkePackage_OnLoad` fails or crashes, `funke` prints one note on stderr naming the package and the reason, and that package's components stay unchecked (`validate --json` lists them under `uncheckedPackages`). `funke package build --project <dir>` (see [Building project packages](#building-project-packages)) or opening the project in the editor rebuilds stale project packages; `validate` and `schema` stay read-only and never build. Packages from the engine's own `packages/` folder are rebuilt with the engine.

The schemas are plain files in a `schemas` folder next to `funke` (in a source checkout: [`Funke-CLI/schemas`](../../../Funke-CLI/schemas/)), so an editor or validator can also reference them directly. They follow the parsers: names the engine matches case-insensitively are accepted in any case, and value ranges are the ones the parser enforces. Property values of components and scripts are not static; ask the open editor with `funke editor schema --component <type>`. In a source checkout `python scripts/dev/CheckSchemas.py` validates every suite, input script and material of the repository, and `CheckSchemas.py scene|prefab <files>` checks scenes and prefabs with the schema of the built `funke` (needs the `jsonschema` package).

## Assets, scenes and prefabs

### Convert between JSON and binary

```powershell
funke convert --format json                  # every .scene/.prefab/.dataasset, plus project.json's setting
funke convert --format binary Assets/Levels  # only that folder; the project setting stays
```

A project-wide conversion updates the default format only after every file converts successfully. On failure, the CLI lists the files it already converted. Those files keep their new format. Correct the reported error and rerun the command. Use `--keep-setting` to leave the default unchanged even on success.

Binary files cannot be edited as text. Convert a project to JSON before editing its scenes by hand or with a script. Builds always ship binary regardless.

### Check the project

```powershell
funke validate          # errors and warnings; exit code 1 on errors
funke validate --strict # warnings fail too
```

`validate` is read-only. It reports what the engine would reject or silently repair:

- invalid JSON
- `.meta` files that are broken, duplicated or missing (the engine would assign a new GUID and break references)
- GUID references (`textureAsset`, `clipAsset`, `fontAsset`, `PrefabGUID`, ...) that match no asset
- entities without a `uuid`, and duplicate uuids
- `parentUuid` values that point nowhere
- script fields that reference an entity (`"type": "entity"`) or a component (`"<uuid>:<Component>"`) the file doesn't contain, or a component that doesn't match the field's type; such fields load as `null`
- values of Data Assets and C# script fields (also in prefab overrides) that the field's type cannot read, down to single list elements: `np.float64(1.5)` or `1,25` in a `float`, two numbers in a `Vector3`. Unknown Data Asset classes and fields, and asset references that match no asset, are warnings
- missing build and startup scenes
- physics components (`Rigidbody2D`, colliders, joints, `Rigidbody3D`, ...) in scenes and prefabs of a project whose `modules` leave out `Funke.Physics2D` or `Funke.Physics3D` (warning): they load but do nothing until the module is enabled, see [Engine Modules](../Engine-Core/Engine-Modules.md)
- C# or Bolt source files under `Assets/` whose script language the project's `modules` leave out (error): they stay attached but never run, and exports refuse them; see [Script languages](../Engine-Core/Engine-Modules.md#script-languages)
- component keys the component's reader never looks up (warning), for built-in components and for the components of the project's packages that load
- invalid build profiles and sprite slices
- `.wgsl` [custom shaders](../Engine-Core/Custom-Shaders.md) that don't parse or compile (with line numbers; compiled on a headless GPU device), and materials whose `"shader"` is not a `.wgsl` asset

Finally it loads every scene and prefab through the engine's own loader.

Field values are checked against the types in the built script assembly, with the parsers the game uses. `validate` never builds: when the scripts are not built, changed since, or were built for another engine version, a note on stderr says that the values stayed unchecked and why (`uncheckedFieldValues` with `--json`). Run `dotnet build <Project>.csproj -c Release`, then validate again.

### Asset registry

```powershell
funke assets refresh             # write a .meta (with a GUID) for every asset that lacks one
funke assets list --kind texture
funke assets guid Assets/Textures/Player.png
```

### Sprite sheets

```powershell
funke sprite slice Assets/Textures/Hero.png --grid 32x32
funke sprite slice Assets/Textures/Ui.png --count 4x2 --padding 2
funke sprite slice Assets/Textures/Props.png --alpha --min-size 4 --pivot 0.5,0
funke sprite list Assets/Textures/Hero.png
funke sprite border Assets/Textures/Panel.png --border 16
funke sprite border Assets/Textures/Ui.png --slice Ui_3 --border 8,8,12,8
```

`--keep` appends to the existing slices instead of replacing them. `--dry-run` prints the slices without writing them.

`--count CxR` creates exactly C columns and R rows. The CLI and Sprite Editor leave unused pixels at the right and bottom edges after accounting for padding. `--keep` adds those cells to the existing list.

Supply whole numbers for grid sizes, offsets, padding and borders. Use a positive minimum size, an alpha threshold from 0 to 255 and finite pivot coordinates from 0 to 1. Invalid numbers, extra components or trailing text cause a usage error before metadata is written.

Grid slicing skips partial cells. If no complete cell fits at the requested offset, the CLI returns an error and leaves the texture's `.meta` file untouched. The Sprite Editor keeps the current slices, selection and unsaved edits so you can adjust the grid. Use nonnegative padding and offsets.

`sprite border` stores a 9-slice border (`left,bottom,right,top` in pixels, or one value for all four; `0` clears it) for the whole texture or, with `--slice`, for one sprite slice. Sliced and Tiled Images use it when their own border is 0. `sprite list` prints the slices' borders too. For a worked panel example, see [Resizable UI images](../Assets/Resizable-UI-Images.md).

### Prefabs

```powershell
funke prefab create SampleScene Player Assets/Prefabs/Player.prefab
funke prefab list   SampleScene                 # instances and their overrides
funke prefab apply  SampleScene Player          # write the instance's overrides into the prefab (root name/position/rotation stay per instance)
funke prefab revert SampleScene Player          # drop all overrides
funke prefab revert SampleScene Player --path Transform2D.posX
funke prefab unpack SampleScene Enemy/Weapon
```

A decimal entity name outside the unsigned 64-bit range goes through the usual name lookup. A valid UUID takes precedence when it identifies an entity.

`prefab create` refuses a destination that has only a `.meta` file, even with `--force`. If the scene cannot be saved, `create` and `apply` restore the previous prefab and sidecar or remove files created by the command. Release the scene lock before retrying. If rollback itself fails, check the logged path and rescan the project.

Scenes are named as in `project.json` or given as a `.scene` path. An entity is addressed by its uuid, by its name, or by a `Parent/Child` path. If a name matches more than one entity, the command lists the candidates and stops.

A scene is saved in the format it already has. When the editor has that scene open without unsaved edits, it reloads it automatically. Otherwise it asks whether to reload.

## Packages

```powershell
funke package list
funke package add Funke.3D                        # enable the built-in 3D engine module
funke package add Funke.Input                     # enable it if it is on disk, else download it from the package registry
funke package add https://github.com/me/MyPackage.git
funke package add ..\Shared\MyPackage             # copy a local package into Packages/
funke package add nuget:Newtonsoft.Json@13.0.3
funke package remove MyPackage --delete
funke package refresh                             # regenerate Packages/FunkePackages.props
funke package build                               # rebuild packages whose native build this engine cannot load
```

`add` and `remove` write `FunkePackages.props` and ensure the C# project imports it before saving `project.json`. If a write fails, the command reports the error and rolls back the reference changes. Resolve the file error and retry. After editing the package list by hand, run `funke package refresh`.

Removing a package cleans up only its own `Pkg.<name>` outputs with the extensions `.dll`, `.pdb`, `.deps.json` and `.runtimeconfig.json`. Packages with longer names that share the same prefix keep their outputs.

`funke package add <Name>` resolves a bare name in this order: an engine module, a package already in `<project>/Packages/` or `<engine>/packages/`, then the [package registry](../Packages/Package-System.md). A registry install is the Package Manager's **Install** without the editor: it picks the newest release that fits this engine, adds the dependencies it needs, downloads every release through `Funke-PackageTool`, checks its SHA-256, extracts it into `Packages/`, adds the package to `project.json` and pins the releases in `packages-lock.json`. If a download, a checksum or a later step fails, the `Packages/` folder, `project.json`, the lock and the references are put back as they were and the command exits with 1. An unknown name lists similar registry names; an unreachable registry (offline) says so and names the URL. `--json` prints `{ "added", "source": "registry", "installed": [{ "name", "version", "dependency" }] }`. The packages are compiled by `funke package build`, when the editor next opens the project or by the next `funke build`, not by `add`. `FUNKE_PACKAGE_REGISTRY_URL` points the command at another registry `index.json`, for example a loopback test registry (`scripts/ci/cli_package_registry_test.py` uses one).

### Building project packages

```powershell
funke package build --project Games\MyGame                 # rebuild what is missing or stale, else nothing
funke package build --project Games\MyGame --force         # rebuild the whole package workspace
funke package build --config Debug --json
funke package build --engine Builds\Player\Funke-Engine.dll   # check against another copy of the engine
```

A package's native layer loads only into the `Funke-Engine` binary it was built against, so every engine rebuild makes the project's native packages unloadable ("package was built against a different Funke-Engine binary"). The editor and the Launcher rebuild them when they open the project, and `funke run` before it starts the runtime ([automatic rebuilds](../Packages/Package-System.md#automatic-rebuilds-of-stale-packages)); `funke package build` does the same on demand: it checks every package listed in `project.json` (or a dependency of one) that the project workspace builds from sources, engine packages such as Funke.UI included, and when a native layer has no loadable build for this engine and configuration, a workspace build is older than its sources, or a C# layer's assembly is missing or out of date, it regenerates the package workspace (`.funke/build/packages/`) and builds it, native and C# layers together. After a build it replaces the package assemblies (`Pkg.*.dll`, `.pdb`) in the game's `bin/<config>/` folder that differ from the new build, so the next game run or editor start loads the new package code. Package libraries that a running editor or game holds open are renamed to `<file>.locked-<time>` first, so the link does not fail; a later build deletes them once free. A successful or failed run is also recorded for the editor's automatic rebuild, which does not repeat a rebuild that failed for the same engine and sources.

It prints one line per package: `up to date`, `rebuilt (<time>)`, or `failed` with the reason and the first compiler or linker errors that name the package. `kept` means the build failed at another package while this one's current build still loads. The exit code is 1 when anything failed. When nothing is stale the check takes well under a second, so scripts can run it before every game start.

| Option | Meaning |
|---|---|
| `--force` | Rebuild the package workspace even when every package is up to date |
| `--config Debug\|Release\|Dist` | The configuration to check and build (default: the one `funke` was built in, which is what the matching player loads) |
| `--engine <Funke-Engine.dll>` | Fingerprint this engine library instead of the one `funke` runs on, for example the copy a player folder uses |
| `--json` | `{ "configuration", "engine", "engineSha256", "built", "buildSeconds", "seconds", "succeeded", "packages": [{ "name", "status", "reason", "errors" }], "buildErrors" }` |

The build always records the engine in its build output (`bin/<config>-<platform>/Funke-Engine/`); if the library being checked is a different binary (an old player copy, an undeployed build), the packages stay stale after a successful build and the reason says so. Two `funke package build` runs on the same project wait for each other. A running editor or game of that project holds the package libraries, and the link fails until it closes.

## Editing files while the editor is open

Everything `funke` changes is an ordinary file on disk. The editor picks the changes up:

| Change | What the editor does |
|---|---|
| Scenes and Data Assets | Reload, or a *Reload / Keep* prompt when they have unsaved edits |
| Prefabs | Their instances in open scenes update and keep their overrides. A prefab open in Prefab Mode reloads, or prompts |
| `project.json` and `BuildProfiles/*.build` | Reload and re-apply. Render backend, `entityBits` and packages still need an editor restart |
| `.meta` files | The texture reloads with its new import settings |

A `.meta` that no longer parses is kept as `<asset>.meta.corrupt` and logged before the engine replaces it.
