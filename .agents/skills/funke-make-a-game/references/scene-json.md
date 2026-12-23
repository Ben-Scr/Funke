# Scene & Prefab JSON — authoring reference

Ground truth: `Funke-Engine/src/Serialization/SceneSerializer.cpp` (writer), `SceneSerializerDeserialize.cpp` (reader), `SceneSerializerShared.hpp`, `Funke-Engine/src/Scene/BuiltInComponentRegistration*.cpp`. If this file and the code disagree, the code wins — and fix this file. The exact keys and types of every built-in component: `funke schema scene` (generated from the engine); `funke validate` warns about keys the engine never reads.

## Format detection & the Editor

For a loaded editor scene, prefer `funke editor scenes/entities/inspect/schema` and typed `editor apply --file batch.json --json`. Query current session/instance/revision/schema tokens, validate with `dryRun`, apply with a new request ID, then explicitly `save-scene`. Batches support entity hierarchy, built-in components, managed script attachments and typed properties/references with one undo step; unsupported restoration paths fail before application. See `Github-Docs/Documentation/Editor/Editor-Bridge.md` for the contract. This avoids overwriting unsaved in-memory edits with a separately authored file. Scene JSON below remains the storage format and an offline authoring path.

- The loader sniffs magic bytes: files starting with `FNKSCNB\x1A` are binary, **everything else is parsed as JSON**, regardless of project settings. A hand-written JSON scene loads in a Binary project.
- But the **Editor re-saves** scenes/prefabs in the project's `assetSerializationFormat`. New projects are `Json`; a `project.json` without the key (older projects) means `Binary` — run `funke convert --format json` so your files stay JSON.
- A save regenerates the file from live state: unknown keys are dropped, and `ScriptFields` for classes/fields the compiled assembly doesn't know are dropped. → Compile scripts before the user opens/saves the scene.
- The JSON parser is **strict**: no comments, no trailing commas, nothing after the root. UTF-8 (BOM tolerated). Duplicate keys: last wins (warning).
- If the Editor has the scene open while you edit the file, the Editor's in-memory copy wins on its next save. Edit with the Editor closed, or tell the user to reload.

## Scene file

```json
{
  "version": 1,
  "name": "Level1",
  "systems": [ "WaveSpawner", { "className": "Other", "enabled": false, "fields": { "Speed": "2.5" } } ],
  "entities": []
}
```

| Key | Rule |
|---|---|
| `entities` | **required**, array |
| `version` | optional; integer 0..1. `2+` is rejected |
| `name` | optional; defaults to file stem. Keep equal to the file name |
| `sceneId` | optional; omit |
| `systems` | optional; `SceneSystem` class names (string) or `{className, enabled, fields}` — `fields` values **must be strings** or the whole scene fails to load |

**A broken file can still half-load.** A missing prefab becomes a "Missing Prefab (…)" placeholder and an invalid `Origin` a warning, so a scene that "loads" can still be wrong: always read the log or run `funke validate`. Structural errors still reject the file: any bad entity (duplicate `uuid`, entity not an object, bad `systems` entry) rejects the entire file.

Scenes are found **by file name** anywhere under `Assets/` (case-insensitive). Two files with the same basename = ambiguous = load error. Scene names may not contain `/ \ : < > " | ? *`, `..` or start with `.`.

## Entity

```json
{
  "name": "Player",
  "uuid": "4821903311200457213",
  "parentUuid": "1730062311204411821",
  "childIndex": 0,
  "Transform2D": { "posX": 0, "posY": -4, "rotation": 0, "scaleX": 2, "scaleY": 0.4 },
  "SpriteRenderer": {},
  "Scripts": [ { "className": "PaddleMovement", "type": "Managed" } ],
  "ScriptFields": { "PaddleMovement": [ { "name": "Speed", "type": "float", "value": "9" } ] }
}
```

