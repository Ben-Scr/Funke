---
name: funke-cli
description: "Use the funke command-line tool: creating and inspecting projects, validating, converting between JSON and binary, asset metas and GUIDs, sprite slicing and 9-slice borders, prefab commands, packages and modules, and building games. Use whenever a Funke project is created, checked, changed or built without clicking in the editor, and to find the right funke command for a task."
---

# The `funke` command line

`funke` runs the same code as the editor: `funke build` is the Build button, `funke prefab apply` is the Inspector's Apply. Prefer it to editing files by hand wherever a command exists.

## Finding and calling it

- Installed: `funke.exe` sits next to `Funke-Editor.exe`. `funke setup-path` puts it on the user's `PATH` (ask before running that; it changes the user's environment).
- Source checkout: `bin\Release-windows-x86_64\Funke-CLI\funke.exe`, built with `scripts\dev\Build.ps1 CLI`.
- `funke help` lists commands; `funke help <command>` shows every option. Unknown options are errors, so check help instead of guessing a flag.

## Conventions

| Topic | Rule |
|---|---|
| Project | the one containing the working directory (searches upward for `project.json`), or `--project <dir>` |
| Output | results on stdout; progress, warnings and engine log on stderr |
| `--json` | machine-readable output for `info`, `build`, `validate`, `assets list`, `sprite`, `prefab list`, `package list`, `package build` and all `editor` commands |
| `--verbose`, `--quiet` | full engine log, or no progress lines |
| Exit codes | 0 success, 1 failure, 2 usage error |

## Projects

```powershell
funke create MyGame --path D:\Games
```

```powershell
funke info --json
```

- `funke create <Name>` writes an empty **2D project without physics**, compiles its scripts, runs `git init` and registers it with the Launcher. Skip steps with `--no-compile`, `--no-git`, `--no-register`. Default location is `~/Funke/Projects/<Name>`. Throwaway test projects use `--no-register`.
- New projects store scenes and prefabs as JSON.
- `funke info` prints name, format, scenes, build profiles and packages. `funke open` opens the project in the editor.
- Running and testing: `funke run`, `funke test` (`funke-cli-testing`). Driving an open editor: `funke editor …` (`funke-cli-editor-bridge`).

## Look things up: `funke api` and `funke schema`

```powershell
funke api search Raycast --kind method --limit 10
```

```powershell
funke api show Rigidbody2D
```

| Command | Effect |
|---|---|
| `funke api search <text> [--kind type\|method\|property\|field\|event\|enum] [--limit N] [--json]` | finds types and members of the C# scripting API with exact signatures and doc summaries |
| `funke api show <Type \| Type.Member> [--no-inherited] [--json]` | every public member of a type, enum values, inherited members |
| `funke schema list` | the file formats that have a JSON Schema: `test-suite`, `input-script`, `editor-apply`, `material`, `scene`, `prefab` |
| `funke schema <kind> [--output file]` | prints that schema (draft 2020-12) |
| `funke schema scene\|prefab --project <root>` | also lists the components of the project's packages (`Tilemap2D`, `Light2D`, `WidgetCanvas`, ...) with exact keys |

- `funke api` works offline from an index generated with ScriptCore; it needs no editor and no project. Exit code 1 means **the name does not exist in the API**: do not use it.
- Search before writing any call you have not seen in a skill or in the source. It covers the core API only, not packages such as `Funke.Tween`.
- Validate a hand-written test suite, input script, apply batch or material against its schema before running it. The schemas reject unknown keys, which the engine's parsers would silently ignore.
- `funke schema scene` / `prefab` list every built-in component with exactly the keys its reader accepts and their types, generated from the engine. Look a component's keys up there instead of guessing; `funke validate` warns about any other key ("has keys the engine never reads"). Package components are listed only with `--project`; without it they are accepted as any object.
- Both load the project's native packages headlessly. A package without a build for the running engine prints `note: package X is not loaded (...); its components stay unchecked` on stderr: its keys are not checked. Run `funke package build --project <root>` (it rebuilds stale packages like the editor does on open) and run the command again; `validate` and `schema` never build by themselves.

## Validate

```powershell
funke validate --project <root>
```

Read-only. Exit code 1 on errors; `--strict` also fails on warnings. It reports invalid JSON, broken, duplicated or missing `.meta` files, GUID references that match no asset, entities without or with duplicate `uuid`, dangling `parentUuid`, script fields that reference a missing entity or component, missing build and startup scenes, component keys the engine never reads (built-in and package components), physics components in a project without the physics module, script files whose language module is off, invalid build profiles and sprite slices, and `.wgsl` shaders that do not compile. Finally it loads every scene and prefab through the engine's loader.

Values of Data Assets and C# script fields are checked against the field types too (`np.float64(1.5)` in a `float` is an error), but only with an up-to-date script build. If stderr says `the values of Data Assets and C# script fields stay unchecked`, run `dotnet build <Game>.csproj -c Release` and validate again.

Run it after every batch of file edits and before every build. It does not prove that gameplay works.

## JSON and binary

```powershell
funke convert --format json
```

Binary scenes cannot be edited as text. Convert to JSON before editing by hand or by script; builds ship binary regardless. `funke convert --format binary Assets/Levels` converts one folder only.

