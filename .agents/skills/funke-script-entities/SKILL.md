---
name: funke-script-entities
description: "Work with entities and components from Funke C#: get, add and remove components, 2D and 3D transforms and their rotation units, hierarchy, finding entities, spawning prefabs, destroying, and defining your own class and struct components. Use when a script moves, spawns, parents, finds or destroys entities, or when a transform or component call returns null or behaves unexpectedly."
---

# Entities, components and transforms

## Entity

`Entity` wraps an id. Compare with `==`; an invalid entity converts to `false`.

```csharp
using Funke;

public class EntityBasics : EntityScript
{
    public Entity? Other;

    public override void OnStart()
    {
        Entity.Name = "Player";
        bool on = Entity.IsEnabled;                 // own switch; IsEnabledInHierarchy includes parents
        Entity? parent = Entity.Parent;             // read-only
        foreach (Entity child in Entity.GetChildren()) child.IsEnabled = true;

        if (Other) Other!.SetParent(Entity, worldPositionStays: true);

        Entity? found = Entity.FindByName("Spawn"); // first match, scans the scene: cache the result
        SpriteRenderer? sprite = GetComponent<SpriteRenderer>();
        if (TryGetComponent<Rigidbody2D>(out var body)) body.GravityScale = 0f;
        if (!HasComponent<AudioSource>()) AddComponent<AudioSource>();
    }
}
```

- `GetComponent<T>()` returns a wrapper object or null. Setting a wrapper property writes to the engine component. Cache wrappers in `OnAwake` or `OnStart` rather than calling `GetComponent` every frame.
- Identity: `ID`, `Origin` (`Scene`, `Prefab`, `Runtime`), `IsSceneEntity`, `IsPrefabInstance`, `IsRuntime`, `IsStatic`, `Layer` (a `PhysicsLayer`).
- There is no `GetComponentInChildren`. Walk `GetChildren()` or `GetChildAt(i)`.
- One-per-scene lookups: `Scene.GetSingleton<T>()`, `Scene.TryGetSingletonEntity<T>(out var e)`.

## Transforms

An entity has a `Transform2D` or a `Transform3D`, never both, and UI entities have a `RectTransform` instead. The properties `Transform2D` and `Transform3D` on a script return null when the component is absent; they never add one. `Transform` is an older alias for `Transform2D`.

| | 2D (`Transform2D`) | 3D (`Transform3D`) |
|---|---|---|
| World position | `WorldPosition` (get, set); `Position` is the same | `WorldPosition` (get only); set with `transform.SetWorldPosition(p)` |
| Local position | `LocalPosition` | `LocalPosition`; `Position` is the same (local!) |
| Rotation | `Rotation` and `LocalRotation` in **degrees** | `Rotation` local Euler **degrees**; `LocalRotation`, `WorldRotation` quaternions |
| Scale | `Scale`, `LocalScale` | `Scale` (local) |
| Directions | `Up`, `Down`, `Left`, `Right` | `Forward` (−Z), `Right`, `Up` |

`Position` means world in 2D and local in 3D. Write `WorldPosition` and `LocalPosition` to make the intent explicit.

3D helpers are extension methods in `TransformUtility`: `Translate(v, Space.Local)`, `Rotate(euler)`, `RotateAround(pivot, axis, degrees)`, `TransformPoint`, `TransformDirection`, `SetWorldPosition`, `TrySetWorldPose`, `FaceTowards3D(target, degreesPerSecond, dt)`. For 2D: `TransformUtility.Face2D(transform, target)`, `LookAt2D`, `DirectionTo2D`.

Mirror a sprite with `SpriteRenderer.FlipX`, not with a negative scale.

## Rotation units

| Where | Unit |
|---|---|
| `Transform2D.Rotation`, `LocalRotation`, `NativeTransform2D.LocalRotation` | degrees |
| `Instantiate2D`, `Create2D` | degrees |
| `Transform3D.Rotation`, `Instantiate3D`, `Create3D` | Euler degrees |
| Older `Create(name, Vector3, rotation)` | radians |
| Older `Instantiate(source, Vector3, rotation)` | degrees |
| Scene and prefab JSON, 2D rotation | radians |
| `Mathf.Sin`, `Cos`, `Atan2` | radians (`Mathf.ToRadians(deg)`, `Mathf.ToDegrees(rad)`, or `Mathf.Deg2Rad`/`Rad2Deg`) |
| `Rigidbody2D.AngularVelocity`, joint motor speeds, `Rigidbody3D.AngularVelocity` | radians per second |

Use the `2D` and `3D` suffixed methods in new code.

## Spawning and destroying

```csharp
using Funke;

public class Shooter : EntityScript
{
    public Entity? BulletPrefab;     // assign the prefab asset in the Inspector
    public float Speed = 12f;

    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.Space) || BulletPrefab == null || Transform2D == null) return;

        Entity bullet = Instantiate2D(BulletPrefab, Transform2D.WorldPosition, Transform2D.Rotation);
        if (bullet.TryGetComponent<Rigidbody2D>(out var body))
            body.LinearVelocity = Transform2D.Right * Speed;
        bullet.Destroy(3f);          // delayed destroy
    }
}
```

- `Instantiate2D(source, localPosition, localRotationDegrees, parent)` and `Instantiate3D(source, localPosition, localEulerDegrees, parent)` take **local** values; without a parent, local equals world. The source must have the matching transform. An invalid source returns `Entity.Invalid`.
- `Create2D(name, …)` and `Create3D(name, …)` make an empty entity with a transform. `Entity.CreateWith<T1, T2>()` creates one with components.
- A spawned script is usable at once: `bullet.GetComponent<Bullet>()` works on the next line.
- `Destroy()` takes effect at the end of the frame's processing; do not use the entity afterwards. Runtime entities vanish on scene reload.
- For thousands of spawns per frame use a pool or an `EntityCommandBuffer` (`funke-script-queries-and-jobs`).

## Your own components

A class component is Inspector-editable data without callbacks:

```csharp
using Funke;

public class Health : Component
{
    public int Max = 10;
    public int Current = 10;
}
```

A struct component lives in engine storage and can be iterated with `QueryRef` and jobs. Allowed fields: `bool`, integer types, `float`, `double`, enums and structs made of those (`Vector2`, `Vector3`).

```csharp
using System.Runtime.InteropServices;
using Funke;
using Funke.Components;

[StructLayout(LayoutKind.Sequential)]
public struct Velocity : IComponent
{
    public Vector2 Value;
    public float Drag;
}

public class UsesVelocity : EntityScript
{
    public override void OnStart()
    {
        AddNativeComponent<Velocity>();
        ref Velocity v = ref GetRefOrThrow<Velocity>();   // writes go straight to storage
        v.Value = new Vector2(1f, 0f);
    }
}
```

Struct data is saved as raw bytes: only append fields to a struct that saved scenes already use. A `ref` to a struct component is valid until the next structural change (any entity created or destroyed, any component added or removed); get it again each frame.

## Colours

`SpriteRenderer.Color`, `TextRenderer.Color`, `Image.Color` and `Camera2D.ClearColor` are `Vector4`; `MeshRenderer.Color` and the light colours are `Color`. The two convert implicitly, so `sprite.Color = Color.Red;` compiles. `Color.FromHex("#3A7BD5")` parses hex.

Reference: `Github-Docs/Documentation/Scripting/Scripting.md` (Explicit transforms and spawning), `Scripting/Component-Access-Lifetimes.md`, examples in `Examples/CSharpScripting/`.
