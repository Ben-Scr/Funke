# Editor Bridge (`funke editor`)

`funke editor` drives an editor that is **already open**: enter and leave Play mode, tap buttons, press keys, run console commands, take screenshots at any resolution, rebuild the scripts and read the log. It is made for AI agents and test scripts that would otherwise loop through *build → start the runtime → test → close → rebuild*. With the bridge the editor stays open, scripts hot-reload, and every check is one command. AI agents that speak the Model Context Protocol can use the same commands as tools through [`funke mcp`](MCP-Server.md), with screenshots returned as images.

Nothing on the desktop changes while it works:

- no window is moved, focused, resized or brought to the front,
- no OS mouse or keyboard input is sent; input goes straight into the game,
- the editor may sit behind other windows or be **minimized**. Screenshots are rendered offscreen, so they work there too.

## UIEditor

Use `--pid` when two editors have the same project open. `scenes` lists the loaded project scenes and the open prefab, if any. The editor overlay and internal viewport cameras are excluded. Target an inactive scene directly with its scene ID for queries or edits. Selecting an entity in another scene makes that scene active.

The following PowerShell sequence assumes a UIEditor process ID in `$editorPid`, a scene called Forest, and an entity named Crate in the current scene.

```powershell
funke editor exec "uied scene.add Forest" --pid $editorPid
funke editor scenes --pid $editorPid --json
funke editor select Crate --pid $editorPid
funke editor exec "uied entity.move Forest" --pid $editorPid
funke editor save-scene --pid $editorPid
```

The UIEditor console also accepts `uied scene.activate <name>`, `uied scene.up <name>`, `uied scene.down <name>` and `uied scene.remove <name>`. Check `funke editor status` after console commands to verify the active scene and unsaved changes. The bridge command `save-scene` saves all changed project scenes. Use `prefab save` for the open prefab.

## Structured scene inspection

These commands query the editor main thread and return format version 1. Select an editor with `--pid` or `--project` as for other bridge commands.

```powershell
funke editor scenes --json
funke editor entities --scene-id 1 --context edit --limit 100 --json
funke editor inspect --scene-id 1 --entity-id 12345678901234567890 --component Transform2D --property Position --json
funke editor schema --component Transform2D --json
```

Use IDs returned by `scenes` and `entities`; the numbers above are placeholders. Scene queries require IDs rather than potentially ambiguous names. Scene responses contain `editorSessionId`, `sceneId`, `sceneInstanceId`, `context`, `revision`, `schemaRevision`, dirty state, frame and game time. A session is valid only in that editor process. Reload/replacement and play transitions invalidate instance tokens. Authoring changes and undo/redo advance the revision; registry metadata and script recompilation change the schema revision.

`entities` accepts `--name` (substring), `--parent-id`, `--component`, `--limit` (1–500, default 100) and `--cursor`. Results sort by numeric persistent ID. Pass back the opaque `nextCursor` with the same filters. Stale cursors fail. Runtime responses declare `consistency: "single_response"`: each page has its own frame and time, so pages are not a frozen gameplay snapshot.

`inspect` accepts component and property projections; property paths come from the schema and may differ from scene-file keys. Active variant children use dotted paths. Schema exposes types, ranges, enums, dependencies, conflicts, module availability, reference filters and conditional editability. For C# fields use `script:Fully.Qualified.Class` with a scene/entity target. Metadata-backed native scripts and packages are readable; unsupported custom fields are explicitly marked. Managed component authoring metadata uses `managed:Class`; live managed-component fields without a readable binding are reported as unsupported, not defaulted.

IDs and 64-bit integers/enums are decimal **strings**. Vectors/colors use numeric arrays; booleans, strings and finite floats retain their JSON types. References are typed objects with string IDs (use the returned schema/value shape, including reference kind and component or slice qualifiers). Unsupported types, missing projected properties and nonfinite values fail explicitly. Query arguments are limited to 32 KiB and responses to 1 MiB.

## Transactional scene changes

```powershell
funke editor apply --file create-player.json --json
funke editor apply-status --request-id create-player-001 --session-id <editorSessionId> --json
```

Its JSON Schema is printed by `funke schema editor-apply` ([editor-apply.schema.json](../../../Funke-CLI/schemas/editor-apply.schema.json)); property value shapes depend on the component and come from `funke editor schema`.

