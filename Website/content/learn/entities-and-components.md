---
title: Entities and components
group: Scripting
order: 12
summary: Find entities, reach their components, move them, spawn prefabs and define your own components.
---
Everything in a scene is an entity. What it is and does comes from its components: a transform for its place, a renderer to be seen, a collider to be touched, a script to act.

## Reaching components

```csharp Lamp.cs
using Funke;

public class Lamp : EntityScript
{
    public Entity? Bulb;

    private SpriteRenderer? sprite;

    public override void OnStart()
    {
        sprite = GetComponent<SpriteRenderer>();

        if (Bulb != null && Bulb.TryGetComponent<PointLight>(out var light))
            light.Intensity = 2f;

        if (!HasComponent<AudioSource>())
            AddComponent<AudioSource>();
    }

    public void Switch(bool on)
    {
        if (sprite != null) sprite.Color = on ? Color.White : Color.Gray;
        if (Bulb != null) Bulb.IsEnabled = on;
    }
}
```

`GetComponent<T>()` returns null when the entity does not have the component. Look a component up once in `OnStart` and keep it. The object stays valid as long as the entity has the component.

To find entities:

- a public `Entity` field set in the Inspector is the first choice
- `Entity.GetChildren()` walks the children, `Entity.Parent` is the parent
- `Entity.FindByName("Spawn")` searches the scene. Do it once, not every frame
- `Scene.Query<T>()` finds every entity with a component

## Transforms

An entity has a `Transform2D` or a `Transform3D`. UI entities have a `RectTransform` instead.

| | 2D | 3D |
|---|---|---|
| World position | `Position` or `WorldPosition` | `WorldPosition` to read, `SetWorldPosition(p)` to write |
| Position in the parent | `LocalPosition` | `LocalPosition` or `Position` |
| Rotation | `Rotation`, in degrees | `Rotation`, Euler angles in degrees |
| Directions | `Up`, `Right` | `Forward` (−Z), `Up`, `Right` |

Rotation properties are in degrees. Angular velocities of rigidbodies and the functions of `Mathf` use radians. `Mathf.ToRadians` and `Mathf.ToDegrees` convert.

If an entity has a dynamic rigidbody, move the body instead of the transform. See [physics](physics.md).

## Spawning and removing

```csharp Launcher.cs
using Funke;

public class Launcher : EntityScript
{
    public Entity? RocketPrefab;
    public float Speed = 12f;

    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.Space) || RocketPrefab == null || Transform2D == null)
            return;

        Entity rocket = Instantiate2D(RocketPrefab, Transform2D.Position, Transform2D.Rotation);
        if (rocket.TryGetComponent<Rigidbody2D>(out var body))
            body.LinearVelocity = Transform2D.Right * Speed;

        rocket.Destroy(3f);     // removed after three seconds
    }
}
```

Drag a prefab from the Project panel onto `RocketPrefab`. `Instantiate3D` does the same with a 3D position and Euler angles. `Create2D` and `Create3D` make an empty entity with a transform.

`Destroy()` removes the entity at the end of the frame. Do not use it afterwards.

## Your own components

A class that derives from `Component` is data without callbacks. It shows up in the Inspector like the built-in ones.

```csharp Health.cs
using Funke;

public class Health : Component
{
    public int Max = 10;
    public int Current = 10;
}
```

A struct that implements `IComponent` is stored in the engine's own memory, next to thousands of others of its kind. Use it when a [query or job](queries-and-jobs.md) has to walk over many.

```csharp Velocity.cs
using Funke;
using Funke.Components;

public struct Velocity : IComponent
{
    public Vector2 Value;
    public float Drag;
}
```
