---
name: funke-script-queries-and-jobs
description: "Process many entities in Funke C#: managed scene queries, zero-copy QueryRef over native component structs, EntityCommandBuffer for structural changes, IJobQuery and the job system, batch physics calls and native collections. Use when a system iterates entities, when per-entity OnUpdate scripts get slow, or when code crashes or misbehaves after creating or destroying entities inside a loop."
---

# Queries, command buffers and jobs

Pick the cheapest tool that fits. When even jobs are not enough, or the target includes phones or the web, move the loop to C++ (`funke-native-performance`).

| Entities per frame | Tool |
|---|---|
| a few | `EntityScript.OnUpdate` |
| hundreds | `SceneSystem` with `Scene.Query<T>()` |
| thousands | `Scene.QueryRef<T>()` on native structs |
| tens of thousands | `IJobQuery` with `Scene.ScheduleParallel` |
| more, or math-heavy, or mobile and web | a native C++ `SceneSystem` |

## Managed query

Yields wrapper components. Convenient, with an allocation and a native call per access.

```csharp
using Funke;

public class FadeSystem : SceneSystem
{
    public override void OnUpdate()
    {
        foreach (var sprite in Scene.Query<SpriteRenderer>())
            sprite.Color = Color.White;

        foreach (var (entity, body, sprite) in Scene.Query<Rigidbody2D, SpriteRenderer>().WithEntity())
            sprite.FlipX = body.LinearVelocity.X < 0f;
    }
}
```

Filters: `.With<T>()`, `.Without<T>()`. Up to eight component types.

## QueryRef

Gives a `ref` into engine storage for unmanaged `IComponent` structs: your own struct components and the built-in views in `Funke.Native` (`NativeTransform2D`, `NativeTransform3D`, `NativeSpriteRenderer`, `NativeMeshRenderer2D`, `NativeMeshRenderer`, `NativeSkinnedMeshRenderer`, `NativeCamera3D`, the three light structs, `NativeCharacterController3D`, `NativeAnimator`, `NativePhysicsLayer`, `NativeRectTransform`, `NativeImage`). There is no native struct for rigid bodies, colliders, audio sources, text or particles; use wrappers or the batch physics calls for those. `NativeTransform2D.Position/Rotation/Scale` are world values and respect the parent like `Transform2D` (since 2026-12-16); `NativeTransform3D` exposes only local values for writing.

```csharp
using Funke;
using Funke.Components;
using Funke.Native;

public struct Drift : IComponent { public Vector2 Velocity; }

public class DriftSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (transform, drift) in Scene.QueryRef<NativeTransform2D>().Readonly<Drift>())
            transform.Value.LocalPosition += drift.Value.Velocity * dt;

        foreach (ref NativeTransform2D t in Scene.QueryRef<NativeTransform2D>().With<Drift>())
            t.LocalRotation += 90f * dt;      // degrees
    }
}
```

- `QueryRef<A, B>()` gives write access to all listed types; `.Readonly<R>()` adds one read-only type. Add `.WithEntity()` to receive an `EntityRef` as the first element.
- Filters: `.With<T>()`, `.Without<T>()`, `.EnabledOnly()`, `.IncludeDisabled()`, `.DisabledOnly()`.
- Writes to native structs skip the clamping the wrapper properties do.

## Structural changes

**Never create or destroy entities, or add or remove components, while a query is being iterated.** The engine rejects the change and the loop may see stale data. Collect first and change afterwards, or record the changes in a command buffer:

```csharp
using Funke;
using Funke.Components;
using Funke.Native;

public struct Lifetime : IComponent { public float Seconds; }

public class LifetimeSystem : SceneSystem
{
    private readonly EntityCommandBuffer m_Ecb = new();

    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (entity, life) in Scene.QueryRef<Lifetime>().WithEntity())
        {
            life.Value.Seconds -= dt;
            if (life.Value.Seconds <= 0f) m_Ecb.Destroy(entity);
        }
        m_Ecb.Playback();   // main thread, after the loop
        m_Ecb.Clear();      // Playback does not clear
    }

    public override void OnDestroy() => m_Ecb.Dispose();
}
```

