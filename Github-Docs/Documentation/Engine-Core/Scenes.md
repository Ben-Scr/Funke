# Scenes

For the boundary between scene APIs and the example games' navigation, chunk streaming and terrain LOD, see [Navigation and large-world capabilities](Navigation-and-Worlds.md).

A **scene** is a container for a slice of your game — a level, a menu, a screen. It holds entities (with their components) and **systems** (code that runs over them). This page explains how scenes are defined, loaded, saved, and how they behave while the game runs.

If you just want the short version: you design a scene in the editor, it's saved as a `.scene` file, and at runtime the engine loads it, wakes up its systems, and updates it every frame.

---

## Two halves: definition and instance

Funke separates a scene into two things:

| | **Scene Definition** | **Scene (instance)** |
|---|---|---|
| What it is | A *blueprint*: the scene's name, which systems it has, and load/unload callbacks. | The *live* scene: an actual entity world you can play. |
| When it exists | Registered up front, before anything loads. | Created when the scene is loaded. |

You **register** a definition once, then the engine **instantiates** it into a live `Scene` whenever it's loaded. Registering looks like this (conceptually):

```cpp
auto& def = SceneManager::RegisterScene("Level1");
def.AddSystem<MyEnemySpawnerSystem>();
def.OnLoad([](Scene& scene) { /* set the scene up */ });
def.SetAsStartupScene();   // this is the scene the game starts on
```

In practice, when you make scenes in the editor, the runtime wires all of this up for you from your project's scene list — you don't usually write registration code by hand.

Use `OnLoadFromFile` for a `.scene` file. This makes its file read and parsing available to asynchronous loads:

```cpp
def.OnLoadFromFile("Assets/Scenes/Level1.scene");
```

Use `OnLoad` for setup that cannot fail. Other validated setup should use `OnLoadChecked` and return whether the scene is usable:

```cpp
def.OnLoadChecked([](Scene& scene) {
    return LoadLevelData(scene);
});
```

Returning `false` rejects the staged scene with `SceneLoadStatus::LoadCallbackFailed`.

---

## Systems

A **system** is a piece of C++ code that lives in a scene and runs over its entities. Systems derive from `SceneSystem` and override the lifecycle hooks they need:

| Hook | When it runs |
|------|-------------|
| `Awake(scene)` | Once, when the scene is created — before `Start`. |
| `Start(scene)` | Once, right after every system's `Awake`. |
| `Update(scene)` | Every frame. |
| `FixedUpdate(scene)` | Every fixed step (physics-rate, independent of frame rate). |
| `OnPreRender(scene)` | Once per frame after `Update`, just before rendering. |
| `OnEnable` / `OnDisable` | When the system is turned on/off. |
| `OnDestroy(scene)` | When the scene unloads. |

Systems are **owned by the scene** — each scene has its own set, created when it loads and destroyed when it unloads. They can be enabled or disabled at runtime.

> Systems are the C++ way to run scene logic. The C# equivalent is a **SceneSystem** — see [Scripting](../Scripting/Scripting.md). They share the same `Awake`/`Start`/`Update` rhythm.

---

## The scene lifecycle

When a scene loads, things happen in a fixed order:

```
Load scene
 ├─ Instantiate     create systems + an empty entity world
 ├─ OnLoad callback / deserialize the .scene file (recreate entities)
 ├─ ScenePreStartEvent
 ├─ Awake   all systems      ← systems wake up
 ├─ Start   all systems      ← then start
 ├─ (scene is now "loaded")
 └─ ScenePostStartEvent

Every frame while loaded
 ├─ FixedUpdate systems (zero or more times)
 ├─ Update systems
 └─ OnPreRender systems

Unload scene
 ├─ ScenePreStopEvent
 ├─ OnUnload callback
 ├─ OnDestroy systems   (in reverse awaken order)
 ├─ clear entities, clean up physics
 └─ ScenePostStopEvent
```