An apply file uses current tokens from a scene query:

```json
{
  "schemaVersion": 1,
  "requestId": "create-player-001",
  "target": {
    "editorSessionId": "<session>", "context": "edit",
    "sceneId": "<scene>", "sceneInstanceId": "<instance>"
  },
  "expectedRevision": "<revision>",
  "expectedSchemaRevision": "<schemaRevision>",
  "dryRun": false,
  "operations": [
    { "op": "entity.create", "localId": "player", "name": "Player" },
    { "op": "component.add", "entity": { "localId": "player" }, "component": "Transform2D" },
    { "op": "property.set", "entity": { "localId": "player" }, "component": "Transform2D", "property": "Position", "value": [2, 3] }
  ]
}
```

Script collection fields are set as a whole: a `List<T>` as a JSON array (`"value": [3, 1, 4]`, or one object per row for a list of structs), a nested list as an array of arrays, a `Dictionary<K, V>` as an array of pairs (`"value": [["speed", 3.5], ["mass", 1.25]]`). `inspect` returns the same shapes.

Operations are `entity.create`, `entity.rename`, `entity.delete` (subtree), `entity.parent` (optional `parent` reference and `siblingIndex`), `component.add`, `component.remove`, `property.set`, and the prefab operations below. Existing entities use `{"id":"…"}`; new ones use an earlier `localId`. Reference values may use `localId` with the same kind/type qualifiers as persistent references. `history.undo` or `history.redo` must be the only operation. Script attachments use `script:Class`: a compiled C# class, or a C++ class of the loaded native script library.

### Prefab instances

`entities` rows and `inspect` results of entities that belong to a prefab instance carry a `prefab` object: `guid`, `path` (`Assets/...`), `instanceRootId` and `isInstanceRoot`. In Edit mode `inspect` adds `overrides`, the override paths of that entity, and `instanceHasOverrides` for the whole instance.

| Operation | Does |
|---|---|
| `prefab.instantiate` | `localId`, `prefab` (GUID or project path such as `Assets/Prefabs/Crate.prefab`), optional `name`. Places an instance at the scene root, like dropping the prefab into the Entities panel. Later operations in the batch can parent it, rename it and set properties of the prefab root's components through its `localId` |
| `prefab.revert` | `entity` (any entity of the instance). Without `path` it reverts the whole instance, like **Revert All**. With `path`, one of the entity's `overrides`, it reverts that field only. The reverted entities are rebuilt with the same persistent ID; later operations on that instance need a new batch |
| `prefab.unpack` | `entity` (any entity of the instance). Turns the whole instance into scene entities, like **Unpack Prefab**. Entities keep their persistent IDs; nested instances of other prefabs stay instances |

```json
{ "op": "prefab.instantiate", "localId": "crate", "prefab": "Assets/Prefabs/Crate.prefab", "name": "Crate A" },
{ "op": "property.set", "entity": { "localId": "crate" }, "component": "Transform2D", "property": "Position", "value": [3, 2] }
```

Failures add `prefab_not_found` (unknown GUID or path, or an unreadable prefab), `not_prefab_instance` and `override_not_found`. A prefab whose components cannot be restored exactly (see below) fails with `apply_failed` and leaves the scene unchanged.

Writing an instance's overrides into the `.prefab` file is not a batch operation, because it changes a file and every open instance and cannot be undone (the Inspector's **Apply All** cannot be undone either):

```powershell
funke editor prefab-apply --scene-id 1 --entity-id 12345678901234567890 [--expected-revision <rev>]
```

The entity can be any entity of the instance. Like **Apply All**, it writes everything except the instance root's name and placement (position and rotation; for a UI root also anchors and fill), which stay overrides of this instance, so other instances keep their own names and positions. The result reports `changed: false` when the instance has no other overrides. The refresh rebuilds the instance, so query child entity IDs again afterwards.

`funke editor prefab apply` is the same command. The other prefab commands also change files and are not batch operations:

