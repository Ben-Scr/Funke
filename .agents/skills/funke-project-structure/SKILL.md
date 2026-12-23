---
name: funke-project-structure
description: "Create or repair a Funke game project's on-disk structure, project.json, C# project, scene and prefab files, and startup scene registration."
---

# Funke Game Project Structure

Everything here describes a **game project folder** (what the Launcher creates and the Editor opens), not the Funke engine source tree. The authority is `Funke-Engine/src/Project/FunkeProject*.cpp` (`BuildProjectJson`, `Load`, `ResolvePaths`) and `Funke-Tooling/src/Project/FunkeProjectScaffold.cpp` (`ProjectTooling::Create`, `CreateDirectoryTree`).

## The folder tree

`ProjectTooling::Create` scaffolds exactly this:

```
<ProjectRoot>/
├── project.json                 # project config (see schema below)
├── <Name>.csproj                # the game's C# script assembly (SDK-style, net10.0)
├── <Name>.sln                   # VS solution wrapping the .csproj
├── global.json                 # .NET SDK version/roll-forward policy
├── .gitignore                   # bin/ obj/ .vs/ *.user NativeScripts/build/ Packages/
├── .vscode/settings.json        # OmniSharp + dotnet.defaultSolution
│
├── Assets/                      # ALL game-authored content (the .csproj globs Assets\**\*.cs)
│   ├── Scripts/                 # starter scripts live here (GameScript.cs); .cs may live anywhere under Assets/
│   │   └── GameScript.cs        # scaffolded starter EntityScript
│   ├── Scenes/                  # .scene files (SampleScene.scene scaffolded)
│   │   └── SampleScene.scene
│   └── …                        # your sprites (.png/.jpg…), audio (.wav…), fonts (.ttf), prefabs, dataassets — each with a .meta sibling
│
├── FunkeAssets/                 # engine-shipped assets copied into the project (default font, default textures…)
├── Packages/                    # installed packages + a copy of Funke-ScriptCore (GIT-IGNORED)
│   └── Funke-ScriptCore/        # Funke-ScriptCore.dll + .pdb (the scripting API you reference)
├── NativeScripts/               # optional C++ native-script project
│   ├── CMakeLists.txt           # generated
│   └── Source/                  # your .cpp native scripts
├── BuildProfiles/               # one .build file per build profile (see funke-build-and-ship)
└── bin/                         # compiled C# assembly output: bin/<Config>/<Name>.dll  (GIT-IGNORED)
```

Resolve these directories through `FunkeProject::ResolvePaths`. On a fresh clone, open the project in the Editor so `ConfigurePackages` restores the ignored ScriptCore DLL. Keep each asset's `.meta` beside it as described below.

## `project.json` schema

Written by `BuildProjectJson`, read by `Load`. Field names are exact. (Defaults shown are the C++ member defaults.)

