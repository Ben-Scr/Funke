---
title: Scenes
group: Building a game
order: 21
summary: Switch levels, show loading progress, load scenes side by side and keep things alive between them.
---
A scene is a level, a menu or any other set of entities you load together. Add every scene of the game under **Scenes in build** in the Build window. Otherwise the finished game cannot find it.

## Changing the level

```csharp LevelExit.cs
using Funke;

public class LevelExit : EntityScript
{
    public Scene? NextLevel;        // drag the scene in from the Project panel

    public override void OnTriggerEnter2D(Collision2D other)
    {
        if (NextLevel != null && other.Other.Name == "Player")
            SceneManager.LoadScene(NextLevel.Name);
    }
}
```

`LoadScene` removes the current scene and everything in it, including the script that called it. Do not write code after it.

To restart a level, load the active scene again: `SceneManager.LoadScene(SceneManager.GetActiveScene()!.Name)`.

## A loading screen

`LoadSceneAsync` loads in the background and reports real progress. The script that waits for it has to survive the change, so it belongs in a `GlobalSystem`:

```csharp Loading.cs
using System;
using System.Threading.Tasks;
using Funke;

public class Loading : GlobalSystem
{
    public static Loading? Instance { get; private set; }

    public bool Busy { get; private set; }
    public float Progress { get; private set; }

    public override void OnInitialize() => Instance = this;

    public void Go(string scene)
    {
        if (Busy) return;
        Busy = true;
        RunCoroutine(() => Load(scene));
    }

    private async Task Load(string name)
    {
        var progress = new Progress<SceneLoadProgress>(p => Progress = p.Progress);
        Scene? scene = await SceneManager.LoadSceneAsync(name, LoadSceneMode.Single, default, progress);
        if (scene == null) Log.Error($"Could not load {name}");
        Busy = false;
    }
}
```

If loading fails, the result is null and the old scene stays.

## Several scenes at once

`SceneManager.LoadScene("Hud", LoadSceneMode.Additive)` adds a scene to the ones already loaded. That is useful for a HUD that stays while levels change, or for a large world in pieces. `UnloadScene` removes one again.

Loaded scenes share one 3D world: their bodies collide and their lights shine on each other.

## What survives a change

| Survives | Does not |
|---|---|
| a `GlobalSystem` | entities of the old scene |
| static fields | their coroutines |
| scenes loaded additively, if you unload only the others | entities spawned at runtime |

Unsubscribe from events in `OnDestroy`. An event that still points to a destroyed script fails the next time it is raised.

## Large worlds

Far from the origin, positions lose precision and things begin to shake. Call `WorldOrigin.Follow(player.WorldPosition)` every frame in a 3D game, and the engine moves the origin along. [Coordinate precision](../../../Github-Docs/Documentation/Engine-Core/Coordinate-Precision.md) explains the details.
