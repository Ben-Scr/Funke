---
name: funke-script-scenes
description: "Load, switch and unload scenes from Funke C#: SceneManager, single and additive loading, async loading with progress and cancellation, preloading, scene events, and keeping state across scene changes. Use when a script changes level, shows a loading screen, loads a HUD scene, restarts a level, or when objects or state are lost or duplicated after a scene change."
---

# Scenes from scripts

```csharp
using System;
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class LevelFlow : EntityScript
{
    public Scene? NextLevel;                 // assign the scene asset in the Inspector
    private bool m_Busy;

    public void Restart()
    {
        Scene? active = SceneManager.GetActiveScene();
        if (active != null) SceneManager.LoadScene(active.Name);
    }

    public void GoNext()
    {
        if (m_Busy || NextLevel == null) return;
        m_Busy = true;
        RunCoroutine(() => LoadWithProgress(NextLevel.Name));
    }

    private async Task LoadWithProgress(string name)
    {
        var progress = new Progress<SceneLoadProgress>(p => Print($"{p.Phase} {p.Progress:P0}"));
        Scene? scene = await SceneManager.LoadSceneAsync(name, LoadSceneMode.Single, DestroyToken, progress);
        if (scene == null) { Log.Error($"Could not load {name}"); m_Busy = false; }
    }
}
```

## API

| Call | Effect |
|---|---|
| `LoadScene(name)` | unloads the loaded scenes, loads and activates this one |
| `LoadScene(name, LoadSceneMode.Additive)` | loads alongside (HUD, level chunk) |
| `LoadSceneAsync(name, mode, token, progress)` | same without blocking; `Task<Scene?>`, null on failure or cancel |
| `PreloadSceneAsync(name)` | prepares a scene; the `PreloadedScene` is activated once with `ActivateAsync()` or disposed |
| `UnloadScene(name)`, `UnloadSceneAsync(name)` | removes a loaded scene |
| `ReloadScene(name)` | reloads it from its file |
| `SetActiveScene(name)` | which loaded scene is "active" |
| `GetActiveScene()`, `GetLoadedScenes()`, `GetLoadedSceneByName`, `IsSceneLoaded`, `DoesSceneExist` | lookups |

Every call also has an overload taking the scene GUID (`ulong`). A `Scene` object has `Name`, `Guid`, `Path`, `IsLoaded`, `EntityCount`, the queries and `GetSingleton<T>()`.

Events: `SceneManager.BeforeSceneLoaded`, `SceneLoaded`, `BeforeSceneUnloaded`, `SceneUnloaded`, each with the `Scene`. They are static; unsubscribe in `OnDestroy`.

`SceneLoadProgress` carries a `Phase` (`Queued`, `ReadingFiles`, `LoadingAssets`, `Ready`, `CreatingEntities`, `Activating`, `Completed`) and a `Progress` fraction. That is real progress to drive a bar from.

## What survives a scene change

- A `Single` load destroys every entity of the old scenes, including the script that asked for the load. Code after `LoadScene` in that script is running on a dying object: return right after the call. A coroutine on it is cancelled, which is why an async load launched from an entity script should do nothing important afterwards, or should be owned by a `GlobalSystem`.
- A `GlobalSystem` survives. Keep the transition coordinator, music and session state there.
- Static fields survive (also across Play sessions in the editor: reset them, see `funke-script-lifecycle`).
- There is no `DontDestroyOnLoad`. To keep an entity, put it in a scene that stays loaded and load the others additively.
- Runtime-spawned entities belong to their scene and vanish with it.

## A transition owned by a global system

```csharp
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Transitions : GlobalSystem
{
    public static Transitions? Instance { get; private set; }
    public bool IsLoading { get; private set; }

    public override void OnInitialize() => Instance = this;

    public void Go(string sceneName)
    {
        if (IsLoading) return;                 // refuse a second request
        IsLoading = true;
        RunCoroutine(() => Run(sceneName));
    }

    private async Task Run(string sceneName)
    {
        Scene? scene = await SceneManager.LoadSceneAsync(sceneName);
        if (scene == null) Log.Error($"Scene '{sceneName}' failed to load; staying where we are");
        await new WaitForNextFrame();
        IsLoading = false;
    }
}
```

A failed async load returns null and leaves the current scenes in place.

## Rules

- Call scene functions from the main thread.
- Scenes are found by name; names are unique in a project. List every shipped scene in `project.json` `buildScenes`, or the build may not contain it. A `Scene` field or a literal name helps the build keep the file; a name computed at runtime does not.
- `startupScene` in `project.json` decides the first scene.
- `LoadScene`, `UnloadScene` and `ReloadScene` are safe in `OnFixedUpdate` and physics callbacks: they run at the end of that fixed step, and the current scene stays active until then. Do not call them in the middle of a query loop in `OnUpdate`, where a load runs at once; set a flag and load after the loop.
- For additive level chunks, keep the entities of a chunk under their own scene so `UnloadScene` removes exactly them. Loaded scenes share one 3D physics simulation, lights and shadows: keep the player and the sun in a scene that stays loaded, and never load two 3D levels at the same coordinates (they collide).
- Large 3D worlds: call `WorldOrigin.Follow(player.Position)` every frame. It moves the zero point near the player once that is over 512 units away; all 3D content follows. Save and send places as `WorldPosition` (`WorldOrigin.ToGlobal`), never as `Vector3`, and shift remembered positions in `WorldOrigin.Shifted` with `shift.Apply(position)`. 2D content does not move. Reference: `Github-Docs/Documentation/Engine-Core/Coordinate-Precision.md`.

Design guidance (menu scene, reusable gameplay scene, map loading): `game-scene-architecture`. A ready-made fade transition: the `SceneFlow.cs` template in `funke-make-a-game`. Reference: `Github-Docs/Documentation/Engine-Core/Scenes.md`.
