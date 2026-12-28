---
title: Many entities
group: Going further
order: 30
summary: Queries for hundreds, native components for thousands, and jobs for tens of thousands of entities.
---
A script on every entity is the right choice for most games. When thousands of things move each frame, handle them together.

| Entities per frame | Use |
|---|---|
| a few | `EntityScript.OnUpdate` |
| hundreds | a `SceneSystem` with `Scene.Query<T>()` |
| thousands | `Scene.QueryRef<T>()` on native components |
| tens of thousands | an `IJobQuery` with `Scene.ScheduleParallel` |

Measure first. The **Profiler** in the editor shows where the time goes.

## Queries

`Scene.Query<T>()` gives you the same component objects as `GetComponent<T>()`.

```csharp FacingSystem.cs
using Funke;

public class FacingSystem : SceneSystem
{
    public override void OnUpdate()
    {
        foreach (var (entity, body, sprite) in Scene.Query<Rigidbody2D, SpriteRenderer>().WithEntity())
        {
            if (Mathf.Abs(body.LinearVelocity.X) > 0.1f)
                sprite.FlipX = body.LinearVelocity.X < 0f;
        }
    }
}
```

`.With<T>()` and `.Without<T>()` narrow the search without fetching the component.

## Working in the engine's memory

`Scene.QueryRef<T>()` hands out references straight into the engine's storage. It works for your own `IComponent` structs and for the built-in views in `Funke.Native`, such as `NativeTransform2D`.

```csharp DriftSystem.cs
using Funke;
using Funke.Components;
using Funke.Native;

public struct Drift : IComponent
{
    public Vector2 Velocity;
}

public class DriftSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (transform, drift) in Scene.QueryRef<NativeTransform2D>().Readonly<Drift>())
            transform.Value.LocalPosition += drift.Value.Velocity * dt;
    }
}
```

## Creating and destroying

Never create or destroy entities, or add and remove components, inside a query loop. Write the changes into an `EntityCommandBuffer` and play it back afterwards:

```csharp LifetimeSystem.cs
using Funke;
using Funke.Components;

public struct Lifetime : IComponent
{
    public float Seconds;
}

public class LifetimeSystem : SceneSystem
{
    private readonly EntityCommandBuffer commands = new();

    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (entity, life) in Scene.QueryRef<Lifetime>().WithEntity())
        {
            life.Value.Seconds -= dt;
            if (life.Value.Seconds <= 0f) commands.Destroy(entity);
        }

        commands.Playback();
        commands.Clear();       // Playback keeps the commands
    }

    public override void OnDestroy() => commands.Dispose();
}
```

## Jobs

A job runs on several processor cores. An `IJobQuery` names its components in the parameters of `Execute`: `ref` to change one, `in` to read it.

```csharp OrbitSystem.cs
using Funke;
using Funke.Components;
using Funke.Jobs;
using Funke.Native;

public struct Orbit : IComponent
{
    public float Radius;
    public float Speed;
    public float Angle;
}

public class OrbitSystem : SceneSystem
{
    private struct Move : IJobQuery
    {
        public float DeltaTime;

        public void Execute(ref NativeTransform2D transform, ref Orbit orbit)
        {
            orbit.Angle += orbit.Speed * DeltaTime;
            transform.LocalPosition = new Vector2(Mathf.Cos(orbit.Angle), Mathf.Sin(orbit.Angle)) * orbit.Radius;
        }
    }

    public override void OnUpdate()
        => Scene.ScheduleParallel(new Move { DeltaTime = Time.DeltaTime }).Complete();
}
```

Inside a job:

- use only the components in the parameters and values you copied into the struct
- do not create or destroy entities, touch assets or read `Input`
- add up results with an `AtomicInt` or a `ParallelReducer<T>`, never in a normal field

`Complete()` waits for the job. If you have other work in the meantime, keep the `JobHandle` and complete it later in the same frame.

For work that is not about entities, `Job.ParallelFor(length, i => …)` splits a loop. Containers in `Funke.Collections.Native`, such as `NativeArray<T>`, hold data for jobs without the garbage collector. Dispose of them yourself.

## Limits

In web builds C# jobs run one after another on the main thread. On phones C# is slower than on a desktop. If a loop must be fast there, write it as a [native C++ script](../../../Github-Docs/Documentation/Scripting/Scripting.md).

The [swarm example](../examples/swarm.md) puts the pieces together. The manual describes [the entity system](../../../Github-Docs/Documentation/Engine-Core/ECS.md) and [the job system](../../../Github-Docs/Documentation/Engine-Core/Job-System.md).
