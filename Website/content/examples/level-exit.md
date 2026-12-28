---
title: Level exit with fade
group: World
order: 110
summary: A trigger that fades to black while the next scene loads in the background.
---
When the player reaches the exit, the next scene starts loading, the screen fades out, and the new scene fades back in. There is no frozen frame while files are read.

## Set it up

1. If the project was created without 2D physics, run `funke package add Funke.Physics2D`.
2. In each level, create a UI Image that fills the screen: anchors from (0, 0) to (1, 1) with no size offset, color black, a high Sorting Order. Add `FadeFromBlack` to it.
3. Create the exit: an entity with a Box Collider 2D, Sensor on, and the `LevelExit` script.
4. On the exit, assign the Player, the next scene, and the black Image as Fade.
5. List every level in `buildScenes` in `project.json`.

```csharp LevelExit.cs
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;
using Funke.UI;

public class LevelExit : EntityScript
{
    public Entity? Player;
    public Scene? NextLevel;
    public Image? Fade;
    public float FadeTime = 0.5f;

    private bool m_Leaving;

    public override void OnTriggerEnter2D(Collision2D other)
    {
        if (m_Leaving || other.Other != Player || NextLevel == null) return;
        m_Leaving = true;
        RunCoroutine(Leave);
    }

    private async Task Leave()
    {
        if (NextLevel == null) return;

        // Loading runs while the screen fades.
        var loading = SceneManager.PreloadSceneAsync(NextLevel.Name, DestroyToken);

        for (float t = 0f; t < 1f; t += Time.UnscaledDeltaTime / Mathf.Max(FadeTime, 0.01f))
        {
            SetAlpha(t);
            await new WaitForNextFrame();
        }
        SetAlpha(1f);

        using PreloadedScene? next = await loading;
        if (next == null)
        {
            Log.Error($"Could not load scene '{NextLevel.Name}'.");
            SetAlpha(0f);
            m_Leaving = false;
            return;
        }
        await next.ActivateAsync();             // this scene and this script are gone afterwards
    }

    private void SetAlpha(float alpha)
    {
        if (Fade == null) return;
        Vector4 color = Fade.Color;
        color.W = alpha;
        Fade.Color = color;
    }
}

public class FadeFromBlack : EntityScript
{
    public float Duration = 0.5f;

    private Image? m_Image;
    private float m_Alpha = 1f;

    public override void OnAwake()
    {
        m_Image = GetComponent<Image>();
        Apply();
    }

    public override void OnUpdate()
    {
        if (m_Alpha <= 0f) return;
        // The first frame after a load can be very long, which would skip the fade.
        float dt = Mathf.Min(Time.UnscaledDeltaTime, 0.05f);
        m_Alpha = Mathf.Max(0f, m_Alpha - dt / Mathf.Max(Duration, 0.01f));
        Apply();
    }

    private void Apply()
    {
        if (m_Image == null) return;
        Vector4 color = m_Image.Color;
        color.W = m_Alpha;
        m_Image.Color = color;
    }
}
```

## How it works

- `SceneManager.PreloadSceneAsync` prepares the scene without showing it. `ActivateAsync` switches to it.
- A `Single` load destroys the old scene, including `LevelExit`. Nothing runs after the activation, so the fade in belongs to the new scene.
- The fade uses `Time.UnscaledDeltaTime`, so it works in slow motion too.
- `Image.Color` returns a copy. Change its `W` (alpha) and assign it back.

## Make it yours

- Show "Loading" text for slow scenes. `PreloadSceneAsync` accepts an `IProgress` argument.
- To restart a level on death, preload the active scene's name instead of `NextLevel`.
