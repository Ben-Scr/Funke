---
name: funke-cli-editor-bridge
description: "Drive an open Funke editor from the command line with funke editor: status, play and stop, taps, clicks and keys, console commands, offscreen screenshots, recompiling scripts, reading logs, inspecting scenes and entities, applying transactional scene edits, and prefab work (create prefabs and variants, edit in Prefab Mode, apply overrides). Use to test or change a project in a running editor without touching its window, and when a funke editor command fails or returns exit code 3 or 4."
---

# `funke editor`: the editor bridge

`funke editor` talks to an editor that is **already open**. It never moves, focuses or resizes a window and sends no OS mouse or keyboard input. Input goes straight into the game, and screenshots render offscreen, so the editor may sit behind other windows or be minimized.

**Only drive an editor you started yourself or one the user asked you to use.** `funke editor list` shows the running editors. Select one with `--project <dir>` or `--pid <n>`.

## Quick loop

```powershell
funke editor status --project <root> --json
```

```powershell
funke editor recompile --project <root>
```

```powershell
funke editor play --size 1920x1080 --fixed-step 60
```

```powershell
funke editor screenshot shot.png
```

```powershell
funke editor stop
```

## Commands

| Command | Does |
|---|---|
| `status` | project, open and unsaved scenes, state (`edit`, `starting`, `playing`, `paused`), script build result and compiler errors, surface size |
| `list` | running editors |
| `play [--scene <name>] [--size WxH] [--fixed-step <fps>] [--seconds <s> \| --frames <n>] [--pause]` | enters Play mode; waits for a pending compile first; `--pause` pauses in the last waited frame, for reproducible `step`s |
| `stop`, `pause`, `resume` | toolbar buttons |
| `step [--frames <n>]` | runs n frames, then pauses; `tap`/`click`/`drag`/`key`/`input` on a paused game resume it for the input and pause it again |
| `wait --seconds <s> \| --frames <n>` | game time in Play mode, real time in Edit mode |
| `exec "<line>"` | a developer console line, including the game's `[DevCommand]`s; exit code 1 if the command failed |
| `recompile` | rebuilds C# and native C++ scripts and prints compiler errors |
| `screenshot <out.png> [--size WxH]` | offscreen render of the game surface with UI and post-processing |
| `input <script.json>` | runs an input script in Play mode and returns its outputs and screenshots |
| `tap <x> <y> [--hold <s>]` | touch (also drives the mouse) |
| `click <x> <y> [--button left\|right\|middle]` | mouse click |
| `drag <x1> <y1> <x2> <y2> [--duration <s>] [--mouse]` | drag with intermediate moves |
| `key <name> [--hold <s>]` | `Space`, `A`, `Enter`, `Esc`, `Left`, `LeftShift`, `F1`, … |
| `surface <WxH>`, `surface --clear` | fixes or releases the game surface size |
| `open-scene <name> [--save \| --discard]`, `save-scene` | Edit mode only |
| `select <entity name \| id>` | selects an entity so the Inspector shows it |
| `logs [--since <n>] [--level warning] [--tail <n>] [--contains <text>]` | editor and game log lines |
| `quit [--save \| --discard]` | closes the editor (Edit mode only) |

Positions are 0..1 of the game surface from the top left, or pixels with `--px`. Every command accepts `--json` and `--timeout <s>`.

## Exit codes

| Code | Meaning | What to do |
|---|---|---|
| 0 | success | |
| 1 | the command failed (script errors, unknown console command, no camera) | read the message |
| 2 | usage error | check `funke help editor` |
| 3 | editor busy (loading, building, a dialog is open) or timed out | wait and retry; do not start a second editor |
| 4 | no editor reachable | start one, or use `funke run` or `funke test` instead |

## The game surface

Input positions and screenshots refer to the surface the game believes it runs on. `play --size 1080x2400` fixes it for that Play session, which is how phone layouts are tested. A screenshot without a size uses the current surface, so what you tap matches what you saw. A screenshot at another size lays the UI out for that size only for the picture.

Recompiling stops Play mode by default, exactly as saving a script in the editor does.

## Reading a scene

```powershell
funke editor scenes --json
```

```powershell
funke editor entities --scene-id <id> --context edit --name Player --json
```

```powershell
funke editor inspect --scene-id <id> --entity-id <id> --component Transform2D --json
```

```powershell
funke editor schema --component Transform2D --json
```