The **scene events** (`ScenePreStartEvent`, `ScenePostStartEvent`, `ScenePreStopEvent`, `ScenePostStopEvent`) let other code react to scenes coming and going — for example, a global manager that needs to know when a new level is ready.

---

## Loading and switching scenes

The **Scene Manager** controls which scenes are loaded. There is at most **one active scene**, and there may be **several loaded at once** (for example, a persistent UI scene over a level). Before loading a scene or after unloading all scenes, there is no active scene.

| Action | Effect |
|--------|--------|
| `LoadScene("X")` | Starts `X`, makes it active, then releases other non-persistent scenes. Failure preserves the previous set. |
| `LoadSceneAdditive("X")` | Loads `X` **without** unloading the others (becomes active only if nothing else is). |
| `SetActiveScene("X")` | Makes an already-loaded scene the active one. |
| `UnloadScene("X")` | Unloads a single scene. |
| `ReloadScene("X")` | Saves the scene's current state, reloads it, and restores that state. |

**From a fixed step:** C# and Bolt scripts may call these from `OnFixedUpdate` and from collision and trigger callbacks. A single load, `UnloadScene` and `ReloadScene` then run at the end of that fixed step, after physics and the remaining callbacks, so the entities of the current scene stay valid until then and `GetActiveScene` still returns it. Asking for the same scene several times in one step loads it once. An additive load runs at once, unless one of the others is already waiting. C++ callers of `SceneManager` still load immediately.

### What loaded scenes share

Scenes loaded side by side form one 3D world:

- **Physics:** bodies, triggers, characters and joints of all loaded scenes are in one 3D simulation. A player in one scene stands on the floor of another, contacts report both entities, and `Physics3D` queries from any scene hit the colliders of all of them. Gravity belongs to that simulation, so setting it affects every loaded scene. A joint still connects two entities of the same scene.
- **Lights and shadows:** a sun or lamp in one scene lights the meshes of all scenes, and shadows fall across scene borders. With several directional lights, the camera's scene is asked first for the main one.
- **Drawing:** 3D meshes and particles are drawn as if they were in one scene, whatever the load order: first the opaque meshes of all scenes, then their transparent meshes sorted together by distance, then their particles. Smoke in the main scene stays visible in front of a floor from an additive one. Ambient occlusion, screen-space reflections and other effects see the geometry of all scenes.
- **Reflection probes and light probe volumes** light the meshes of all scenes, but what they capture is only their own scene. A [planar reflection](3D.md) shows its own scene and is read by that scene's surfaces only.
- **Unloading:** a scene takes its bodies, lights and shadow casters with it. Bodies that touched something in it get an exit event and wake up.

Place additive scenes where they belong in the world. Two levels at the same coordinates collide with each other; before this change they only overlapped visually. Detached scenes (previews, prefab editing) stay isolated. 2D physics has always used one common world.

A scene definition can be marked **persistent**, meaning it survives `LoadScene` calls that would otherwise unload it — useful for managers or HUDs you want to keep across level changes.

Raw C++ callers that need failure details should use `TryLoadScene`, `TryLoadSceneAdditive`, or `TryReloadScene`:

```cpp
const SceneLoadResult result = SceneManager::TryLoadScene("Level2");
if (!result) {
    FNK_CORE_ERROR("Scene load failed: {}", result.Message);
}
```

`Succeeded()` is true for `Success` and `AlreadyLoaded`. Failure statuses are `ReentrantLoad`, `NotInitialized`, `NotRegistered`, `NotLoaded`, `InstantiationFailed`, `LoadCallbackFailed`, `SetupFailed`, `BeforeStartFailed`, `AwakeFailed`, `StartFailed`, `CommitFailed`, `AfterStartFailed`, `SnapshotFailed`, `WrongThread`, and `Cancelled`. `Message` carries the error context, while `LoadedScene` is expired when no usable scene was produced. A failed `TryReloadScene` can return the preserved original scene there, so always check the result before treating it as reload success. The legacy `LoadScene`, `LoadSceneAdditive`, and `ReloadScene` methods remain available and return an expired pointer on failure.

