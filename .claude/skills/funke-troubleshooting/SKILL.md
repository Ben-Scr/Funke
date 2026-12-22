---
name: funke-troubleshooting
description: "Symptom-to-cause catalogue for Funke game projects: what to check when something is magenta, invisible, null, silent, not compiling, not loading, not colliding, not building or failing in the CLI, with the log messages and exit codes that identify each case. Use as the first step whenever a Funke game or tool does not behave as expected and the cause is not obvious."
---

# Troubleshooting

Work in this order. Most failures in Funke projects are silent at the point where they happen and visible in one of these four places.

1. **Compile state.** `funke editor status --json` (script build result and compiler errors) or `funke editor recompile`. A failed compile keeps the old assembly loaded, so the game runs old code.
2. **Validation.** `funke validate --project <root>` reports broken JSON, metas, GUIDs, references, modules and shaders.
3. **The log.** `funke editor logs --level warning --tail 80`, or the files in `%LOCALAPPDATA%\Funke\Logs\` (`Funke-UIEditor.log`, `Funke-Runtime.log`). Lines are `[time] [logger] [level] message`. Read warnings too.
4. **A screenshot of the running game**, opened and looked at.

Do not change code before these four say where the problem is.

## What you see

| Symptom | Likely cause | Check or fix |
|---|---|---|
| Sprite or mesh is **magenta** | texture GUID matches no asset; or a custom shader never compiled; or the material's shader has the wrong `@target` | `funke validate`; shader errors in the log start with `[Shader]` |
| Sprite is **invisible** | alpha 0, wrong `SortingLayer`/`SortingOrder`, outside the camera, entity disabled, scale 0 | `funke editor inspect` the entity; check the camera's `Frustum` |
| An entity named `Missing Prefab (…)` appears | the prefab GUID in the scene matches no `.prefab` | fix the GUID or restore the prefab and its `.meta` |
| Everything is black | no camera in the scene, or no light in a 3D scene | add `Camera2D`/`Camera3D`; a `DirectionalLight` for 3D |
| UI does not show | UI entity has a world transform instead of `RectTransform2D`; wrong anchors; parent disabled | inspect the `RectTransform` |
| Text is missing or boxes | font not assigned, or the font lacks the glyphs | `Assets/Font-Fallbacks.md` |
| Pixel art is blurry | `Bilinear` filter on native-size art, or fractional scaling | texture `.meta` filter, `pixelsPerUnit`, camera size |
| Flicker between two surfaces | coplanar faces or a near clip plane that is too small | separate the surfaces; raise `Camera3D.NearClip` |
| Dotted seams with MSAA | atlas tile picked with `floor(uv)` at triangle edges | keep UVs inside the tile |

## Scripts

| Symptom | Likely cause |
|---|---|
| Changes to a script have no effect | compile error; the old assembly is still loaded |
| Callback never runs | misspelled name without `override` (the build warns `FNK1001`); entity disabled; `SceneSystem` not in the scene's `systems`; `GlobalSystem` not in `project.json` `globalSystems` |
| Script does nothing after start | it threw in `OnAwake` or `OnStart`; the exception is in the log |
| Compiler says a type or member does not exist | the name was guessed from another engine: `funke api search <word>` shows what exists |
| Public field is null | not assigned; unsupported field type (`Font`, interface; the build warns `FNK5001`); field or class renamed after saving; referenced entity deleted |
| `GetComponent<Rigidbody2D>()` returns null | physics module not installed (`funke package add Funke.Physics2D`) |
| `Transform2D` is null | 3D entity, UI entity, or no transform |
| Works on first Play, breaks on the second | static fields or static event handlers left over from the last session |
| Handler throws after a scene change | still subscribed to a static or UI event from a destroyed script |
| Camera or follower jitters | reads its target in its own `OnUpdate`; no update order exists, follow from an event |
| Movement speed depends on frame rate | missing `Time.DeltaTime`, or physics in `OnUpdate` instead of `OnFixedUpdate` |
| Jump or shot sometimes ignored | `GetKeyDown` read in `OnFixedUpdate`; latch it in `OnUpdate` |
| Rotation is wildly wrong | degrees and radians mixed (`funke-script-entities` has the table) |
| Script reload is refused after an engine rebuild | the project's ScriptCore copy is stale: `funke package refresh` |
| `[DevConsole] Command '…' is defined twice` | two `[DevCommand]` methods with the same name; the first wins |
| Native script change not picked up | native build failed (old library kept), or ABI mismatch after an engine update: rebuild the project's native scripts |
| Crash in a native script | a cached component pointer used after a structural change; use `ComponentRef<T>` |

## Physics

| Symptom | Likely cause |
|---|---|
| Bodies do not move at all | physics module missing; `BodyType` is `Static`; `TimeScale` is 0 |
| `OnCollisionEnter2D` never fires | neither collider has contact events on (`ContactEvents = true` in C#, `registerContacts: true` in JSON; the log then has a `[Physics2D]` warning naming the script); or collider `layer` is 0 |
| Trigger never fires | collider is not a sensor (`IsSensor`); callbacks are `OnTrigger…`, not `OnCollision…` |
| Fast object passes through walls | enable `IsBullet` (2D) or `ContinuousCollision` (3D), or cast along the path |
| Raycast hits nothing | wrong layer mask; direction zero; origin inside the collider; 3D rays begin at the near plane when built from the screen |
| Dynamic body jitters or fights | a script writes its transform every frame; drive it by velocity or force |

## Files and scenes

| Symptom | Likely cause |
|---|---|
| Whole scene fails to load | one bad entity (duplicate `uuid`, wrong type) or a non-string value in `systems` fields rejects the file |
| Reference lost after generating files | GUID changed: the `.meta` was written after the asset while an editor was open, or the generator re-rolled it |
| Script fields vanish after the editor saved | the assembly did not know the class or field when the scene was saved; compile first |
| Scene not found in a build | not listed in `buildScenes`, or loaded by a name computed at runtime |
| Two scenes with the same file name | ambiguous: load error |
| Edits to a file are overwritten | the editor had the scene open with unsaved changes and saved over it |

## Shaders and materials

| Symptom | Likely cause |
|---|---|
| `[Shader] <file>(line): error: …` then `keeping the last version that compiled` | WGSL error; the previous version keeps drawing until fixed |
| Template error mentioning `fn surface` | wrong signature, or `@group`/`vs_main` declared in the shader |
| Property has no effect | not declared with `// @property`, or the material stores the wrong JSON type |
| All objects change together | they share one `.material` |
| Mesh with vertex animation disappears at screen edges | `@displacement` missing or too small |

