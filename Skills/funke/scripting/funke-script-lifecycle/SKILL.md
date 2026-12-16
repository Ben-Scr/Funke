---
name: funke-script-lifecycle
description: "Funke C# script types and their callbacks: EntityScript, SceneSystem and GlobalSystem, the order of OnAwake, OnEnable, OnStart, OnUpdate, OnFixedUpdate and OnDestroy, registration, static state across Play sessions and hot reload. Use when creating a script or system, when a callback does not run or runs in the wrong order, or when state leaks between Play sessions."
---

# Script lifecycle

## EntityScript

```csharp
using Funke;

public class Door : EntityScript
{
    public float OpenSpeed = 2f;
    private bool m_Open;

    public override void OnAwake() { }        // created; Inspector fields are already set
    public override void OnEnable() { }       // each time the entity becomes enabled
    public override void OnStart() { }        // once, before the first OnUpdate
    public override void OnUpdate() { }       // every frame, use Time.DeltaTime
    public override void OnFixedUpdate() { }  // every physics step
    public override void OnDisable() { }
    public override void OnDestroy() { }      // unsubscribe events here
}
```

Other overrides: `OnApplicationStart`, `OnApplicationPaused`, `OnApplicationQuit`, `OnFocusChanged(bool)`, and the physics callbacks `OnCollisionEnter2D/Stay2D/Exit2D`, `OnTriggerEnter2D/Stay2D/Exit2D` (parameter `Collision2D`) and the same six with `3D` and `Collision3D`.

Inherited members: `Entity`, `Transform2D`, `Transform3D` (null when the entity has none), `GetComponent<T>()`, `TryGetComponent<T>(out T?)`, `HasComponent<T>()`, `AddComponent<T>()`, `RemoveComponent<T>()`, `FindEntityByName`, the spawn helpers, `Destroy(entity)`, `Print(obj)`, `RunCoroutine` and `DestroyToken`.

## Order

- Scene load: all scripts are created, then every saved field is applied, then `OnAwake` runs. A field that references another entity or script is set in `OnAwake` regardless of which entity loads first.
- Spawned at runtime: parent and position are set, then `OnAwake` and `OnEnable` run at once. `OnStart` waits for the normal startup pass, still before the first `OnUpdate`. The spawner can therefore set values on the new script right after `Instantiate`.
- `OnEnable` repeats on every re-enable. `OnAwake` and `OnStart` run once.
- A script on a disabled entity receives no callbacks until the entity is enabled. Enable first, then call into it.
- There is no `OnLateUpdate` and no guaranteed update order between scripts. A follower that reads a leader's position in its own `OnUpdate` may lag a frame. Let the leader raise an event at the end of its `OnUpdate` and do the follow work in the handler.

## SceneSystem

One instance per scene, for logic over many entities. It has `OnAwake`, `OnStart`, `OnUpdate`, `OnFixedUpdate`, `OnEnable`, `OnDisable`, `OnDestroy`, the application callbacks, `Scene`, `Enabled`, `Query<…>()`, the spawn helpers and coroutines. It has no entity and no collision callbacks.

```csharp
using Funke;

public class ScoreSystem : SceneSystem
{
    public int Total;
    public override void OnUpdate()
    {
        foreach (var sprite in Scene.Query<SpriteRenderer>())
            sprite.FlipX = Total % 2 == 0;
    }
}
```

Register it by class name in the scene's `"systems"` array (Inspector: the scene's system list). From code: `Scene.EnableSystem<T>()`, `DisableSystem<T>()`, `IsSystemEnabled<T>()`.

## GlobalSystem

Created once at startup and kept across scene changes. It starts with `OnInitialize()` (there is no `OnAwake`, `OnStart` or `OnDestroy`), then `OnUpdate`, `OnFixedUpdate`, `OnEnable`, `OnDisable` and the application callbacks. Register it in `project.json` under `globalSystems`. Toggle with `SceneManager.EnableGlobalSystem<T>()` and `DisableGlobalSystem<T>()`.

Use it for music, settings, save access and session state. A single-instance `EntityScript` can instead expose a static `Instance`, set in `OnAwake` and cleared in `OnDestroy`.

## Edit mode and Play mode

- Script instances also exist in Edit mode so the Inspector can show their fields. Lifecycle callbacks run in Play mode only.
- Entering Play snapshots the scenes; Stop restores them. Everything changed during Play is discarded, including spawned entities. Persist progress with `SaveData` or `PlayerPrefs`.
- Runtime-spawned entities do not survive a scene reload.

## Static state

Static fields can survive Stop and the next Play in the editor, because the assembly stays loaded. Reset them deliberately:

```csharp
using Funke;

public class Session : EntityScript
{
    public static int Score;

    [ResetOnPlay]                      // needs the editor preference "Reset registered game state before Play"
    private static void ResetScore() => Score = 0;

    public override void OnAwake() => Score = 0;   // works without the preference
}
```

`[ResetOnPlay]` methods must be static, parameterless, non-generic, synchronous and return `void`. `Application.PlayModeExited` is an event for cleanup on Stop. Static events keep their subscribers: unsubscribe in `OnDestroy`.

## Hot reload

Saving a script recompiles it in the open editor. By default Play mode stops when recompilation starts. With that option off, instances are recreated while playing: fields return to their authored values, coroutines are cancelled, and `OnAwake`, `OnEnable`, `OnStart` run again. To carry selected values across such a reload, implement `IHotReloadState`:

```csharp
using Funke;

public class Health : EntityScript, IHotReloadState
{
    private int m_Current = 100;

    public void CaptureReloadState(ReloadState state) => state.Set("current", m_Current);
    public void RestoreReloadState(ReloadState state)
    {
        if (state.TryGet<int>("current", out var value)) m_Current = value;
    }
}
```

Only `bool`, `int`, `uint`, `long`, `ulong`, `float`, `double` and `string` values are accepted. A compile error keeps the previous assembly loaded.

## Common mistakes

- Naming the system base class `GameSystem`, or overriding `Update()` without the `On` prefix: neither exists, and a misspelled override is a compile error only if `override` is written.
- Doing gameplay work in a constructor. Use `OnAwake`.
- Expecting `OnStart` to run for an entity that was never enabled.
- Reading a script on another entity in a field initializer. Fields are applied before `OnAwake`, not before construction.

Reference: `Github-Docs/Documentation/Scripting/Scripting.md` (Lifecycle methods, Hot reload), `Scripting/ScriptHost-Lifecycle.md`.
