---
name: funke-authoring-files
description: "Index of every file an agent writes in a Funke project and the rules that make each one load: scenes, prefabs, .meta files and GUIDs, Data Assets, animation clips and controllers, materials, shaders, localization, project.json, build profiles, input scripts and test suites. Use before creating or editing any project file by hand or by generator, and when a file is rejected, half-loads or loses its references."
---

# Project files an agent writes

Funke projects are plain files. An agent may write them directly, through a generator script, through the `funke` commands, or through `funke editor apply` in an open editor. Whatever the route, **run `funke validate --project <root>` afterwards** and read the log: a file can load partly and still be wrong.

JSON Schemas exist for scenes, prefabs, test suites, input scripts, apply batches and materials: `funke schema list`, `funke schema <kind>`. Validate against them before running; they reject misspelled keys that the engine would ignore without a word. The `scene` and `prefab` schemas are generated from the engine and list each built-in component's accepted keys; `funke validate` warns about keys outside them.

## Which route

| Situation | Route |
|---|---|
| A command exists (slicing, prefab apply, packages, metas) | the `funke` command (`funke-cli`) |
| A scene is open in an editor and needs a precise change | `funke editor apply` with fresh tokens (`funke-cli-editor-bridge`) |
| Many placed objects, levels, UI screens, data sets, art | a generator script in `Tools/` that is re-run, never hand-patched output (`funke-make-a-game` → Generators) |
| A handful of entities | write the JSON by hand |

Binary scenes cannot be edited as text: `funke convert --format json` first.

## Files and their rules

| File | Where | Format reference | Rules that bite |
|---|---|---|---|
| `*.scene` | `Assets/Scenes/` | `funke-make-a-game` → `references/scene-json.md` | see below |
| `*.prefab` | `Assets/Prefabs/` | same reference, *Prefab file* | variants use `"PrefabRef"` plus `Overrides`; instances keep overrides |
| `*.meta` | next to every asset | `funke-make-a-game` → `references/assets-and-meta.md` | write it **before** the asset; GUIDs never change |
| `*.dataasset` | `Assets/Data/<Type>/` | `funke-make-a-game` → `references/data-driven.md` | field values follow the script field encodings |
| `*.anim`, `*.animctrl` | `Assets/` | `references/scene-json-components.md` → Animation; `Engine-Core/Animation.md` | clip keys address Inspector properties; a script must not also drive an animated property |
| `*.material` | `Assets/Materials/` | `funke-shader-materials` | `"shader"` is a GUID string; property JSON type must match the declaration |
| `*.wgsl` | `Assets/Shaders/` | `funke-shader-authoring` | only `fn surface` and `fn vertex`; `@target` must match where it is used |
| `Assets/Localization/<code>.json` | fixed folder | `Engine-Core/Localization.md` | `meta` plus flat `strings`; UTF-8 without BOM |
| `*.cs`, `*.cpp` | `Assets/Scripts/…` | `funke-scripting-guide`, `funke-native-scripting` | class name is the identity, not the file name |
| `project.json` | project root | `funke-project-structure` | change `modules` and `packages` only with `funke package` |
| `BuildProfiles/*.build` | project root | `funke-build-and-ship` | options apply per profile; the CLI flags override for one build |
| input script `*.json` | `Tests/Input/` | `funke-cli-testing` | each step has one time and one action |
| test suite `*.test.json` | `Tests/` | `funke-cli-testing` | unknown fields fail; `waitUntil` needs a game budget and `timeoutSeconds` |
| apply batch `*.json` | anywhere | `funke-cli-editor-bridge` | tokens must be fresh; new `requestId` per attempt |

## Scene and prefab JSON: the rules that cause most failures

- The parser is strict JSON: no comments, no trailing commas, UTF-8.
- `"entities"` is required. `"systems"` lists `SceneSystem` class names; field values inside `systems` must be **strings**.
- Every entity has a unique `uuid` written as a decimal **string**. `parentUuid` is a string too and must exist.
- One bad entity (duplicate uuid, wrong type) rejects the **whole file**. A missing prefab or asset only produces a placeholder and a warning.
- A world entity has `Transform2D` **or** `Transform3D`; a UI entity has `RectTransform2D`. Never two of them.
- 2D rotation in JSON is in **radians**; 3D rotation is Euler degrees.
- Asset references are GUIDs as decimal strings. A GUID that matches no `.meta` draws magenta or nothing and logs no error at load.
- Colliders: `layer` is a bit mask and must be non-zero. 2D collision callbacks need `"registerContacts": true` on one of the two colliders.
- Physics components do nothing unless the project has the physics module.
- Script attachments name the class (`className`, full name with namespace) and carry `ScriptFields`. References to entities and components inside them must point at entities in the same file.
- Scene names are unique in the project and are found by file name; register shipped scenes in `project.json` `buildScenes`.
- When the editor saves a scene it rewrites the file from live state. Unknown keys are dropped, and so are `ScriptFields` of classes the compiled assembly does not know. Compile the scripts before the scene is opened and saved in the editor.
- A scene open in the editor with unsaved edits wins over a file written underneath it. Edit with the scene closed, or tell the user to choose **Reload**.

## Metas and GUIDs

- Every asset file has a sibling `.meta` holding its GUID and import settings. Folders have none.
- `funke assets refresh` writes missing metas; `funke assets guid <path>` prints one.
- An open editor gives a new file a random GUID the instant it appears. A generator therefore writes the `.meta` first, then the asset, both atomically (temporary file, then rename) and only when the content changed.
- Derive GUIDs from a stable key such as the asset path. Never from a list index, and never re-roll them: scenes and data reference them.
- Copying a project with `cp -r` copies its `FunkeAssets` snapshot too; delete that folder in test copies so the engine's current built-in assets are used.

## Text and encoding

- UTF-8 without BOM. In Python write with `write_bytes` or `newline='\n'`, and `ensure_ascii=False` for JSON with non-ASCII text.
- Do not pass files with non-ASCII characters through Windows PowerShell `Get-Content`/`Set-Content`.
- Numbers in script fields and data use the invariant format (`1.5`, never `1,5`).

## Generated versus hand-tuned

A generator may create the first version of a data file. Once a person tunes it in the Inspector, the file is the source of truth and the generator only adds missing files. Scenes a generator owns are regenerated, not edited by hand; say which is which in `Design/GameBrief.md`.

## Check

1. `funke validate --project <root>` (add `--strict` to fail on warnings).
2. `funke test` or `funke run --screenshot-at …` and open the screenshot.
3. Read the log for "Missing Prefab", unresolved GUIDs and dropped fields.

Reference: `Github-Docs/Documentation/Engine-Core/Scenes.md`, `Assets/Assets.md`, `Assets/Data-Assets.md`, `Editor/Command-Line.md`.