## Assets

```powershell
funke assets refresh
```

| Command | Effect |
|---|---|
| `funke assets refresh` | writes a `.meta` with a GUID for every asset that lacks one |
| `funke assets list --kind texture` | lists assets |
| `funke assets guid Assets/Textures/Player.png` | prints an asset's GUID |

Every asset file needs a `.meta`; scenes reference assets by GUID. Run `assets refresh` after copying files in. When an editor is open, write the `.meta` before the asset yourself, because the editor assigns a random GUID the moment it sees a new file.

## Sprites

| Command | Effect |
|---|---|
| `funke sprite slice <png> --grid 32x32` | slices by cell size |
| `funke sprite slice <png> --count 4x2 --padding 2` | slices by cell count |
| `funke sprite slice <png> --alpha --min-size 4 --pivot 0.5,0` | slices by transparent gaps |
| `funke sprite list <png>` | prints slices and borders |
| `funke sprite border <png> --border 16` | 9-slice border for the texture (`left,bottom,right,top` or one value) |
| `funke sprite border <png> --slice Ui_3 --border 8,8,12,8` | border for one slice |

`--keep` appends instead of replacing, `--dry-run` prints without writing.

## Prefabs

| Command | Effect |
|---|---|
| `funke prefab create <Scene> <Entity> Assets/Prefabs/X.prefab` | makes a prefab from a scene entity |
| `funke prefab list <Scene>` | instances and their overrides |
| `funke prefab apply <Scene> <Entity>` | writes the instance's overrides into the prefab |
| `funke prefab revert <Scene> <Entity> [--path Transform2D.posX]` | drops all or one override |
| `funke prefab unpack <Scene> <Entity>` | turns the instance into plain entities |

A scene is named as in `project.json` or by `.scene` path. An entity is addressed by uuid, by name or by a `Parent/Child` path; an ambiguous name lists the candidates and stops.

## Packages and modules

```powershell
funke package add Funke.Physics2D
```

| Command | Effect |
|---|---|
| `funke package list` | installed packages and modules |
| `funke package add Funke.3D` | enables an engine module (`Funke.2D`, `Funke.3D`, `Funke.Physics2D`, `Funke.Physics3D`, …) |
| `funke package add Funke.Tween` | enables the package if its folder is already on disk, otherwise downloads it and its dependencies from the registry (`funke-packages-guide`) |
| `funke package add <git url>` / `<local folder>` | from git or disk |
| `funke package add nuget:Newtonsoft.Json@13.0.3` | a NuGet package for C# scripts |
| `funke package remove <Id> [--delete]` | removes it |
| `funke package refresh` | regenerates `Packages/FunkePackages.props` |
| `funke package build [--force] [--config Debug\|Release] [--json]` | rebuilds the project packages whose native layer is missing or was built against another `Funke-Engine` binary (every engine rebuild does that); prints `up to date`, `rebuilt` or `failed` with the first errors per package, exit 1 on a failure. A no-op check takes under 0.2 s. `scripts\dev\Run.ps1 -App Runtime` runs it before every run |

Always change modules and packages with these commands. Editing the `packages` or `modules` list in `project.json` by hand leaves the C# project out of sync until `funke package refresh`. Never remove `Funke.Scripting.CSharp` from a project that has C# scripts.

## Build

```powershell
funke build --project <root> --release --json
funke build --project <root> --platform Linux --worker wsl:Ubuntu --worker-engine "~/Funke" --verify   # Linux game from Windows, built by a Funke in WSL
```

| Option | Effect |
|---|---|
| none | active profile, configuration as set in the Build panel |
| `--release`, `--development`, `--debug` | configuration for this build only |
| `--platform Android` | that platform's profile (needs the platform package) |
| `--profile <Name>` | a named build profile |
| `--output <dir>` | output folder (default `Builds/<Platform>`) |
| `--run` | launch the game after building |

The options apply to this build only; `project.json` is not modified. With `--json` the result has `succeeded`, `stage` (the failure reason), `profile`, `configuration`, `output` and `executable`. Desktop builds target the OS the tool runs on. Details on profiles and platforms: `funke-build-and-ship`.

## While an editor is open

Everything `funke` writes is an ordinary file. The open editor reloads scenes and Data Assets (or asks *Reload / Keep* when they have unsaved edits), updates prefab instances, re-applies `project.json` and build profiles, and reloads textures after a `.meta` change. Render backend and package changes still need an editor restart. Tell the user which choice to make when a reload prompt is expected.

## Typical sequence for an agent

1. `funke info --json` to learn the project.
2. Edit or generate files; `funke assets refresh` for new assets.
3. `funke package add …` for needed modules.
4. `funke validate`, and fix the `FNK` analyzer warnings from the script build (`dotnet build`, or `funke editor recompile` with an editor open; `funke-script-debugging`).
5. `funke test` or `funke run` with an input script and screenshots (`funke-cli-testing`).
6. `funke build --release --json` when a build was asked for.

Reference: `Github-Docs/Documentation/Editor/Command-Line.md`. As an MCP server: `funke mcp` (`Editor/MCP-Server.md`).