| Key | Rule |
|---|---|
| `uuid` | **Always set.** Non-zero uint64 as a **decimal string**, unique within the file. It's the stable identity that `ScriptFields` entity refs, `parentUuid`, UI `targetGraphic`/`onClick` etc. point at. Without it a random id is generated every load and nothing can reference the entity. Generate with `funke_game_tool.py guid`. |
| `name` | String. Omit → no name. Give every entity a clear name. |
| `parentUuid` | Parent's uuid; the loader accepts decimal strings or numeric uint64 values. Prefer strings to preserve precision across tools. Unresolved or malformed parent → root. |
| `childIndex` | Order among siblings (scenes only). |
| `disabled` | `true` = inactive. There is no `active`/`enabled` key. |
| `static`, `deadly` | Optional boolean tags. |
| `ComponentOrder` | Optional `{ "order": ["Camera3D", "script:Player", ...] }`: the Inspector order the Editor writes when components are reordered by hand (serialized names, `script:<Class>` for scripts, `managed:<Class>` for C# components). Editor-only, safe to omit. |
| `Origin` | Omit or use `"Scene"` for normal entities; `"Prefab"` for prefab instances (below). Unsupported values log a warning and load as scene content. |
| Don't write | `SceneGUID`, `RuntimeID`, `SourceEntityId`, `sourceUuid` (identity plumbing the Editor writes) |

- **No `Transform2D` key → the entity has no 2D world transform.** World entities need at least `"Transform2D": {}`. Screen-space UI uses `RectTransform2D` alone; a world-space canvas root deliberately combines it with `Transform2D` or `Transform3D`. Keep world transforms off ordinary UI children. See `Github-Docs/Documentation/Engine-Core/World-Space-UI.md`.
- Entities can appear in any order (parents may come after children).
- There are no string tags or named layers. Physics uses collider `layer`/`collisionMask` bitmasks; rendering uses `sortLayer` (0–255) / `sortOrder` (int16).
- Transform values are **local to the parent**. `rotation` is **radians** in JSON (the C# `Transform2D.Rotation` property and the Inspector show degrees).

### Value conventions
- Keys are case-sensitive. Enums are integers. Booleans must be `true`/`false` (`1` is rejected → default).
- Vectors are usually flat keys (`posX`/`posY`); a few are `{x,y}` objects (noted below).
- Colors: flat `r,g,b,a` on Sprite/Text/Camera; `{r,g,b,a}` objects on UI widgets and PostProcessing.
- **Author 64-bit ids/GUIDs as strings** everywhere to preserve precision. `uuid` and `parentUuid` accept numeric uint64 values too; `fontAsset`, UI entity refs, UI sprite GUIDs and all `ScriptFields` values use strings.
- Missing keys keep the component default (listed in [scene-json-components.md](scene-json-components.md)).

## Built-in components

Every built-in component's JSON keys and defaults are in **[scene-json-components.md](scene-json-components.md)** (world and rendering, 3D, Physics 3D, Physics 2D, Audio, Animation, UI with `onClick` bindings). Read the sections the scene uses. `funke schema scene` prints the same keys from the engine.

## Scripts on entities

```json
"Scripts": [ { "className": "BrickHealth", "type": "Managed" } ],
"ScriptFields": {
  "BrickHealth": [
    { "name": "Hits",        "type": "int",    "value": "2" },
    { "name": "BreakSound",  "type": "audio",  "value": "<audio GUID>" },
    { "name": "DebrisPrefab","type": "entity", "value": "prefab:<prefab GUID>" }
  ]
}
```
- `className` = C# class name (global namespace) or full name `"MyGame.BrickHealth"`. An unresolvable class is **skipped without any log** — log a marker in `OnStart` to prove it runs.
- `ScriptFields` entries only apply to classes listed in `Scripts` (or `ManagedComponents` for managed data `Component` classes).
- `name` = exact C# public member name. Nested plain struct/class members: `"Stats.MaxHp"`.
- `value` is **always a string**. `type` is informational except for entity refs (needed for remapping inside prefabs) — always write it.

| C# field type | `type` | `value` |
|---|---|---|
| `float`, `double`, `int`, `long`, … | `float`, `int`, … | `"5"`, `"0.25"` (invariant culture) |
| `bool` | `bool` | `"true"` / `"false"` |
| `string` | `string` | raw text |
| `Color` | `color` | `"r,g,b,a"` |
| `Vector2/3/4`, `Vector2Int`… | `vector2`, … | `"x,y"`, `"x,y,z"` |
| enum / `[Flags]` enum | `enum` / `flagenum` | underlying integer `"2"` |
| `Entity` (scene entity) | `entity` | target `uuid`, `"0"` = none |
| `Entity` holding a prefab | `entity` | `"prefab:<prefab GUID>"` → use with `Instantiate(field)` |
| a `Component` / `EntityScript` subclass, or built-in wrapper (`Rigidbody2D`, `TextRenderer`…) | `component:<Name>` | `"<entityUuid>:<Name>"` — `<Name>` = the C# type name (`TextRenderer`, `Rigidbody2D`, `BrickHealth`) or, for built-ins, the display name the Editor writes (`"Text Renderer"`, `"Rigidbody 2D"`; map in `Funke-ScriptCore/Source/Funke/Scene/Entity.cs`). Both resolve. The Editor writes C# scripts and managed components as `type:<Namespace.Class>` (`"<uuid>:type:PlayerController"`). On scene load every script exists before fields are applied, so script refs are set in `OnAwake` (engines before 2026-12-12 left them null when the target entity came later). |
| `Texture` | `texture` | texture GUID |
| `Audio` | `audio` | audio GUID |
| `Scene` | `scene` | scene GUID (from its .meta) |
| `DataAsset` subclass | `dataasset:<Type>` | `.dataasset` GUID |
| `List<T>` / `T[]` | `list` (+ `"itemType"`: the element's type, e.g. `int`, `entity`, `component:Image`) | each element prefixed by `\n`: `"\n1\n2\n3"`; empty `""` |

`Font` is **not** a supported field type — set `fontAsset` on the `TextRenderer` instead.

## Prefab file

```json
{
  "version": 1,
  "type": "Prefab",
  "Entities": [
    { "uuid": "1001", "name": "Enemy",
      "Transform2D": { "scaleX": 0.8, "scaleY": 0.8 },
      "SpriteRenderer": { "r": 1, "g": 0.3, "b": 0.3, "a": 1, "textureAsset": "12278967664992971869" },
      "Rigidbody2D": { "bodyType": 1 },
      "CircleCollider2D": { "radius": 0.5, "layer": 1 },
      "Scripts": [ { "className": "EnemyChase", "type": "Managed" }, { "className": "EnemyHealth", "type": "Managed" } ],
      "ScriptFields": {
        "EnemyHealth": [ { "name": "HealthBar", "type": "entity", "value": "1002" } ] } },
    { "uuid": "1002", "parentUuid": "1001", "name": "HealthBar",
      "Transform2D": { "posY": 0.8, "scaleX": 1, "scaleY": 0.1 },
      "SpriteRenderer": { "r": 0.2, "g": 1, "b": 0.2, "a": 1, "textureAsset": "12290035569547768290", "sortOrder": 1 } }
  ]
}
```
- **First entity is the root.** All `uuid`s unique and non-zero within the file; every `parentUuid` must point inside the file (string or number OK here). Child order = array order.
- Template uuids are local to the prefab; small numbers (`"1001"`) are fine. Entity refs between entities of the same prefab **must** carry `"type": "entity"` so they get remapped per instance. Component refs (`"1002:Sprite Renderer"`, `"type": "component:SpriteRenderer"`) between them are remapped too.
- **Lists** of such refs are remapped per instance when the field says what its elements are: `{ "name": "Slots", "type": "list", "itemType": "entity", "value": "\n1002\n1003" }`, `{ "name": "Icons", "type": "list", "itemType": "component:Image", "value": "\n1002:Image\n1003:Image" }`. Without `itemType` only `"<id>:<Component>"` elements are recognized; bare ids then stay as written (a `List<int>` holding `1002` must not move). Inline-object lists remap the members whose `itemFields` entry has type `entity` / `component:…` (the editor writes `itemFields`). Covered by `SceneSerializerPrefabRefTests.cpp`.
- `type`/`version` are ignored on read; the prefab's GUID comes from `Enemy.prefab.meta` — create it with `funke_game_tool.py meta`.
- Variant: `{ "PrefabRef": "<base GUID or Assets-relative path>", "Overrides": {...}, "EntityOverrides": {...} }` with no `Entities`.
- **Nested prefabs:** an entry of `Entities` may be an instance of another prefab, written like a scene instance (next section) plus `parentUuid`: `{ "uuid": "2002", "parentUuid": "1001", "name": "Flame", "Origin": "Prefab", "PrefabGUID": "<Spark GUID>", "Overrides": { "Transform2D.posY": 0.5 } }`. It expands into the other prefab's entities when the outer prefab loads. Give the entry only instance keys (`uuid`, `parentUuid`, `name`, `childIndex`, `disabled`, `static`, `deadly`, `Origin`, `PrefabGUID`, `Overrides`, `EntityOverrides`); an entry with component data loads as a plain entity. Refs from this prefab to the nested root use the entry's `uuid`. A prefab that contains itself, directly or through others, loads that instance as an empty placeholder and logs the cycle.

## Prefab instance in a scene

```json
{ "Origin": "Prefab", "PrefabGUID": "<Enemy.prefab GUID>", "uuid": "<new unique id>", "name": "Enemy A",
  "Overrides": { "Transform2D.posX": 3.0, "Transform2D.posY": 2.0, "EnemyChase.Speed": "2.5" },
  "EntityOverrides": { "1002": { "SpriteRenderer.g": 0.5 } } }
```
- Only the instance root is stored; children come from the prefab. Current loaders derive their persistent ids from the instance root id and the template child id, so references to instance children can survive reloads. Let the engine author these derived ids instead of copying template ids into scene references.
- `Overrides` = dot-path → value on the root. `Class.Field` hits a script field only if the prefab entity already has a `ScriptFields` array for that class → in the prefab, write every tunable field once (even with its default).
- `"disabled": true` on the entry starts the instance disabled (`static` and `deadly` work the same way); the same key in `Overrides` wins. Older engine versions ignored these flags outside `Overrides` in scenes and loaded a nested instance that had one as an empty entity.
- `EntityOverrides` keyed by the child's **template** uuid.
- `parentUuid` works on instances too. An unresolved prefab asset becomes a `Missing Prefab` placeholder preserving the instance JSON (identity, parent and overrides); read the warning and repair the asset reference. Missing/zero prefab identity still fails the instance load.

## Minimal complete scene

```json
{
  "version": 1,
  "name": "Level1",
  "systems": [],
  "entities": [
    { "name": "Main Camera", "uuid": "6150917316310524417",
      "Transform2D": {},
      "Camera2D": { "orthoSize": 6, "clearR": 0.05, "clearG": 0.05, "clearB": 0.08, "clearA": 1 } },

    { "name": "Paddle", "uuid": "2871193844205571310",
      "Transform2D": { "posY": -5, "scaleX": 2.5, "scaleY": 0.35 },
      "SpriteRenderer": { "textureAsset": "12290035569547768290", "r": 0.3, "g": 0.7, "b": 1, "a": 1 },
      "Rigidbody2D": { "bodyType": 1 },
      "BoxCollider2D": { "localSizeX": 1, "localSizeY": 1, "layer": 1 },
      "Scripts": [ { "className": "PaddleMovement", "type": "Managed" } ],
      "ScriptFields": { "PaddleMovement": [ { "name": "Speed", "type": "float", "value": "10" } ] } },

    { "Origin": "Prefab", "PrefabGUID": "<Ball.prefab GUID>", "uuid": "3307512006472210077",
      "Overrides": { "Transform2D.posY": -4.2 } },

    { "name": "HUD", "uuid": "8030255960164012255",
      "RectTransform2D": { "anchorMinX": 0.5, "anchorMinY": 0.5, "anchorMaxX": 0.5, "anchorMaxY": 0.5, "sizeX": 1920, "sizeY": 1080 } },
    { "name": "ScoreLabel", "uuid": "5521880240751199862", "parentUuid": "8030255960164012255",
      "RectTransform2D": { "anchorMinX": 0, "anchorMinY": 1, "anchorMaxX": 0, "anchorMaxY": 1, "pivotX": 0, "pivotY": 1, "posX": 40, "posY": -40, "sizeX": 400, "sizeY": 60 },
      "TextRenderer": { "text": "Score: 0", "fontSize": 40, "alignment": 0 },
      "Scripts": [ { "className": "ScoreLabel", "type": "Managed" } ],
      "ScriptFields": { "ScoreLabel": [ { "name": "Label", "type": "component:Text Renderer", "value": "5521880240751199862:Text Renderer" } ] } }
  ]
}
```

## Checklist before you finish a file
- [ ] Valid strict JSON; `entities` array present.
- [ ] Every entity has a unique decimal-string `uuid`; all `parentUuid`s are strings and exist.
- [ ] World entities have `Transform2D` or `Transform3D`, UI entities `RectTransform2D`; never mix those transforms on one entity.
- [ ] Every GUID you reference exists in a `.meta` (or is a built-in from `assets-and-meta.md`).
- [ ] Colliders have non-zero `layer`; only one renderer and one collider per entity.
- [ ] UI widgets have `RectTransform2D` + `Interactable`; the UI root uses the project reference size or `fillParent` (anchors alone do not stretch).
- [ ] Every collider whose script uses `OnCollisionEnter2D` (or its partner) has `registerContacts: true`.
- [ ] Entities that start hidden (`"disabled": true`) carry no logic — the script that enables them sits on an active entity.
- [ ] `ScriptFields` classes are listed in `Scripts`; all values are strings; entity refs have `"type": "entity"`.
- [ ] `funke validate` is clean: it flags entity/component refs whose target entity or component is missing in the file, and component refs that don't match the field's type.
- [ ] `python funke_game_tool.py validate <project>` reports no errors.