Raw C++ `SceneManager` APIs are main-thread-only. Off the main thread, the structured load methods return `WrongThread`; legacy loads and queries return empty, null, false, or zero results; and unload-style void methods do nothing. Registration and mutable-reference APIs throw a catchable `FunkeException` instead of asserting or touching live scene state. Marshal scene work back to the application thread before retrying it.

A non-additive load stages and validates its replacement through load callbacks and system startup before unloading the current non-persistent scenes. If any staged phase fails, the previous loaded scene set and active scene are preserved.

`TryReloadScene` replaces the scene atomically but keeps the same logical scene identity, so it does not emit scene loaded/unloaded events for the internal instance swap.

From a C# script you typically switch scenes through the scripting `SceneManager` API; see [Scripting](../Scripting/Scripting.md).

### Asynchronous loading

`SceneManager.LoadSceneAsync` returns a `Task<Scene?>`. Start it from the engine thread and `await` it so the application can keep updating and rendering while the scene file is prepared:

```csharp
Scene? level = await SceneManager.LoadSceneAsync("Level2", LoadSceneMode.Single);
if (level == null)
    Log.Error("Level2 could not be loaded.");
```

The name and asset GUID overloads both support `Single` and `Additive`. A successful task completes after activation; a load failure returns `null` and preserves the previous scenes. `Single` restarts an already loaded scene from its authored data, as the synchronous API does. Do not block the engine thread with `.Wait()` or `.Result`: activation needs a later frame.

For cancellation, pass a `CancellationToken` as the third argument:

```csharp
try
{
    Scene? level = await SceneManager.LoadSceneAsync(
        "Level2", LoadSceneMode.Single, cancellationToken);
}
catch (OperationCanceledException)
{
    // The existing scenes remain loaded.
}
```

Cancellation is cooperative until activation starts. An in-flight file read or parse is allowed to finish before the operation completes as canceled; cancellation does not interrupt system startup or roll back a successful activation.

The worker reads and parses JSON or binary scene files and referenced prefabs. Supported GUID references to textures, audio, fonts (32px bake) and meshes use the asynchronous asset loader for CPU preparation. Asset publication, including texture uploads, stays on the engine thread with a default limit of one publication step and a cooperative 2ms budget per frame. Large textures transfer in bounded row chunks before becoming visible. Prepared assets remain retained until activation or cancellation.

Entity construction runs in an unpublished, suspended scene across frames: by default at most 128 entity/parent-link work units or 2ms per batch, including expanded prefab entities. The current scenes keep updating and rendering. Activation initializes runtime component state, raises scene events and starts systems before committing the replacement. Prefab preparation/fixups, a single entity loader, custom callbacks, hierarchy finalization, runtime setup, individual upload calls, mip generation and old-scene teardown remain indivisible and can exceed the budget. See [loading stages, progress and capture](Cooperative-Loading.md). Assets created dynamically by callbacks, legacy path references, material dependencies and font sizes other than the prepared size may still load on demand. This is cooperative loading, not a hard frame-time guarantee. File preparation requires thread support; current threadless Web builds report a load failure.

Pass `IProgress<SceneLoadProgress>` to drive a loading bar and phase label. `Progress` is a phase-weighted fraction from 0 to 1, not a time estimate:

```csharp
var progress = new Progress<SceneLoadProgress>(state =>
{
    loadingBar.Value = state.Progress;
    loadingLabel.Text = state.Phase.ToString();
});
Scene? level = await SceneManager.LoadSceneAsync(
    "Level2", LoadSceneMode.Single, cancellationToken, progress);
```

To prepare the next level while the player remains in the current one:

```csharp
using PreloadedScene? prepared = await SceneManager.PreloadSceneAsync(
    "Level2", cancellationToken, progress);
if (prepared != null)
    await prepared.ActivateAsync(LoadSceneMode.Single, cancellationToken, progress);
```

Keep the `PreloadedScene` until the game decides to switch. Preloading does not create entities, instantiate systems, invoke scene callbacks or change the loaded scene set. A ready preload does not block other requests. Activate it once, or dispose it on the engine thread to release its prepared content. Activation reuses the parsed scene snapshot; it does not re-read a subsequently edited scene file. The activation progress starts a new operation phase at 0.5. Cancellation during entity construction discards the unpublished scene. Script reload and play-mode exit cancel both pending loads and retained preloads.

Native callers register file stages explicitly and receive a completion callback on the main thread:

```cpp
SceneManager::RegisterScene("Level2")
    .OnLoadFromFile("Assets/Scenes/Level2.scene");

const uint64_t operation = SceneManager::LoadSceneAsync("Level2", false,
    [](uint64_t, const SceneLoadResult& result) {
        if (!result) FNK_CORE_ERROR("Scene load failed: {}", result.Message);
    });
```

`CancelSceneLoad(operation)` requests cancellation before activation. Both native calls are main-thread APIs. Ordinary `OnLoad` and `OnLoadChecked` callbacks always run on the main thread; wrapping `LoadFromFile` inside such a callback keeps that file read synchronous. Project scenes registered by the runtime and scripting API use `OnLoadFromFile` automatically.

Native callers can use `PreloadSceneAsync`, then `ActivatePreloadedScene(operation, additive, completion)`. The preload completion reports success with an empty `LoadedScene`; activation supplies the loaded instance. `GetSceneLoadProgress(operation)` exposes the current phase, fraction and entity/asset counts while the request is retained. It returns no value after cancellation/completion is delivered. `SetAsyncSceneLoadBudget(milliseconds, maxEntitiesPerFrame)` adjusts the cooperative entity budget; `AssetLoader::Pump(milliseconds, maxPublications)` controls asset publication. Unused native preloads must be cancelled explicitly.

---

## Saving scenes: the `.scene` file

Saving and **Save As** both use the project's JSON or binary setting. The copy gets a new scene ID and takes its name from the destination filename. It retains entity IDs and their references, so open it separately from the original. Creating the copy leaves the source file unchanged.

When reading numeric fields in native tools, `Json::Value::AsIntOr`, `AsInt64Or` and `AsUInt64Or` return the caller's fallback for non-finite numbers, including NaN in an in-memory value. Valid fractional numbers are truncated toward zero within the supported range.

A scene file stores:

- the scene's **name** and id, and a format **version**,
- the scene's **systems** (and any of their saved settings),
- every **entity** authored in the scene, with **all its components** and its **parent/child hierarchy**.

A couple of important details:

- **Runtime-spawned entities are not saved.** Only entities that belong to the scene (or are prefab instances) get written out. Things you spawn while playing vanish when the scene reloads — which is what you want.
- Saving preserves supported serialized state. Unknown JSON members and runtime-only data are not retained; compile scripts before saving their authored fields.

`.scene` files are [assets](../Assets/Assets.md) like any other, and they reference other assets (textures, audio, fonts) by **GUID**.

---

## Prefabs

### Format compatibility

Scene and prefab document versions are separate from the `FNKSCNB` binary storage version. Both currently write version **1**. The current 2026.1 beta source accepts the following formats; this is a source-format contract, not a claim of end-to-end compatibility with every historic engine build.