The buffer supports `Create`, `CreateWith<T…>`, `CreateEntitiesWith<T…>(count, refs)`, `Instantiate(prefab)`, `Destroy`, `SetEnabled`, `AddComponent<T>` and `RemoveComponent<T>` for struct components. `entity.ToCommandBufferRef()` turns a live `Entity` into an `EntityRef`. After playback, `GetCreatedEntity(index)` returns what was created.

## Jobs

```csharp
using Funke;
using Funke.Components;
using Funke.Jobs;
using Funke.Native;

public struct Swarm : IComponent { public Vector3 Velocity; }

public class SwarmSystem : SceneSystem
{
    private struct Move : IJobQuery
    {
        public float Dt;
        public void Execute(ref NativeTransform3D t, ref Swarm s)
        {
            t.Position += s.Velocity * Dt;
            if (t.Position.Y < 0f) s.Velocity = new Vector3(s.Velocity.X, -s.Velocity.Y, s.Velocity.Z);
        }
    }

    public override void OnUpdate()
        => Scene.ScheduleParallel(new Move { Dt = Time.DeltaTime }, batchSize: 512).Complete();
}
```

- An `IJobQuery` struct has an `Execute` method whose `ref` and `in` parameters name the components. Attributes `[WithAll(typeof(X))]`, `[WithoutAll(typeof(X))]` and `[EnabledFilter(EnableMode.EnabledOnly)]` filter it. `Scene.Schedule(job)` runs it on one worker, `ScheduleParallel` on many.
- Index-based work: `Job.ScheduleParallelFor(length, i => …)`, `Job.ParallelFor(length, i => …)` (blocking), or structs implementing `IJob`, `IJobFor`, `IJobParallelFor`.
- A `JobHandle` has `Complete()`, `IsComplete`, `IsFaulted`, `Exception`, can be awaited, and can be a dependency of another job. Complete query jobs before the frame ends and before any structural change.
- Inside a job: no entity creation or destruction, no wrapper components, no `Scene`, no assets, no `Log` flood. Record structural changes through `EntityCommandBuffer.AsParallelWriter()` and play back on the main thread.
- Shared results use `AtomicInt`, `AtomicFloat`, … or a `ParallelReducer<T>` (`ParallelReducer.SumFloat()`), never a plain field. Random numbers in jobs: `JobContext.GetRng()` or `ParallelRandom`.
- `JobSystem.IsParallel` is false where no worker threads exist: always in Web builds of C# games. Jobs then finish inside `Schedule`, on the calling thread; code that uses handles and dependencies still works, but long work blocks the frame. Check the property, not the platform.

## Batch physics

For many bodies, one call beats a wrapper per body: `Physics2D.GetPositionsAndVelocities(entities, positions, velocities)`, `GetPositions`, `GetLinearVelocities`, `SetLinearVelocities`, `ApplyImpulses`, `ApplyForces`, and the same on `Physics3D` (plus `AddForces`, angular velocities). They take `ReadOnlySpan<Entity>` or body ids and spans you own, and run on the main thread only.

## Native collections

`Funke.Collections.Native` has unmanaged containers for job data: `NativeArray<T>`, `NativeList<T>`, `NativeQueue<T>`, `NativeStack<T>`, `NativeDeque<T>`, `NativeHashset<T>`, `NativeDictionary<K, V>`, `NativePriorityQueue<T>`, `NativeBitArray`. They allocate outside the garbage collector: call `Dispose()`.

## Habits for large counts

- Pool entities instead of creating and destroying them each frame.
- Keep `SortingOrder` constant per kind; changing it every frame forces a re-sort.
- No allocation in the loop: no LINQ, no closures, no `new` of classes, no string building.
- Warm up before timing C#: the first calls run unoptimized code.

Reference: `Github-Docs/Documentation/Engine-Core/ECS.md`, `Engine-Core/Job-System.md`, `Scripting/Component-Access-Lifetimes.md`.