```jsonc
{
  // Identity
  "projectFormatVersion": 4,        // current schema; requires a valid engineVersion and an explicit "modules"
  "name": "MyGame",
  "engineVersion": "…",              // FNK_VERSION at create time

  // Scenes
  "startupScene": "SampleScene",     // scene loaded first at runtime
  "lastOpenedScene": "SampleScene",  // editor convenience
  "buildScenes": ["SampleScene"],    // shipping roots; the builder uses the first enabled entry as startup

  // Global C# systems instantiated at startup (persist across scene loads)
  "globalSystems": [
    { "className": "GameManager", "active": true }
    // legacy string form ["GameManager"] is also accepted (implies active=true)
  ],

  // Editor game-view
  "gameViewAspect": "16:9",
  "gameViewVsync": true,

  // Build window (the shipped game's window)
  "buildWidth": 1920, "buildHeight": 1080,
  "buildMinWidth": 0, "buildMinHeight": 0, "buildMaxWidth": 0, "buildMaxHeight": 0,
  "buildFullscreen": true,
  "buildFullscreenMode": "Exclusive",     // Exclusive | BorderlessWindowed | Maximized
  "mobileOrientation": "Auto",           // Auto | Landscape[Left/Right] | Portrait[UpsideDown/Any] | AnyExceptUpsideDown | Any
  "buildResizable": true,
  "buildRunInBackground": true,
  "buildAspect": "Free Aspect",

  // Executable & branding
  "executableName": "",                   // empty → derive from name + platform ext
  "productName": "",                      // display label; empty → name (does not change project identity)
  "buildVersion": "1.0.0",
  "buildCompany": "",
  "appIcon": "",                          // project-relative path to icon image

  // UI canvas reference resolution
  "uiReferenceWidth": 1920, "uiReferenceHeight": 1080,
  "uiScaleMode": "MatchWidthOrHeight",    // or "Fit" (whole reference always visible) / "Fill" (covers screen)
  "uiScaleMatch": 0.5,                    // MatchWidthOrHeight only: 0=match width, 1=match height
  "cursorImagePath": "",
  "uiInteractableCursorImagePath": "",

  // Splash screen
  "splashScreen": {
    "enabled": true, "durationSeconds": 0.7, "fadeInSeconds": 0.5, "fadeOutSeconds": 0.0,
    "imagePath": "", "backgroundImagePath": "", "customText": "",
    "backgroundR": 0.05, "backgroundG": 0.05, "backgroundB": 0.07,
    "fontColorR": 1.0, "fontColorG": 1.0, "fontColorB": 1.0, "fontSize": 20.0
  },

  // Packages allow-list (see funke-author-package). Empty/absent has specific fail-closed semantics there.
  "packages": [],

  // Engine modules ("Funke.2D", "Funke.3D", "Funke.Physics2D", "Funke.Physics3D"; none = UI-only app). Physics is
  // separate: a dimension alone has no bodies/colliders. "Funke.Scripting.CSharp" and "Funke.Scripting.Bolt" switch
  // the script languages on: a project WITHOUT them runs no C# / Bolt scripts (no .NET runtime starts,
  // exports ship none, `funke validate` errors on leftover .cs/.bolt files), so keep them when editing the list.
  // "Funke.TextShaping" (off in new projects) shapes text with HarfBuzz: add it for Arabic/Hebrew/Indic/Thai text,
  // right-to-left text or ligatures; without it text is one glyph per character, left to right.
  // Format 2+ requires the key; older projects expand on load (format 1: absent = all, dimension implies physics;
  // format <= 2: both script languages added; format <= 3: Funke.TextShaping added). See the modules table in Engine-Modules.md. The editor offers only these
  // modules' components; builds ship a runtime compiled without the others and refuse scenes that use them.
  // Only "Funke.3D" opens the Editor View in 3D mode. Edited via Package Manager > Engine Modules or
  // `funke package add|remove Funke.3D`; installing a package whose manifest lists `modules` adds them. See Github-Docs/Documentation/Engine-Core/Engine-Modules.md.
  "modules": ["Funke.2D", "Funke.Physics2D", "Funke.Scripting.CSharp", "Funke.Scripting.Bolt"],

  // Runtime behavior
  "showRuntimeStats": true,               // FPS / frame-time overlay in shipped build; omit = on for Development, off for Release
  "showRuntimeLogs": true,                // log console in shipped build; omit = same as above
  "devConsole": true,                     // omit = on for Debug/Development, off for Release
  "prefsProfile": "",                     // non-empty isolates PlayerPrefs/SaveData under Profiles/<name>
  "physicsTickRate": 50,                  // fixed updates per second, clamped to 1–240
  "graphics": { "postProcessingEnabled": true, "renderScale": 1.0 },  // quality defaults; written only when non-default (legacy top-level "enablePostProcessing" is still read)
  "mobileGraphics": { "renderScale": 0.8 },  // optional, Android/iOS: same keys; absent = lighter automatic values derived from "graphics"

  // Serialization & ECS
  "assetSerializationFormat": "Json",     // Json | Binary — applies to .scene/.prefab/.dataasset
  "entityBits": 20,                       // 16|20|22|24|28 → max 2^N-1 entities

  // Build profile & rendering (see funke-build-and-ship)
  "activeBuildProfile": "",               // active named profile
  "buildProfile": "Development",          // Development | Release | Debug (written only when not Development)
  "renderBackend": "Auto",                // Auto|Vulkan|Direct3D11|Direct3D12|OpenGL|Metal|OpenGLES
  "customDefines": [],                    // extra #define constants baked into the C# assembly

  // Default font asset GUID (as a uint64 string)
  "defaultFontAsset": "…",
  "fontBakeStep": 0,                      // 0 = adaptive size ladder, >0 = multiples of N pixels
  "fontAtlasBudgetMb": 128,               // 0 = unlimited; otherwise LRU atlas budget
  "fontSystemFallback": true,             // OS fonts for characters no project font has (written only when false)

  // Optional profiler block in shipped builds
  "profiler": { "enableInRuntime": false, "trackInBackground": false, "samplingHz": 60, "trackingSpan": 200, "modules": {} },

  // Editor-only naming rules
  "editorEnsureUniqueEntityNames": true,
  "editorEntityNameSuffix": "ParenthesizedNumber"  // SpaceNumber|ParenthesizedNumber|HyphenNumber|UnderscoreNumber
}
```