| Source format / provenance | Current reader | Explicit save |
|---|---|---|
| Unversioned or version 0 scene | Legacy defaults; missing persistent IDs are assigned once | Version 1, assigned IDs retained on subsequent reload |
| Version 1 scene, including the archived `217bf610` fixture from 2026-11-01 | Supported; asset GUID identity retained | Version 1 |
| Unversioned prefab `Entities`, `Entity`, `prefab`, or recognized bare entity object, as read by `217bf610` | Supported; internal entity/component references remap to the instance | Version 1 with explicit subtree identities |
| Version 1 prefab / `PrefabRef` variant | Supported; base and variant must both be supported | Version 1 |
| Binary storage version 0 or 1 | Supported with the same document-version checks | Storage version 1 |
| Future, negative, fractional or nonnumeric document version; future/truncated binary storage | Rejected before replacing scene contents or instantiating a prefab | Scene save, prefab save and format conversion refuse to replace that existing file |

Existing compatibility fallbacks include legacy asset-path keys beside GUID keys, string scene-system names beside objects with field overrides, `filter` beside `filterMode`, and world-scaled box-collider sizes beside the newer exact local sizes. Missing optional fields use their documented defaults. Collider override comparison normalizes old size keys to avoid false prefab overrides.

Loading does not rewrite the source. Explicit JSON/binary format conversion preserves the parsed tree, including unknown members; a normal scene/prefab save serializes supported live state and does not promise preservation of arbitrary unknown JSON. Keep the original file or version-control snapshot when upgrading authored data. The engine does not introduce an automatic destructive migration step. Existing files that cannot be parsed are also protected from normal save replacement; recover them or choose a different destination first. Successful writes use the existing atomic temporary-file replacement.

Regression coverage includes the byte-for-byte archived scene, historic prefab child/sibling and nested-list reference formats, repeated save/reload, GUIDs, and rejected versions in both JSON and binary storage. Verification on Windows x64 Release does not establish an untested historic release or platform matrix.

Stored script-field schemas remain attached to their pending values when the assembly is unavailable. Saving such a prefab retains `entity`, component-reference and nested-list metadata, so the next instantiation can remap its references again. Available live script metadata remains authoritative; retaining a pending value alone is insufficient to distinguish an entity ID from an ordinary integer.

A **prefab** is a saved entity (with its children and components) stored as a `.prefab` file, so you can reuse it many times. Drop a prefab into a scene and you get an **instance** of it; you can then tweak individual instances with **overrides** while still tracking which prefab they came from.

