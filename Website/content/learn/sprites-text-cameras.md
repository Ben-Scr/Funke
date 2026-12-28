---
title: Sprites, text and cameras
group: Building a game
order: 24
summary: Change what the player sees from a script, in 2D and 3D, including particles and screen effects.
---
## Sprites

```csharp Blink.cs
using Funke;

public class Blink : EntityScript
{
    public float Seconds = 0.1f;

    private SpriteRenderer? sprite;
    private float left;

    public override void OnStart() => sprite = GetComponent<SpriteRenderer>();

    public void Hit()
    {
        left = Seconds;
        if (sprite != null) sprite.Color = Color.Red;
    }

    public override void OnUpdate()
    {
        if (left <= 0f) return;
        left -= Time.DeltaTime;
        if (left <= 0f && sprite != null) sprite.Color = Color.White;
    }
}
```

`SpriteRenderer.Color` is multiplied with the picture, so white changes nothing. Turn a character around with `FlipX` instead of a negative scale, which would flip its colliders and children too.

What is drawn on top is decided by `SortingLayer`, then by `SortingOrder`. There is no automatic sorting by height on the screen.

`Texture.Square`, `Texture.Circle` and a few others are built in. They are enough for a first version of any game.

## Text

A `TextRenderer` shows text in the world or, on an entity with a `RectTransform`, in the UI. Set `Text`, `FontSize`, `Color` and `Alignment`. With `RichText` on, `<b>`, `<i>`, `<size=48>` and `<color=#FF8800>` work inside the text.

## Cameras

`Camera2D.Main` and `Camera3D.Main` are the current cameras, or null.

```csharp FollowCamera.cs
using Funke;

public class FollowCamera : EntityScript
{
    public Entity? Target;
    public float Sharpness = 8f;

    public override void OnUpdate()
    {
        if (Target?.Transform2D is not { } target || Transform2D == null) return;

        // The same smoothness at every frame rate.
        float t = 1f - Mathf.Exp(-Sharpness * Time.DeltaTime);
        Transform2D.Position = Vector2.Lerp(Transform2D.Position, target.Position, t);
    }
}
```

Put it on the entity that has the `Camera2D`. `OrthographicSize` sets how much of the world is visible. For 3D games there is a ready-made `CameraFollowRig` component. The example [follow camera](../examples/follow-camera.md) adds a dead zone and shaking.

## Particles

Build the effect in the editor with a `ParticleSystem2D` or `ParticleSystem3D`, save it as a prefab and spawn it:

```csharp Explosion.cs
using Funke;

public class Explosion : EntityScript
{
    public Entity? EffectPrefab;

    public void Explode()
    {
        if (EffectPrefab != null && Transform2D != null)
            Instantiate2D(EffectPrefab, Transform2D.Position).Destroy(2f);
        Entity.Destroy();
    }
}
```

`Emit(20)` adds a burst to a system that already exists.

## Screen effects

A `PostProcessing2D` component on the camera adds bloom, colour grading, a vignette and more, for 2D and 3D. Its settings are structs. Read one into a variable, change it and assign it back:

```csharp LowHealthLook.cs
using Funke;

public class LowHealthLook : EntityScript
{
    private PostProcessing2D? post;

    public override void OnStart() => post = GetComponent<PostProcessing2D>();

    public void SetDanger(float amount)
    {
        if (post == null) return;
        var vignette = post.Vignette;
        vignette.Enabled = amount > 0f;
        vignette.Color = Color.Red;
        vignette.Intensity = amount * 0.5f;
        post.Vignette = vignette;       // without this line nothing changes
    }
}
```

## Materials

`renderer.Material` is shared by everything that uses it. `material.SetFloat("speed", 2f)` therefore changes all of them. To give one object its own tint, set the `Color` of its renderer. Writing your own surface is covered in [custom shaders](../../../Github-Docs/Documentation/Engine-Core/Custom-Shaders.md).
