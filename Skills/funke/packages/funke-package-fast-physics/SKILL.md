---
name: funke-package-fast-physics
description: "Use the Funke.Physics package from C#: FastBody2D, FastBoxCollider2D and FastCircleCollider2D for thousands of simple 2D bodies without rotation, and the FastPhysics2D raycast and overlap queries. Use when a 2D game has many bullets, pickups, crowd members or falling blocks and Box2D bodies are too heavy, to decide between fast bodies and Rigidbody2D, and when fast bodies do not move or queries miss them."
---

# Funke.Physics (fast 2D bodies)

## Install and state

- Not published. Source version 1.0.0 in the Funke-PackageRegistry repository, `packages/Funke.Physics/`. Install the folder from disk (`funke-packages-guide`) and tell the user that the game depends on an unpublished package.
- Two layers: `native` (C++, compiled against the installed engine, needs the C++ toolchain) and `csharp`. Installing enables the module `Funke.2D`.
- Namespace `Funke.Physics`, the same namespace as the engine's `Physics2D` queries. The types here all start with `Fast`.
- It is not the module `Funke.Physics2D`. That module is Box2D with `Rigidbody2D` (`funke-script-physics`). Both run next to each other in one scene, but a fast body and a Box2D body never collide with each other.

## When to use which

| Need | Use |
|---|---|
| Rotation, joints, polygons, triggers, layers, continuous collision | `Rigidbody2D` (module `Funke.Physics2D`) |
| Very many simple boxes and circles that only translate | `FastBody2D` |
| Tens of thousands of entities with custom rules | a native system, see `funke-native-performance` |

## Components

Editor names: Fast Body 2D, Fast Box Collider 2D, Fast Circle Collider 2D. Serialized names in scenes: `FastBody2D`, `FastBoxCollider2D`, `FastCircleCollider2D`.

| Type | Members |
|---|---|
| `FastBody2D : Component` | `BodyType` (`FastBodyType.Static`, `Dynamic`, `Kinematic`), `Mass`, `UseGravity`, `BoundaryCheck`, `Velocity` (`Vector2`) |
| `FastBoxCollider2D : Component` | `HalfExtents` (`Vector2`, multiplied by the `Transform2D` scale) |
| `FastCircleCollider2D : Component` | `Radius` (multiplied by the larger of the absolute X and Y scale) |

- A body uses one collider. With both collider components on one entity, the one added first is used.
- A collider without a `FastBody2D` is not simulated and is never hit by queries.
- The world steps at the physics fixed step, together with Box2D. Gravity is (0, -9.81). `BoundaryCheck` keeps a body inside plus or minus 1000 units.
- Collisions reach scripts through the normal `OnCollisionEnter2D`, `OnCollisionStay2D` and `OnCollisionExit2D` callbacks.

## Queries

`FastPhysics2D` is a static class and only sees fast bodies. It mirrors the shape of `Physics2D`.

| Call | Returns |
|---|---|
| `Raycast(Vector2 origin, Vector2 direction, float maxDistance = Mathf.Infinity)` | `RaycastHit2D` with `Hit`, `Entity`, `Point`, `Normal`, `Distance` |
| `RaycastCheck(origin, direction, maxDistance)` | `bool` |
| `OverlapCircle(origin, radius)`, `OverlapBox(origin, size, rotation = 0)`, `OverlapPolygon(origin, params float[] points)`, `ContainsPoint(point)` | first `Entity?` |
| `OverlapCircleAll`, `OverlapBoxAll`, `OverlapPolygonAll`, `ContainsPointAll` | `Entity[]` (allocates) |
| `OverlapCircleCheck`, `OverlapBoxCheck`, `OverlapPolygonCheck`, `ContainsPointCheck` | `bool` |
| `MaxPolygonVertices` | 8 |

`OverlapBox` takes the full width and height. `OverlapPolygon` takes x, y pairs of a convex polygon relative to `origin`.

## Example

```csharp
using Funke;
using Funke.Physics;

public class Bullet : EntityScript
{
    public float Speed = 12f;
    public float Lifetime = 3f;
    public float HitRadius = 0.15f;

    private FastBody2D? m_Body;
    private float m_Age;

    public override void OnStart()
    {
        m_Body = GetComponent<FastBody2D>();
        if (m_Body == null) return;
        m_Body.BodyType = FastBodyType.Kinematic;
        m_Body.UseGravity = false;
        m_Body.Velocity = Vector2.Right * Speed;
    }

    public override void OnFixedUpdate()
    {
        m_Age += Time.FixedDeltaTime;
        if (m_Age > Lifetime || Transform2D == null) { Entity.Destroy(); return; }

        foreach (Entity other in FastPhysics2D.OverlapCircleAll(Transform2D.WorldPosition, HitRadius))
        {
            if (other == Entity) continue;
            other.Destroy();
            Entity.Destroy();
            return;
        }
    }

    public override void OnCollisionEnter2D(Collision2D collision) => Log.Info("hit " + collision.Other.Name);
}
```

## Rules

- Always test `hit.Hit` before using a `RaycastHit2D`. A zero direction or a non-positive `maxDistance` returns no hit.
- Move bodies through `Velocity`. Fast bodies do not rotate; the entity rotation is ignored by the solver.
- Never put fast components and Box2D components (`Rigidbody2D`, `BoxCollider2D`, ...) on the same entity. The package declares them as conflicting.
- Queries run on the main thread only.
- Fast bodies are invisible to `Physics2D.Raycast` and the other `Physics2D` queries, and Box2D bodies are invisible to `FastPhysics2D`. A game that mixes both must query both.
- The `...All` queries allocate an array per call. Prefer `...Check` or the single-result calls in hot paths.
- Scenes saved with the former built-in components of the same names load unchanged once the package is installed.

## Limits

- No rotation, no angular velocity, no joints, no polygon or capsule colliders.
- No trigger or sensor flag, no collision layers or masks, no continuous collision in the C# API.
- No friction, bounciness, damping or gravity scale exposed to C#; only the members in the table.
- No forces or impulses; set `Velocity`.
- 2D only. There is no fast 3D variant.
- Not verified here on Android, iOS or Web.

Source: Funke-PackageRegistry repository, `packages/Funke.Physics/` (`README.md`, `Source/FastPhysicsComponents.cs`, `Source/FastPhysics2D.cs`, `Library/` for the C++ library).
