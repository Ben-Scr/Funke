---
name: funke-native-scripting
description: "Write native C++ game scripts for Funke: NativeScript classes, REGISTER_SCRIPT, lifecycle callbacks, component access, ComponentRef, coroutines, native scene systems, global systems and data assets, building and hot reload. Use when game code is written in C++, when a C# script must be ported to C++ for speed, or when a native script does not compile, load or run."
---

# Native C++ scripts

Native scripts are C++20 classes compiled into the project's native script library. They use the engine's own types directly, with no binding layer, and run at native speed on every platform. Use them for performance-critical game code (`funke-native-performance`); keep event-driven glue in C# (`funke-scripting-guide`).

## A script

Create it in the editor with **Asset Browser → Create → C++ Scripting → C++ Script**, or write a `.cpp` under `Assets/`:

```cpp
#include <Funke/Scripting.hpp>

using namespace Funke;

class Mover : public NativeScript {
public:
    float Speed = 4.0f;            // public data members appear in the Inspector

    void Start() override {
        Print("Mover started");
    }

    void Update() override {
        if (auto* transform = TryGetComponent<Transform2DComponent>()) {
            if (Input::GetKeyDown(KeyCode::Space)) transform->SetPosition({1.0f, 2.0f});
        }
    }
};

REGISTER_SCRIPT(Mover)
```

- `<Funke/Scripting.hpp>` provides `NativeScript`, `Input`, `KeyCode`, `Time`, math and colour types, `Entity`, `Scene`, `SceneManager` and all built-in component headers. Specialized APIs need their own include: `<Physics/Physics2D.hpp>`, `<Assets/AssetLoader.hpp>`, `<Audio/AudioManager.hpp>`, `<Jobs/JobSystem.hpp>`, `<Scripting/EntityForEach.hpp>`.
- `using namespace Funke;` goes in the `.cpp` after the includes, never in a header.
- Attach the class with **Add Component**, by dragging the file onto an entity, or from the CLI bridge with `component.add` and `script:Mover` (`funke-cli-editor-bridge`).
- Class names must be unique per entity across C# and C++. Use a namespace if needed: `REGISTER_SCRIPT(NativeGame::Player)`.

## Callbacks

| Callback | When |
|---|---|
| `OnAwake()` | created; saved fields are already applied |
| `OnEnable()`, `OnDisable()` | entity enabled or disabled |
| `Start()` | once before the first `Update` |
| `Update()` | every frame; `Time::GetDeltaTime()` |
| `FixedUpdate()` | every physics step; `Time::GetFixedDeltaTime()` |
| `OnDestroy()` | removed |
| `OnApplicationStart/Paused/Quit()`, `OnApplicationFocus(bool)` | app events |
| `OnCollisionEnter2D/Stay2D/Exit2D`, `OnTriggerEnter2D/Stay2D/Exit2D` and the `3D` set | physics, parameter `const ScriptHostContact&` |

`Update` and `FixedUpdate` take no arguments. Names have no `On` prefix for `Start`, `Update` and `FixedUpdate`, unlike C#. The contact carries the ids `Self`, `Other`, `A`, `B` (2D also `SelfCollider`, `OtherCollider`) and point and normal values (3D also `RelativeVelocityX/Y/Z`: `Other` minus `Self` before the impact); copy what you need before returning.

Keep constructors free of game logic: the Inspector may construct a temporary instance to read field defaults. Scene access belongs in `OnAwake` or later.

A C++ exception from any callback destroys the instance (`OnDestroy` runs) and stops that attachment until the next successful C++ build, a new Play session or **Retry** in the Inspector; `funke editor status` lists it under `scripts.stoppedNative`. Unlike C#, the script does not keep running after an error.

## Entities and components

```cpp
void Start() override {
    Entity self = GetEntity();                        // throws if the entity is gone
    Entity parent = self.GetParent();

    auto& audio = GetOrAddComponent<AudioSourceComponent>();
    if (HasComponent<SpriteRendererComponent>()) { /* ... */ }

    Entity spawned = GetScene()->CreateRuntimeEntity("Spark");
    spawned.AddComponent<SpriteRendererComponent>();
}
```

- `GetComponent<T>()` returns a reference and requires the component; `TryGetComponent<T>()` returns a pointer or null; `GetOrAddComponent<T>()` adds it when missing; `RemoveComponent<T>()`.
- For another native script class the same calls return a pointer to the script: `auto* other = entity.TryGetComponent<OtherScript>();`. They do not find C# scripts.
- `GetScene()` returns the scene, `GetEntity()` the owning entity.

### Pointers and references expire

A pointer or reference from `GetComponent`, `TryGetComponent`, `AddComponent` or `GetOrAddComponent` is borrowed. **Any structural change (adding or removing a component, creating or destroying an entity) can move components in memory**, and a cached pointer may then point at another entity's data. Never keep one in a member variable. Keep a `ComponentRef<T>`:

```cpp
class Follower : public NativeScript {
public:
    void Start() override { m_Transform = GetComponentRef<Transform2DComponent>(); }
    void Update() override {
        if (m_Transform) m_Transform->SetPosition({2.0f, 2.0f});   // resolved on each access
    }
private:
    ComponentRef<Transform2DComponent> m_Transform;
};
REGISTER_SCRIPT(Follower)
```

`ComponentRef<T>` stores the entity and looks the component up on every access. It is for the main thread, for non-empty engine components (not for script classes), and cannot be an Inspector field.

## Coroutines

```cpp
Coroutine Sequence() {
    co_await WaitForNextFrame{};
    co_await WaitForFrames{3};
    co_await WaitForFixedUpdate{};
    co_await WaitForSeconds{0.5f};                 // scaled time
    co_await WaitUntil{[this] { return Ready; }};
    Print("done");
}
void Start() override { RunCoroutine(Sequence()); }
```

`RunCoroutine` returns an id for `StopCoroutine(id)`; `StopAllCoroutines()` ends all of the script's. Use member functions, and do not hold references to locals across a `co_await`. Teardown and reload discard suspended coroutines.

## Other kinds

| Kind | Macro | Use |
|---|---|---|
| Entity script | `REGISTER_SCRIPT(Player)` | attached to an entity or prefab |
| Scene system | `REGISTER_SCENE_SYSTEM(Weather)` | added to a scene's systems; has a scene, no entity |
| Global system | `REGISTER_GLOBAL_SYSTEM(Score)` | enabled in Project Settings; no scene, no entity |
| Data asset | `REGISTER_DATA_ASSET(EnemyStats)` | instances created from Create → Data Assets; `LoadNativeDataAsset(guid)` |
| Editor window | `REGISTER_EDITOR_WINDOW(Tool)` | derives from `NativeEditorWindow` |

All derive from `NativeScript` (the window from `NativeEditorWindow`).

## Build and reload

- Requirements: CMake, a desktop C++ compiler and the engine headers of the same build. The editor finds the CMake bundled with Visual Studio; `FUNKE_DIR` and `FUNKE_CMAKE_PATH` override locations.
- Saving a `.cpp` or header triggers an incremental build and a library reload when auto-recompile is on. From the command line: `funke editor recompile --project <root>` rebuilds C# and C++ and prints the errors.
- A failed build keeps the previous library loaded. Compiler errors appear in the Console.
- A reload recreates every script instance and runs `Start()` again. In Edit mode registered field values are restored. In Play mode state is lost unless the script hands it over: `void CaptureReloadState(NativeReloadState& s) const override { s.Set("frames", m_Frames); }` and `void RestoreReloadState(NativeReloadState& s) override { s.TryGet("frames", m_Frames); }` (after `Start`). Plain values, strings and vectors of plain values only, never pointers; raise `GetReloadStateVersion()` when a value changes its meaning.
- Rebuilding during Play needs **Exit Play Mode on Recompilation** off; the simulation keeps running meanwhile.
- Renaming or moving the `.cpp` keeps the class name, so attachments stay valid. Renaming the class detaches it.
- After an engine update, rebuild the native library: the host checks an ABI version and refuses a stale one with a message that says so.
- Debugging: the editor build of the library is optimized and has symbols. To see every local and step every line, put `set(FUNKE_NATIVE_OPTIMIZE OFF)` above the `include` in `NativeScripts/CMakeLists.txt`, and remove it before you measure anything. Attach Visual Studio or the VS Code "Funke C++: Attach to Editor" configuration to the editor process.
- Fast edit-to-reload builds: include `<Funke/Scripting.hpp>` first in every script. Editor builds precompile it (about 3 s instead of 7 s per edited file, about 400 MB in the build folder). A file with a `#define`, `#if` or library header such as `<windows.h>` before that include is compiled without it. `set(FUNKE_NATIVE_USE_PCH OFF)` in the same place turns it off.

## Shipping

Desktop builds compile the library for the host desktop. Android, Web and Apple builds compile the project's translation units into the player when the platform package supports native scripts. Custom desktop-only link settings in `NativeScripts/CMakeLists.txt` need an equivalent for those platforms.

## Limits

- No garbage collector and no safety net: an invalid pointer crashes the game or the editor. Follow the borrowing rule above.
- Native and C# scripts cannot call each other directly. They share data through components and fields on entities, and through entity references.
- Engine and scene access is main-thread only, as in C#.
- User-defined ECS component types compiled into the script library complicate hot reload; prefer script classes with fields, or the engine's built-in components.

Fields and Inspector integration: `funke-native-fields`. Reference: `Github-Docs/Documentation/Scripting/Scripting.md` (Native C++ scripts), `Scripting/Native-Scripting-Verification.md`.