Scene/startup names are validated (`IsValidSceneName`): no leading `.`, no path separators / `:`, no `..`, no shell metacharacters.

## The game's C# script assembly

`ProjectTooling::Create` generates the SDK-style project. It enables unsafe blocks, dynamic loading, copying local lock-file assemblies and nullable annotations. Default Compile/None items and framework-suffixed output paths are disabled. `Private=true` copies ScriptCore locally. Preserve the generated settings when changing the project.
- **Target:** `net10.0`, output `Library`. Assembly = `<Name>.dll` in `bin/<Config>/`. Visual Studio IntelliSense requires Visual Studio 2026 (18.0+) for this target; VS2022 remains usable for the native v143 solution only.
- **Compile glob is `Assets\**\*.cs`** — you can put scripts anywhere under `Assets/`, not only `Assets/Scripts/`. (Older projects globbed `Assets\Scripts\**` and are auto-migrated on open.)
- **Scripting API reference** is a plain DLL `<Reference>` to `Packages\Funke-ScriptCore\Funke-ScriptCore.dll` (copied in on create/open by `ConfigurePackages`) — **not** a NuGet/ProjectReference. This is what gives you `EntityScript`, `SceneSystem`, `GlobalSystem`, `DataAsset`, `Input`, `Time`, etc.
- **Three configs:** `Debug` / `Release` / `Dist` (Dist = optimized, no symbols, shipped).
- **Two auto-generated imports:** `Packages/FunkePackages.props` (managed by the package installer) and `Packages/FunkeDefines.props` (regenerated on every save: `FUNKE_EDITOR` vs `FUNKE_BUILD`, build-profile defines, platform define, and your `customDefines`). Don't edit these by hand. (See `funke-build-and-ship` for what the defines mean.)

## Scene & prefab files

`.scene` / `.prefab` / `.dataasset` are serialized as **JSON** in new projects (`ProjectTooling::Create` writes `assetSerializationFormat: "Json"`), or **Binary** if the project uses that setting — a `project.json` without the key reads as Binary (older projects). `funke convert --format json|binary` switches a project. JSON is what you reason about; binary is the same data in a compact `FNKSCNB`-tagged container.

The starter `SampleScene.scene` contains a `Camera` entity with `Transform2D` and `Camera2D` (orthographic size 5, zoom 1). See [scene JSON](../funke-make-a-game/references/scene-json.md) for editable component examples.