| Command | Does |
|---|---|
| `prefab open <prefab> [--save \| --discard]` | Enters Prefab Mode for the prefab (GUID or project path such as `Assets/Prefabs/Tower.prefab`), like double-clicking it in the Project panel. Edit mode only. If another prefab is open with unsaved changes, `--save` or `--discard` says what to do with them |
| `prefab status` | Whether Prefab Mode is open (`prefabMode`) and, if so, the prefab's `sceneId`, `sceneInstanceId`, `revision`, `prefab` path, `guid`, `rootId`, `dirty`, `autoSave` and `entitiesOutsideRoot` |
| `prefab save` | Writes Prefab Mode to its `.prefab` and refreshes every loaded instance, like Ctrl+S |
| `prefab close [--save \| --discard]` | Leaves Prefab Mode. Unsaved changes are refused (`unsaved_changes`) unless `--save` or `--discard` is given. Closing ends the prefab's undo history |
| `prefab create --scene-id <id> --entity-id <id> [--path <Assets/....prefab>]` | Saves the entity and its children as a new prefab and turns them into its instance, like dragging the entity from the Entities panel onto the Project panel. Child prefab instances stay nested. Without `--path` the file is `Assets/Prefabs/<entity name>.prefab`, numbered when taken; an explicit path must lie in the project and be free. The entity gets a new persistent ID, returned as `entityId`. Edit mode only |
| `prefab variant <prefab> [--path <Assets/....prefab>]` | Creates a variant of the prefab with no overrides yet, like **Create Variant** in the Project panel. Default path: `<base> Variant.prefab` next to the base. Open it with `prefab open` to edit it; saving stores only the differences to the base |

While Prefab Mode is open, `scenes` lists it as a scene with `"kind": "prefab"`, the prefab's `name` and `prefab` path, and `rootId` (other scenes have `"kind": "scene"`). `entities`, `inspect`, `schema`, `apply` and `prefab create` take its `sceneId` like any other scene, so batches edit the prefab's contents with one undo step each. Parent new entities under `rootId`: only the root's subtree is saved, so `prefab save` and `prefab close --save` refuse with `entities_outside_root` while other top-level entities exist. A `prefab.instantiate` parented under the root nests another prefab; an instance of the open prefab itself fails with `prefab_cycle`.

With the editor preference **Auto Save Prefabs** on (the default), the editor writes Prefab Mode changes to disk within a frame or two, as it does for edits in the UI; `dirty` is then rarely true and `prefab save` changes nothing. `funke editor screenshot` renders the game camera of the open scene, not Prefab Mode.

A nested prefab, end to end:

```powershell
funke editor prefab create --scene-id 1 --entity-id <tower> --path Assets/Prefabs/Tower.prefab
funke editor prefab create --scene-id 1 --entity-id <gem> --path Assets/Prefabs/Gem.prefab
funke editor prefab open Assets/Prefabs/Tower.prefab      # note sceneId, sceneInstanceId, revision, rootId
funke editor apply --file nest-gem.json                   # prefab.instantiate Gem + entity.parent under rootId
funke editor prefab save
funke editor prefab close
```

Failures report `ok: false` with `code`: `prefab_not_found`, `not_in_prefab_mode`, `unsaved_changes`, `entities_outside_root`, `read_only_context` (Play mode), `entity_not_found`, `scene_not_found`, `stale_scene_instance`, `revision_conflict`, `open_failed`, `save_failed` or `create_failed` (path taken, outside the project, not `.prefab`, or the write failed), with the reason in `error`. They exit with code 1; a busy editor exits with 3 and no editor with 4, as for every command.

The whole batch is validated before application: exact types, finite values, bounds, enums, references, read-only/conditional fields, active variants, dependency closure, conflicts and hierarchy cycles. Conditional or nested variant writes following another change to that entity require a separate batch with fresh tokens. Free commands, exports and imports are not batch operations.

A batch only touches what undo can restore exactly. Anything else is rejected before mutation with `unsupported_operation`, also when it merely sits in an affected subtree:

