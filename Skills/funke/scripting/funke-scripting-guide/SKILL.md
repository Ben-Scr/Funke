---
name: funke-scripting-guide
description: "Entry point for writing game code in the Funke engine: which script type and language to use, how Funke's C# API differs from Unity's, what the API cannot do, and which funke-script-* skill covers each area. Use before writing or reviewing any Funke gameplay script, and whenever unsure whether an API exists."
---

# Funke scripting guide

Game code lives in the project's `Assets/` folder. C# files compile into the game's .NET 10 assembly; C++ files compile into the project's native script library. The C# API is the `Funke` namespace, with its source in `Funke-ScriptCore/Source/Funke/`. That source is the only authority on what exists. **Do not carry API names over from Unity, Godot or Unreal.** If a member is not in ScriptCore, it does not exist.

## Look it up before you write it

```powershell
funke api search <word>
```

```powershell
funke api show <Type>
```

`funke api` searches the real C# API offline and prints exact signatures with their documentation. Exit code 1 means the name does not exist. Run it for every type or member you have not seen in a skill; it is faster than guessing and reading a compiler error. Packages are not in the index (`funke-packages-guide`).

## Which language

| Work | Language |
|---|---|
| Gameplay rules, UI wiring, scene flow, saves, anything event-driven | C# (`funke-script-*`) |
| Logic over a few hundred entities per frame | C# `SceneSystem` with queries (`funke-script-queries-and-jobs`) |
| Performance-critical code: simulation over thousands of entities, custom physics or pathfinding, generation, per-frame math-heavy loops | **Native C++** (`funke-native-scripting`, `funke-native-performance`) |

Write hot paths in C++ from the start instead of optimizing C# later. On Android, iOS and Web, C# runs on Mono (interpreted on iOS and Web, several times slower than desktop), while native scripts compile to machine code on every platform. Keep the C# side for glue and events.

## Which script type

| Base class | Scope | Registered by |
|---|---|---|
| `EntityScript` | one entity | attached to the entity (scene or prefab) |
| `SceneSystem` | one scene, many entities | the scene's `systems` list |
| `GlobalSystem` | whole application, survives scene changes | `project.json` `globalSystems` |
| `Component` subclass | data only, no callbacks | attached like a component |
| `struct : IComponent` | blittable data in engine storage, fast to query | attached like a component |
| `DataAsset` subclass | shared tuning data in an asset file | `.dataasset` files |

## Coming from Unity

| Unity | Funke |
|---|---|
| `MonoBehaviour` | `EntityScript` |
| `Awake` / `Start` / `Update` / `FixedUpdate` | `OnAwake` / `OnStart` / `OnUpdate` / `OnFixedUpdate` (overrides) |
| `LateUpdate` | does not exist; raise an event after moving and follow in the handler |
| `gameObject`, `transform` | `Entity`, `Transform2D` or `Transform3D` (nullable, never both) |
| `transform.parent = x` | `Entity.SetParent(x)`; `Entity.Parent` is read-only |
| `[SerializeField] private` | `[ShowInEditor] private` |
| `[Range]`, `[Tooltip]`, `[HideInInspector]` | `[ClampValue]`, `[ToolTip]`, `[HideFromEditor]` |
| `Instantiate(prefab, pos, rot)` | `Instantiate2D(prefab, pos, degrees)` / `Instantiate3D(prefab, pos, eulerDegrees)`; the prefab is an `Entity` field |
| `Destroy(gameObject, t)` | `Entity.Destroy(t)` |
| `StartCoroutine(IEnumerator)` | `RunCoroutine(async () => { await new WaitForSeconds(1f); })` |
| `Time.deltaTime` | `Time.DeltaTime` |
| `Input.GetAxis("Horizontal")` | `Input.GetAxis().X` |
| `Debug.Log`, `Debug.DrawLine` | `Log.Info` or `Print`, `Gizmo.DrawLine` |
| `ScriptableObject` | `DataAsset` |
| `DontDestroyOnLoad` | a `GlobalSystem` |
| `FindObjectOfType<T>()` | `Scene.GetSingleton<T>()`, `Scene.Query<T>()`, `Entity.FindByName` |
| `Resources.Load` | `AssetManager.Load<T>(path)`, or better a typed field |
| `Vector3.forward` = (0,0,1) | `Vector3.Forward` = (0,0,−1) |
| `UnityEngine.Random` | `Funke.Random` (instance) or `RandomHandler` (static) |
| `tag`, `CompareTag` | no tags; use a marker component, a `PhysicsLayer` or the name |
| `enabled = false` on a script | no per-script switch; use `Entity.IsEnabled` |