A scene file holds: a format `version`, the scene `name` (+ id), a `systems` array (C# `SceneSystem` class names, resolved by simple class name; plus saved settings), and an `entities` array. Each entity carries its components as named members (`Transform2D`, `SpriteRenderer`, `Rigidbody2D`, `BoxCollider2D`, …), script field values, and parent/child hierarchy.

Important behaviors:
- **Only authored entities are saved.** Entities you spawn at runtime (`Entity.Create`, `Instantiate`) vanish on scene reload — by design.
- **Saving writes the supported serialized state.** Unknown component keys and runtime-only data are not preserved as an arbitrary JSON round trip; compile scripts before saving authored script fields.
- A **prefab** is a saved entity tree (`.prefab`); instances track their source prefab and may carry per-instance overrides.

### `.meta` files

One JSON sidecar per asset, holding the stable `AssetGUID`/`uuid` and the asset `kind` (+ import settings like texture filter/wrap and sprite slices). Generated on first discovery if missing — **but a regenerated `.meta` gets a NEW GUID, breaking old references.** Always move/commit `.meta` alongside its asset.

## How scenes register at runtime

The Runtime (`Funke-Runtime`, `RuntimeApplication::ConfigureScenes`) reads `project.json` and:
1. For each enabled name in `buildScenes`, calls `RegisterScene(name).OnLoadFromFile(path)` with the resolved `.scene` path (format auto-detected from the magic bytes). This file-backed definition also enables worker preparation for asynchronous loading.
2. Marks the `startupScene` as the startup scene (falling back to `lastOpenedScene`, then `"SampleScene"`). If the startup scene isn't in `buildScenes`, it's registered anyway.
3. Only the startup scene auto-loads; the rest load on demand via `SceneManager` (from C#: `SceneManager.LoadScene("Name")` — see `funke-scripting-guide`).

`SceneManager.LoadScene` also loads a shipped `.scene` that isn't listed (`ProjectSceneLoader` registers it on first use). Asset pruning starts with enabled build scenes and follows reachable GUID/path/name references in serialized assets and C# literals; these can retain additional scenes. Computed names alone cannot ensure inclusion, so list every intended shipping scene explicitly. Entries can be `{ "name": "…", "enabled": false }` objects; disabled entries are not build roots (`GetEnabledBuildScenes`) but another reachable reference may still retain them.

## Creating / duplicating a project

`ProjectTooling::Create(name, parentDir[, directoryName])` runs: create dir tree → copy `Funke-ScriptCore.dll/.pdb` into `Packages/Funke-ScriptCore/` → write default build profiles → copy engine `FunkeAssets/` → write `project.json` → write starter `SampleScene` → write `<Name>.csproj` + `.sln` → write starter `Assets/Scripts/GameScript.cs` → write `.vscode/settings.json` → generate native-script CMake files → write `.gitignore`. `Duplicate(...)` copies the project folder as-is (skipping `bin/`, `obj/`, `.vs/`, `.git/`, `Builds/`, `NativeScripts/build/`, `*.user`), renames the `.csproj`/`.sln` and rewrites `project.json` with the new name — asset GUIDs are **not** remapped, so references stay valid inside the copy. Humans normally trigger this from the **Launcher**.

`Create(name, parentDir, directoryName, const ProjectTemplate*, progress)` uses a project template instead of the built-in starter: the template's `Assets/` replaces the starter scene and scripts (scenes converted to the project format, `{{ProjectName}}` / `{{ProjectIdentifier}}` expanded) and its `modules` go into `project.json`. Templates live in `<engine root>/templates/<Id>/template.json` (`Funke.2D`, `Funke.3D`: a camera-only scene, plus a light in 3D) and in `%LOCALAPPDATA%/Funke/Templates` (user templates from `ProjectTemplates::CreateFromProject`, the Launcher's **Save as Template...** / Templates page; `UpdateUserTemplate` and `RefreshFromSourceProject` edit them, `FUNKE_USER_TEMPLATES_DIR` overrides the folder for tests). A template's optional `project.json`, `BuildProfiles/`, `NativeScripts/Source/` and `Packages/<local>/` carry settings, profiles, native scripts and local packages into new projects; see `Project/ProjectTemplate.hpp`.

The generated `Assets/Scripts/GameScript.cs` is an `EntityScript` that logs a greeting in `OnStart` and supplies an empty `OnUpdate`.

## Related skills

- `funke-scripting-guide` — what goes in those `.cs` files.
- `funke-assets-and-content` — GUIDs, `.meta`, Data Assets, loading assets.
- `funke-build-and-ship` — turning this project into a distributable game.
- `funke-inspector-ruleset` — the attributes that expose script fields in the Editor.