- **Built-in components** are supported.
- **Package components** need a restore contract, declared after registration with `Package::SetRestoreContract<T>` ([Package System](../Packages/Package-System.md#the-package-api-surface)). Undoing a step whose package has since been unloaded fails with `package_unloaded` and leaves the scene and the step unchanged.
- **C# `IComponent` structs** are supported when their byte layout is known. The contract version is a fingerprint of that layout, so after a hot reload that reorders, retypes or resizes fields, older undo steps fail with `schema_conflict` instead of restoring bytes into the wrong fields. Structs with pointer-sized handle fields and Bolt struct components are rejected.
- **C++ native scripts** are supported in edit mode: `component.add` attaches a class of the loaded native library and `property.set` writes its authored fields, the values the scene file saves. Undo and redo restore the script and these values, never instance memory or function pointers. An entity whose native script has a live instance (Play mode) is rejected, and loading or unloading the native library between validation and commit is a `revision_conflict`.

Dry runs allocate no entity IDs, invoke no setters/component-add callbacks and create no history entry. A successful effective batch creates one undo entry; undo/redo restores persistent IDs, hierarchy, references and prefab instance data through the editor restoration path. Application failure rolls supported scene state back and preserves dirty state and existing history. Revisions remain monotonic. `rollback_failed` means restoration failed and requires inspecting/recovering the affected scene; it never claims an unchanged scene. Saving is explicit with `save-scene`.

Batches allow 1–128 operations and at most 1 MiB JSON; affected subtree snapshots are capped at 16 MiB. Results include created IDs and before/after revisions. Identical request retries return the cached result for ten minutes, before checking the now-old revision. A changed payload with the same ID fails; expired IDs are not replayed. The session retains at most 4096 IDs / 32 MiB of cached payload/results and rejects further requests at capacity. Use a new ID after dry-run or any changed request.

Failures include `revision_conflict`, `schema_changed`, `entity_not_found`, `component_conflict`, `read_only_property`, `invalid_reference`, `unsupported_operation`, `apply_failed` and `rollback_failed`, with an explanatory `error` and operation index where applicable. Undo and redo add `schema_conflict`, `package_unloaded` and `restore_failed`; a result with `recoveryRequired: true` names the next step, which is `history.recover` sent as the only operation. Transport/usage failures remain distinct from business failures.

## Quick start

```powershell
funke editor status                          # project, scene, edit/play, script build, game surface
funke editor play --size 1080x2400           # Play mode, game laid out for a 1080x2400 phone screen
funke editor screenshot shot.png             # offscreen render of the game camera, 1080x2400
funke editor tap 0.5 0.4                     # touch at 50 % / 40 % of the game surface
funke editor tap 540 975 --px                # same, in screenshot pixels
funke editor key Space
funke editor exec "coins.add 50"             # dev console line, prints its output
funke editor wait --seconds 2                # let the game run 2 s of game time
funke editor logs --level warning
funke editor stop
```

Run the commands in the project folder, or pass `--project <dir>`. With one editor open, any folder works. `funke editor list` shows the running editors. `--pid <n>` picks one directly.

## Commands

| Command | Does |
|---|---|
| `status` | Project, open and unsaved scenes, state (`edit`, `starting`, `playing`, `paused`), script build (`compiling`, last result and compiler errors), `scripts.stoppedNative` (C++ scripts stopped after a thrown callback: scene, entity, script, error; up to 32), game surface size, editor version and pid |
| `list` | Running editors (reads the discovery files only) |
| `play [--scene <name>] [--size WxH] [--fixed-step <fps>] [--seconds <s> \| --frames <n>] [--pause] [--no-wait]` | Enters Play mode and returns once the game runs. A pending script compile finishes first. With `--seconds`/`--frames` the game then runs that long before the command returns. `--pause` pauses the game in the last of those frames (without them: before its first frame), so no frames run before your next command; then continue with `step`. With `--fixed-step` every played frame advances exactly that step, the first one included. `--scene` opens that scene first (`--save`/`--discard` decide about unsaved changes) |
| `stop`, `pause`, `resume` | Same as the toolbar buttons |
| `step [--frames <n>]` | Runs n game frames, then pauses. A paused game resumes at the next frame boundary, so every stepped frame is a whole frame, fixed updates and physics included |
| `wait --seconds <s> \| --frames <n>` | In Play mode: game time; pauses don't count. In Edit mode: real time |
| `exec "<line>"` | A [developer console](Testing.md#developer-console) line, including your `[DevCommand]`s. Exit code 1 when the command failed |
| `recompile [--no-wait]` | Rebuilds C# and native C++ scripts and prints compiler errors, and the C# warnings, including the [script analyzer](../Scripting/Script-Analyzer.md)'s `FNK` findings (`--json`: `errors`, `warnings`). With **Exit Play Mode On Recompilation** on (the default), Play mode stops first, exactly as when you save a script |
| `screenshot <out.png> [--width W --height H \| --size WxH]` | Renders the game surface (main camera or [explicit views](../Engine-Core/3D.md#split-screen-and-camera-outputs), with UI and post processing) offscreen. Without a size: the game's current surface |
| `input <script.json> [--fixed-step <fps>] [--screenshot-dir <dir>]` | Runs an [input script](Testing.md#input-scripts) in Play mode and returns when it is done, with the console outputs and screenshot paths. Relative screenshot names land next to the script |
| `tap <x> <y> [--hold <s>]` | Touch (first finger, which also drives the mouse like a real touch screen) |
| `click <x> <y> [--button left\|right\|middle] [--hold <s>]` | Mouse click |
| `drag <x1> <y1> <x2> <y2> [--duration <s>] [--mouse]` | Touch drag (or mouse with `--mouse`) with a move about every 1/60 s, so scroll views see a real drag |
| `key <name> [--hold <s>]` | `Space`, `A`, `Enter`, `Esc`, `Left`, `LeftShift`, `F1`, ... |
| `surface <WxH>`, `surface --clear` | Sets or clears the fixed game surface (also `play --size`) |
| `open-scene <name \| path.scene> [--save \| --discard]`, `save-scene` | Edit mode only |
| `quit [--save \| --discard] [--no-wait]` | Closes the editor (Edit mode only) and waits until the process has ended. Unsaved scenes or prefabs are refused and listed, without the editor's dialog, unless `--save` or `--discard` says what to do with them |
| `select <entity name \| id>`, `select --clear` | Selects the first entity with that name (or persistent id) in the open scene, like a click in the Entities panel, so the Inspector and selection gizmos show it |
| `prefab-apply --scene-id <id> --entity-id <id>` | Writes a prefab instance's overrides into its `.prefab` (Edit mode only, not undoable); see [Prefab instances](#prefab-instances) |
| `prefab open\|save\|close\|status\|apply\|create\|variant ...` | Prefab Mode, Apply, Create Prefab and Create Variant; see [Prefab instances](#prefab-instances) |
| `logs [--since <n>] [--level warning] [--tail <n>] [--contains <text>] [--follow]` | Editor and game log lines. Each answer ends with the number to pass to `--since` next time |

Positions are `0..1` of the game surface from the top-left, or pixels with `--px` (the pixels of a screenshot taken at the surface size).

The editor adds console commands for authoring checks through `exec`: `editor.undo` and `editor.redo` act like Ctrl+Z / Ctrl+Y on the open scene or prefab, and `editor.brush ...` paints the selected tilemap with the same one-step-per-stroke undo as the Editor View ([Brush tools](Editor.md#brush-tools-tilemaps)). Example: `funke editor select Tilemap`, `funke editor exec "editor.brush stroke -3 0 2 0"`, `funke editor exec editor.undo`. `editor.pick <x> <y>` clicks the 3D Editor View at normalized coordinates (0..1 from the top left), including the GPU surface pick for meshes moved by a shader's `fn vertex` ([Custom Shaders](../Engine-Core/Custom-Shaders.md#picking-and-culling-with-fn-vertex)); `editor.pick status` tells whether the last click was decided by the surface or by bounds, and the selected entity. The Package Manager's Install and Update buttons are `package.install <name>` and `package.update <name>`; poll `package.status <name>` until `busy` is false ([Package System](../Packages/Package-System.md#cloud-registry)).

**Options for every command:** `--json` prints the editor's answer as JSON on stdout (errors too). `--timeout <s>` overrides the command's own timeout.

**Exit codes:**

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | The command failed (script errors, unknown console command, no camera, ...) |
| `2` | Usage error |
| `3` | The editor is busy (still loading, building a game, a dialog is open) or did not answer in time |
| `4` | No editor reachable |

## The game surface

Input positions and screenshots refer to the game's **surface**, the screen the game believes it runs on:

- **Normally** that is the Game View image, at the aspect chosen in its toolbar.
- **`play --size 1080x2400`** (or `surface 1080x2400`) fixes it. The game is laid out for exactly that resolution, and the Game View shows it letterboxed. Test phone layouts this way. The fixed size lasts until Play mode stops.
- **While the Game View tab is hidden**, the game keeps the size of the Game View panel. This surface sits far outside the window, so your own mouse can never click into the game by accident.

A screenshot with another size than the surface lays the UI out for that size just for the picture. To tap what a screenshot shows, take it at the surface size: that is the default.

## Input scripts

`input` uses the same JSON as the runtime's `--input-script` ([Test Builds and Debug Tools](Testing.md#input-scripts)), with these differences:

- The clock starts when the command arrives and only runs while the game plays. The editor's Pause button holds it.
- Sent to a paused game (after `pause` or `step`), `input`, `tap`, `click`, `drag` and `key` resume it at the next frame boundary, run, and pause it again in their last frame.
- `quit` leaves Play mode.
- `screenshot` steps render offscreen at the surface size.
- The answer lists every `command` step's output and every screenshot.

Input reaches only the game: `Input`, the C# input events and the UI (buttons, sliders, scroll views). The editor's own shortcuts never see it, and the Game View does not need focus. A touch's first finger also moves and clicks the mouse, like on a phone, so UI that listens to the mouse works with `tap` and `drag`.

## Typical loop for an agent

```powershell
funke editor play --size 1080x2400 --seconds 1
funke editor screenshot before.png
funke editor tap 540 1800 --px
funke editor wait --seconds 0.5
funke editor screenshot after.png
funke editor logs --level warning --since 0
# edit a script, then:
funke editor recompile          # errors and warnings (FNK analyzer) are printed, exit code 1 on failure
funke editor play --size 1080x2400
```

## How it works and how it is protected

- Each editor listens on a **named pipe** (Windows) or a **Unix socket** (Linux, macOS). The pipe accepts only the user who started the editor and refuses remote clients.
- Every request carries a random token. The editor writes the token to a discovery file only your account can read: `%LOCALAPPDATA%\Funke\EditorBridge\<pid>.json` on Windows, the Funke data folder on Linux and macOS. The file is removed when the editor closes. Files of crashed editors are cleaned up by the next `funke editor` call.
- One client at a time. Commands run on the editor's main thread at a safe point of the frame. A command the editor cannot take in time is answered with "busy" or "timeout" (exit code 3). A client that is cancelled (Ctrl+C) frees the editor at once.
- While a command runs, a minimized editor keeps updating at about 60 frames per second. Afterwards it sleeps again.
- `FUNKE_EDITOR_BRIDGE=0` in the editor's environment turns the bridge off.

## Limits

- Wheel, UTF-8 text and virtual gamepad steps are supported through `input`; see [Testing](Testing.md#wheel-text-and-gamepad-input). Text events do not simulate OS IME composition.
- Your own mouse moving over a visible Game View during a test also moves the game's pointer.
- Screenshots show the game only, without the Game View's stats and log overlays.
- The editor must be a build that includes the bridge (2026.1.0-beta.1 or later). After updating, restart the editor.


## Dry-run revisions and failed rollback recovery

Dry-run validates the current scene and component schema without invoking
mutating setters or adding history. Responses include `validatedRevision` and
`validatedSchema` (the native registry generation). The bridge still requires its
existing `expectedRevision` string and `expectedSchemaRevision` token. Native
callers may additionally pass `expectedSchema` as a registry generation. Scene or
registry changes between preflight and commit return `revision_conflict` before
applying the planned edits. This cannot predict arbitrary user-code failures or
external changes after validation.

`apply_failed` means supported restoration completed. `rollback_failed` retains
the restoration command and both failure causes in a recovery state. Further
batches and undo/redo, including linked history from another scene, are blocked.
Clearing ordinary history does not dismiss this state. Read/query access remains
available; this is not a lock on all manual editor actions.

To retry restoration, submit a fresh bridge request with current scene/schema
tokens and exactly one operation:

```json
{"operations":[{"op":"history.recover"}]}
```

`dryRun: true` reports `recoveryRequired` without restoring. A failed retry returns
`recovery_failed` and retains recovery state. A successful retry restores the
saved state, discards obsolete undo/redo history and permits subsequent batches.
If no recoverable command exists, reload the scene from disk or a recovery
checkpoint; do not treat the partly modified scene as a successful rollback.
Fault-injection regressions cover setter failure, deserialize failure, blocked
follow-up edits, failed retries and explicit successful recovery.
