---
name: funke-script-async
description: "Timing and asynchronous code in Funke C#: the Time class, coroutines with RunCoroutine and the Wait awaiters, cancellation with DestroyToken, async engine calls, and what may run off the main thread. Use when a script needs delays, sequences, timers, slow motion or pause, awaits a load, or when code touches entities from a Task or thread."
---

# Time, coroutines and threads

## Time

| Member | Meaning |
|---|---|
| `Time.DeltaTime` | scaled frame time; multiply per-frame movement by it |
| `Time.UnscaledDeltaTime` | ignores `TimeScale`; use for pause menus and UI |
| `Time.FixedDeltaTime` | physics step (settable, clamped) |
| `Time.TimeScale` | 0 pauses game time, 0.5 is slow motion |
| `Time.TimeSinceStartup` | scaled seconds since Play started |
| `Time.RealtimeSinceStartup` | unscaled seconds since Play started |
| `Time.ElapsedTime` | unscaled seconds since the process started |
| `Time.FrameCount` | frame counter |

A simple timer is a float you count down in `OnUpdate`. Prefer that to a coroutine for anything that must be inspectable, saved or cancelled by game logic.

## Coroutines

Funke coroutines are `async` methods started with `RunCoroutine`. They resume on the main thread, so engine calls are safe after every `await` of a Funke awaiter.

```csharp
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class WaveSpawner : EntityScript
{
    public Entity? EnemyPrefab;
    public int Count = 3;

    public override void OnStart() => RunCoroutine(SpawnWaves);

    private async Task SpawnWaves()
    {
        for (int i = 0; i < Count; i++)
        {
            if (EnemyPrefab != null) Instantiate2D(EnemyPrefab);
            await new WaitForSeconds(2f);          // scaled game time
        }
        await new WaitUntil(() => Input.GetKeyDown(KeyCode.Enter));
        await new WaitForNextFrame();
        Print("done");
    }
}
```

Awaiters: `WaitForSeconds(seconds)`, `WaitForNextFrame()`, `WaitForFrames(n)`, `WaitForFixedUpdate()`, `WaitUntil(() => condition)`.

- `RunCoroutine` exists on `EntityScript`, `SceneSystem` and `GlobalSystem`. It is fire and forget: there is no handle and no `StopCoroutine`.
- When the owner is destroyed, its `DestroyToken` is cancelled and pending awaiters end the coroutine silently. Other exceptions are logged.
- To stop one early, pass your own token: `await new WaitForSeconds(1f, cts.Token);` and cancel the `CancellationTokenSource`.
- `WaitForSeconds` uses scaled time and never completes while `TimeScale` is 0. For a pause-safe delay, count `Time.UnscaledDeltaTime` in a `WaitUntil`.
- Hot reload and leaving Play mode cancel all coroutines.
- There are no `IEnumerator` coroutines and no `yield return`.

## Async engine calls

```csharp
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Loader : EntityScript
{
    public override void OnStart() => RunCoroutine(Load);

    private async Task Load()
    {
        Texture? icon = await AssetManager.LoadAsync<Texture>("Textures/Icon.png", DestroyToken);
        if (icon == null) return;
        Scene? next = await SceneManager.LoadSceneAsync("Level2");
        if (next == null) Log.Error("Level2 failed to load");
    }
}
```

`AssetManager.LoadAsync`, `SceneManager.LoadSceneAsync`, `PreloadSceneAsync`, `UnloadSceneAsync` and a `JobHandle` can be awaited. Start them from the main thread. Pass `DestroyToken` to external APIs such as `Task.Delay(ms, DestroyToken)`.

## Threads

Every engine object belongs to the main thread: entities, components, wrappers, `Scene`, assets, `Input`, `Time`, UI, physics queries.

Allowed off the main thread: pure computation on your own data, file and network I/O, and the job system (`funke-script-queries-and-jobs`).

```csharp
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Generator : EntityScript
{
    public override void OnStart() => RunCoroutine(Generate);

    private async Task Generate()
    {
        float[] heights = await Task.Run(() => Compute(256), DestroyToken);   // worker thread, own data only
        await new WaitForNextFrame();                                         // back on the main thread
        Print(heights.Length);
    }

    private static float[] Compute(int size)
    {
        var data = new float[size * size];
        for (int i = 0; i < data.Length; i++) data[i] = i * 0.01f;
        return data;
    }
}
```

After awaiting a plain `Task`, await a Funke awaiter before touching the engine if there is any doubt about the thread. Never block the main thread with `.Wait()`, `.Result` or `Thread.Sleep`: the game freezes, and awaiting an engine task that way deadlocks.

## Limits

- Web builds have no real worker threads for C# at the moment: jobs run sequentially and `Task.Run` may run inline. Heavy computation there belongs in a native script or must be spread over frames.
- No built-in tween or timer component. Tweening is the `Funke.Tween` package; `Entity.Destroy(delay)` covers delayed removal.
- `async void` methods are not tracked: an exception in one is not attributed to the script. Use `RunCoroutine(async () => …)`.

Reference: `Funke-ScriptCore/Source/Funke/Coroutines/`, `Github-Docs/Documentation/Engine-Core/Job-System.md`, `Engine-Core/Scenes.md` (Asynchronous loading).