## Does not exist

- `OnLateUpdate`, a script execution order setting, `SendMessage`, `Invoke("name", delay)`.
- Tags, per-script `enabled`, `GetComponentInChildren` / `GetComponentsInParent` (walk `GetChildren()` yourself).
- A runtime IMGUI (`OnGUI` exists only for editor windows).
- Input action maps and rebinding in the core; `Input` is polled per key, button and axis (`funke-script-input`). The `Funke.Input` package adds actions and rebinding (`funke-package-input`).
- Built-in navigation, IK, cloth, decals, tweening. Navigation and tweening come from packages (`Funke.Navigation3D`, `Funke.Pathfinding`, `Funke.Tween`).
- Quaternion, `Font`, delegate, interface and `System.*` object fields in the Inspector (`funke-script-fields`).

## Rules that prevent most bugs

1. Add `using` lines explicitly: `Funke`, `Funke.Physics`, `Funke.UI`, `Funke.Coroutines`, `Funke.Native`, `Funke.Jobs`, `Funke.Graphics` (Gizmo).
2. `using System;` makes `Random` ambiguous with `Funke.Random`. Write `Funke.Random` or avoid the `System` import.
3. Engine calls happen on the main thread only. Worker code touches no entity, component or asset (`funke-script-async`).
4. Never create, destroy or add and remove components while iterating a query.
5. Physics needs its module: `funke package add Funke.Physics2D` or `Funke.Physics3D`. Without it bodies do nothing and `GetComponent<Rigidbody2D>()` returns null.
6. Rotation units differ by API: C# 2D rotation properties are degrees, scene JSON 2D rotation is radians, 3D rotation is Euler degrees (`funke-script-entities`).
7. Keep classes in the global namespace, or use the full `Namespace.Class` name wherever scene JSON names the script.

## Skill map

| Need | Skill |
|---|---|
| Callbacks, script types, Play mode, hot reload | `funke-script-lifecycle` |
| Inspector fields and what serializes | `funke-script-fields` |
| Entities, components, transforms, spawning | `funke-script-entities` |
| Many entities, native refs, command buffers, jobs | `funke-script-queries-and-jobs` |
| Keyboard, mouse, touch, gamepad | `funke-script-input` |
| Bodies, colliders, callbacks, casts | `funke-script-physics` |
| Coroutines, async, time, threads | `funke-script-async` |
| Loading and switching scenes | `funke-script-scenes` |
| Assets, Data Assets, saves, localization | `funke-script-assets-and-saves` |
| Sprites, text, cameras, particles, animation, audio | `funke-script-visuals` |
| Buttons, sliders, UI events | `funke-script-ui` |
| Window, application, phone services, platform limits | `funke-script-platform` |
| Logging, dev commands, compile and test | `funke-script-debugging` |
| C++ scripts and hot paths | `funke-native-scripting`, `funke-native-fields`, `funke-native-performance` |
| Optional packages (tween, tile maps, audio mixer, input actions, navigation, networking) | `funke-packages-guide` |
| Bolt scripts | `funke-bolt-scripting` |
| Project file formats, and what to check when something breaks | `funke-authoring-files`, `funke-troubleshooting` |
| WGSL shaders and materials | `funke-shader-authoring`, `funke-shader-targets`, `funke-shader-materials` |
| The `funke` command line | `funke-cli`, `funke-cli-editor-bridge`, `funke-cli-testing` |

## After writing a script

```powershell
funke editor recompile --project <root>
```

```powershell
funke validate --project <root>
```

The first prints compiler errors from an open editor; without one, `dotnet build <Project>.csproj` does the same (name the `.csproj`: the folder also holds `bolt.proj`). Then fix every `FNK` analyzer warning: `funke editor logs --level warning` shows them from the editor, and `funke-script-debugging` lists what each one means. Then run the game and read the log (`funke-script-debugging`). A script that compiles is not yet a script that works.