- Use the ids these commands return. Ids and 64-bit numbers are decimal **strings**; vectors and colours are arrays.
- `entities` filters with `--name` (substring), `--parent-id`, `--component`, pages with `--limit` and `--cursor`.
- `schema` gives the property names, types, ranges and enums to use with `inspect` and `apply`. They can differ from the keys in scene files.
- A C# script is the component `script:Full.Class.Name`; values read during Play are live.
- Responses carry `editorSessionId`, `sceneInstanceId`, `revision` and `schemaRevision`. They change on reload, on Play transitions, on every edit and on recompiles.

## Changing a scene

`funke editor apply --file batch.json --json` applies a validated, undoable batch in Edit mode:

```json
{
  "schemaVersion": 1,
  "requestId": "create-player-001",
  "target": { "editorSessionId": "<session>", "context": "edit", "sceneId": "<scene>", "sceneInstanceId": "<instance>" },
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

- Operations: `entity.create`, `entity.rename`, `entity.delete`, `entity.parent`, `component.add`, `component.remove`, `property.set`, `prefab.instantiate`, `prefab.revert`, `prefab.unpack`; `history.undo` or `history.redo` alone in a batch.
- Existing entities are `{"id": "…"}`; ones created earlier in the batch are `{"localId": "…"}`.
- Query fresh tokens with `scenes` right before each batch. A stale `expectedRevision` fails with `revision_conflict`; query again and resend with a **new** `requestId`.
- The whole batch is validated first and is all-or-nothing: 1 to 128 operations, one undo step.
- Use `"dryRun": true` to validate without changing anything.
- Attach scripts with `component.add` and `script:ClassName`; the class must be compiled.
- C# list and dictionary script fields are set with `property.set` too: a JSON array for a list, an array of `[key, value]` pairs for a dictionary. Take the exact value shape from `inspect` or `schema`.
- The batch format has a JSON Schema: `funke schema editor-apply`.
- Writing overrides back into a prefab file is a separate command: `funke editor prefab apply --scene-id <id> --entity-id <id>` (also `prefab-apply`). The instance root's name, position and rotation (UI: also anchors and fill) stay per instance and are not applied, so other instances keep their place; `changed: false` means nothing else differed.
- Save the scene with `funke editor save-scene`.

## Prefabs: create, Prefab Mode, variants

Prefab commands change files, so they are direct commands, not batch operations:

```powershell
funke editor prefab create --scene-id 1 --entity-id <id> [--path Assets/Prefabs/Tower.prefab]   # entity + children -> prefab, entity becomes its instance (new entityId in the answer)
funke editor prefab variant Assets/Prefabs/Tower.prefab [--path Assets/Prefabs/BigTower.prefab]
funke editor prefab open Assets/Prefabs/Tower.prefab      # Prefab Mode; answer has sceneId, sceneInstanceId, revision, rootId
funke editor prefab status                                # prefabMode, prefab, rootId, dirty, autoSave, entitiesOutsideRoot
funke editor prefab save
funke editor prefab close [--save | --discard]            # unsaved changes are refused without one of them
```

- In Prefab Mode, `scenes` lists the prefab as a scene with `"kind": "prefab"` and `rootId`. `entities`, `inspect` and `apply` use its `sceneId` to edit the prefab's contents.
- Parent everything you create under `rootId`; only the root's subtree is saved, and save refuses with `entities_outside_root` otherwise.
- Nest a prefab: in Prefab Mode, `prefab.instantiate` the other prefab and `entity.parent` it under `rootId` in the same batch. An instance of the open prefab itself fails with `prefab_cycle`.
- Auto Save Prefabs (on by default) writes Prefab Mode edits within a frame or two, and loaded instances refresh at once. Instances that were refreshed or applied get new child IDs, so query `entities` again.
- Editing a variant in Prefab Mode saves only its differences to the base.
- `funke editor screenshot` shows the game camera of the open scene, not Prefab Mode; check prefab contents with `entities`/`inspect` or the instances in the scene.

For bulk level generation, writing scene JSON with a generator is still simpler (`funke-make-a-game`). Use `apply` for precise edits to a scene that is open.

## Input scripts in the editor

`funke editor input script.json` uses the same JSON as the runtime's `--input-script` (`funke-cli-testing`). Its clock starts when the command arrives and runs only while the game plays, `quit` leaves Play mode, and the answer lists each console output and screenshot.

## Rules

- No free-form waiting: use `wait --frames` or a `[DevCommand]` state dump instead of sleeping.
- Check `status` before `play` when a compile may be running.
- Leave the editor as you found it: `stop` Play mode, and do not `quit` an editor the user started.
- Windows opened through the bridge or environment variables stay in the user's layout; say so.

Reference: `Github-Docs/Documentation/Editor/Editor-Bridge.md`, `Editor/MCP-Server.md` (`funke mcp` exposes the same commands as tools).
