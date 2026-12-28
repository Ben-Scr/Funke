---
title: Time and coroutines
group: Scripting
order: 14
summary: Move at the same speed on every computer, wait without blocking, and run slow work in the background.
---
Frames do not all take the same time. Multiply every movement in `OnUpdate` by `Time.DeltaTime`, the length of the last frame in seconds, and the game runs at the same speed everywhere.

| | |
|---|---|
| `Time.DeltaTime` | length of the frame, slowed down by `TimeScale` |
| `Time.UnscaledDeltaTime` | real length of the frame. Use it in pause menus |
| `Time.FixedDeltaTime` | length of a physics step |
| `Time.TimeScale` | 1 is normal, 0.5 is slow motion, 0 is paused |

For a simple timer, count a float down. For a sequence of steps, a coroutine reads better.

## Coroutines

A coroutine is an `async` method started with `RunCoroutine`. It can wait in the middle while the game goes on.

```csharp Countdown.cs
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Countdown : EntityScript
{
    private TextRenderer? label;

    public override void OnStart()
    {
        label = GetComponent<TextRenderer>();
        RunCoroutine(Run);
    }

    private async Task Run()
    {
        for (int i = 3; i > 0; i--)
        {
            Show(i.ToString());
            await new WaitForSeconds(1f);
        }

        Show("Go");
        await new WaitUntil(() => Input.GetAxis().LengthSquared() > 0f);
        Show("");
    }

    private void Show(string text)
    {
        if (label != null) label.Text = text;
    }
}
```

| Await | Waits |
|---|---|
| `new WaitForSeconds(2f)` | two seconds of game time |
| `new WaitForNextFrame()` | one frame |
| `new WaitForFrames(10)` | ten frames |
| `new WaitForFixedUpdate()` | until the next physics step |
| `new WaitUntil(() => condition)` | until the condition is true |

A coroutine ends when its entity is destroyed. To stop one earlier, pass a `CancellationToken` to the awaiter. `WaitForSeconds` uses game time, so it stands still while the game is paused.

## Loading without a hitch

Loading functions that end in `Async` can be awaited in the same way:

```csharp IconLoader.cs
using System.Threading.Tasks;
using Funke;

public class IconLoader : EntityScript
{
    public override void OnStart() => RunCoroutine(Load);

    private async Task Load()
    {
        Texture? icon = await AssetManager.LoadAsync<Texture>("Textures/Icon.png", DestroyToken);
        if (icon != null && TryGetComponent<SpriteRenderer>(out var sprite))
            sprite.Texture = icon;
    }
}
```

## Work on another thread

Entities, components, assets, `Input` and `Time` belong to the main thread. Long calculations on your own data can run elsewhere:

```csharp HeightMap.cs
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class HeightMap : EntityScript
{
    public override void OnStart() => RunCoroutine(Generate);

    private async Task Generate()
    {
        float[] heights = await Task.Run(() => Compute(256), DestroyToken);
        await new WaitForNextFrame();           // back on the main thread
        Print($"{heights.Length} heights ready");
    }

    private static float[] Compute(int size)
    {
        var data = new float[size * size];
        for (int i = 0; i < data.Length; i++)
            data[i] = Mathf.Sin(i * 0.01f);
        return data;
    }
}
```

Never wait with `.Result`, `.Wait()` or `Thread.Sleep`. The game freezes, and waiting for an engine task that way never ends. In web builds C# has no worker threads, so long work there still blocks the frame.