Editing the prefab asset updates every instance (except the parts an instance has deliberately overridden). The editor has dedicated support for creating, editing, and instantiating prefabs — see [Editor](../Editor/Editor.md#prefabs).

The root's name and its placement (`Transform2D`/`Transform3D` position and rotation; `RectTransform2D` anchored position, anchors, fill flags and rotation) belong to each instance. Applying an instance to its prefab (Inspector **Apply All**, `funke prefab apply`, `funke editor prefab apply`) writes everything else, so the prefab's root keeps its own name and placement and other instances do not move. Root scale is applied like any other value. For a nested prefab the same holds for the outer instance's root; the nested instance's place inside the outer prefab is part of the outer prefab and is applied.

Script fields that point at the prefab's own entities follow each instance: an `Entity` field, a component field (`Image`, `Transform2D`, …) and also lists and arrays of them (`List<Entity> Slots`, `Image[] Icons`, inline objects with such fields) refer to that instance's children, not to the template's or another instance's. The same happens when entities are duplicated, pasted or cloned with `Entity.Instantiate(entity)`.

### Nested prefabs

A prefab can contain instances of other prefabs: a `Torch` prefab can hold a `Spark` effect prefab as a child instead of a copy of its entities. In the editor, drag the inner prefab into the outer one in Prefab Mode. In a hand-written `.prefab`, the entry looks like a scene instance with a `parentUuid`:

```json
{ "uuid": "2002", "parentUuid": "2001", "name": "Flame", "childIndex": 0,
  "Origin": "Prefab", "PrefabGUID": "<Spark.prefab GUID>",
  "Overrides": { "Transform2D.posY": 0.5 },
  "EntityOverrides": { "<uuid of a child inside Spark>": { "Transform2D.posX": 3 } } }
```

- When the outer prefab is placed, spawned with `Entity.Instantiate` or opened in Prefab Mode, the entry becomes the inner prefab's entities and children with the entry's `name` and overrides applied. Inner prefabs can contain further prefabs.
- The expanded entities belong to the outer instance: the Inspector shows and reverts their changes as overrides of the outer prefab, and a scene stores them in the outer instance's `EntityOverrides`.
- Entity references inside the inner prefab point at each copy's own entities. References from the outer prefab to the inner root use the entry's `uuid`.
- Saving the outer prefab writes each nested instance back as one entry holding only what differs from the inner prefab. Editing the inner prefab updates every outer prefab and its instances.
- Give the entry only instance keys (`uuid`, `parentUuid`, `name`, `childIndex`, `Origin`, `PrefabGUID`, `Overrides`, `EntityOverrides`). An entry with component data loads as a plain entity, as before.
- A prefab must not contain itself, directly or through other prefabs; nesting is also limited to 32 levels. Such an instance and an instance whose prefab is missing load as an empty placeholder, the log names the prefabs involved, and saving keeps the entry as written.
- Deleting or reparenting an entity that comes from an inner prefab is not stored: after a reload it is back in its place. Entities you add under a nested entity are saved with the outer prefab.

---

## Play mode (in the editor)

While you're editing, scene **scripts don't run** — your game logic only ticks when you press **Play**. When you do:

1. The editor writes a private snapshot of every loaded scene in `.funke/PlayMode`, including scenes with no unsaved edits; your `.scene` files are not modified.
2. Scripts and systems begin their `Awake` → `Start` → `Update` lifecycle on the scenes as you left them.

When you press **Stop**, the scenes are reloaded from those snapshots, discarding anything that happened during play; scenes that were unsaved before Play stay marked unsaved. A successful restore also keeps each scene's pre-Play undo and redo history. That's why changes you make to entities *while playing* don't stick — it's a safety net. (In a shipped [runtime](Startup-Processes.md), there's no editor, so the game is simply always "playing.")

A `.scene` file changed by another program while it is loaded in the editor is reloaded, or you are asked first if the scene has unsaved edits. See [Assets › Hot-reload](../Assets/Assets.md#hot-reload-editor).

---

## How the first scene is chosen

At startup the engine loads the **startup scene**. A scene definition is marked as the startup scene (`SetAsStartupScene()`), and the runtime picks it from your project settings — falling back to the last opened scene, then to a default, if none is set. Other scenes in the project's scene list are registered too, but only the startup scene loads automatically. See [Startup Processes](Startup-Processes.md#configure-scenes).

---

## Summary

- A scene is a **definition** (blueprint) that becomes a live **instance** when loaded.
- **Systems** (C++) and **SceneSystems** (C#) run a scene's logic with `Awake` → `Start` → `Update`.
- The Scene Manager keeps **one active scene** but can hold several loaded at once; scenes can be **persistent**.
- Scenes save to **`.scene` files** that round-trip entities, components, and hierarchy; **prefabs** are reusable saved entities.
- In the editor, scripts run only in **Play mode**, and stopping restores the pre-Play snapshot.

## Related pages

- [ECS](ECS.md) — the entities and components a scene contains.
- [Startup Processes](Startup-Processes.md) — when and how the startup scene loads.
- [Scripting](../Scripting/Scripting.md) — SceneSystems and switching scenes from code.
- [Editor](../Editor/Editor.md) — building scenes visually, prefabs, and Play mode.

### Physics during suspended-scene recovery

Reactivating a suspended scene initializes only missing 2D physics resources. A retained body must belong to the same scene and entity; its shapes must belong to that body. Valid retained bodies, polygon pieces and joint connections keep their runtime state, including velocity, pose, sleep and activation state. Live recovery therefore does not replay serialized collider or rigidbody settings over running physics. Fresh suspended/deserialized components still initialize from their stored settings. Copied foreign runtime handles are discarded without destroying their owner's resources; full scene unload retains its additional body purge.