## Command line

| Result | Meaning |
|---|---|
| `funke …` exit 2 | usage error; unknown options are never ignored, read `funke help <command>` |
| `funke editor …` exit 3 | editor busy (loading, building, dialog open) or timed out; wait and retry |
| `funke editor …` exit 4 | no editor reachable; start one or use `funke run` / `funke test` |
| `apply` fails with `revision_conflict` | the scene changed since the tokens were read; query again, new `requestId` |
| `apply` fails with `schema_changed` | scripts were recompiled; query the schema again |
| `apply` fails with `unsupported_operation` | the batch touches something undo cannot restore (a package component without a restore contract, a live native script) |
| `funke test` fails without a failed assertion | a new script exception or a failed compile; strict script errors are on by default |
| Runtime flag ignored | passed to the runtime exe with a space instead of `--flag=value` |
| `funke build` fails | read `stage` in the `--json` result; run `funke validate` first |

## Builds and platforms

| Symptom | Likely cause |
|---|---|
| Works in the editor, wrong in the build | asset reached only through a runtime-built path was pruned; code inside `#if` for another configuration |
| Works on desktop, fails on a phone or the web | culture-dependent formatting or parsing; an API that needs runtime code generation; writing outside `Application.PersistentDataPath` |
| Much slower on a phone or the web | interpreted or Mono C#; move the hot path to native C++ |
| Hitch when an effect first appears | shader compiled on first use; `Renderer3D.Prewarm` on a loading screen |

## When it is the engine

Crash dumps are in `%LOCALAPPDATA%\Funke\CrashDumps\`. For a crash, an assertion or behaviour that contradicts the documentation, use `ai-debug-logs` and `funke-debug`, and report the engine defect instead of working around it silently.

Related: `funke-script-debugging`, `funke-cli-testing`, `funke-authoring-files`, `Github-Docs/Documentation/Known-Limitations.md`.
