# Funke.Scene
> A loaded or loadable scene: the entry point for entity queries, singleton lookup and scene systems.

In a [[SceneSystem]] the `Scene` property is the scene the system runs in. Use `Query` to walk entities with given components, `QueryRef` (see [[SceneQueryRefExtensions]]) to edit unmanaged component data in place, and [[JobQueryExtensions]] to do that on worker threads.

A singleton is a component that you expect exactly once in the scene, for example a game settings component. Singleton lookups also find disabled entities, unlike `Query`, which skips them by default.

```csharp Fade out every sprite and toggle another system
using Funke;

public class DebrisSystem : SceneSystem { }

public class FadeSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float step = Time.DeltaTime * 0.5f;
        foreach (SpriteRenderer sprite in Scene.Query<SpriteRenderer>())
        {
            Vector4 color = sprite.Color;
            color.W = Mathf.Max(0f, color.W - step);
            sprite.Color = color;
        }

        if (Scene.EntityCount > 500 && Scene.IsSystemEnabled<DebrisSystem>())
            Scene.DisableSystem<DebrisSystem>();
    }
}
```

## Members
- `Name`: Name of the scene. Empty for a `Scene` object that was never bound to a scene; its queries then return nothing.
- `Path`: Path of the `.scene` asset, or an empty string when the scene has no asset.
- `IsLoaded`: Whether a scene with this name is currently loaded.
- `EntityCount`: Number of entities in the scene, or 0 when it is not loaded.
- `Query`: Returns a query over entities that have all the listed components. Only enabled entities are included by default.
- `GetSingleton`: Returns the component, or null with a logged error when missing. With several matches it warns and returns the first.
- `GetSingletonEntity`: Returns the entity holding the component, or null with a logged error when missing. Warns when there are several.
- `TryGetSingleton`: Returns false without logging when no entity has the component. With several matches you get the first, silently.
- `TryGetSingletonEntity`: Like `TryGetSingleton`, but returns the entity.
- `EnableSystem`: Enables the scene system of type `T`. Returns false when the change could not be applied.
- `DisableSystem`: Disables the scene system of type `T`. Returns false when the change could not be applied.
- `IsSystemEnabled`: Whether the scene system of type `T` is present and enabled.

# Funke.QueryBuilder
> A filterable query over entities with one to eight component types, returned by `Scene.Query`.

This page stands for `QueryBuilder<T1>` up to `QueryBuilder<T1, ..., T8>`. Iterating it yields the components themselves: one object for one type, a tuple for several. The types are component wrappers such as [[SpriteRenderer]] or [[Rigidbody2D]].

Each step returns the builder, so calls chain. The list of matching entities is taken when the loop starts, and entities that lost a component by the time they are reached are skipped. The code analyzer still warns when you create or destroy entities inside the loop, so collect them and change them afterwards. Every entity costs native calls and wrapper allocations. For thousands of entities use `QueryRef` instead ([[SceneQueryRefExtensions]]).

```csharp Push all moving bodies that are not players
using Funke;

public class WindSystem : SceneSystem
{
    public override void OnFixedUpdate()
    {
        var bodies = Scene.Query<Rigidbody2D, SpriteRenderer>()
            .Without<Camera2D>()
            .WithCondition<Rigidbody2D>(body => body.LinearVelocity.Y < 0f);

        foreach (var (body, sprite) in bodies)
        {
            body.LinearVelocity += new Vector2(2f * Time.FixedDeltaTime, 0f);
            sprite.FlipX = body.LinearVelocity.X < 0f;
        }
    }
}
```

## Members
- `Without`: Excludes entities that have any of the listed components.
- `With`: Requires further components without returning them in the loop.
- `EnabledOnly`: Matches only enabled entities. This is the default.
- `DisabledOnly`: Matches only disabled entities.
- `IncludeDisabled`: Matches enabled and disabled entities.
- `WithCondition`: Keeps entities for which the predicate on a component returns true. With several types, name it: `WithCondition<Rigidbody2D>(...)`.
- `WithEntity`: Returns an [[EntityQueryResult]] whose loop also yields the [[Entity]] as first element.

# Funke.EntityQueryResult
> A query that yields the entity together with its components, returned by `WithEntity()` on a [[QueryBuilder]].

This page stands for the versions with one to eight component types. Loop over it with tuple syntax: `foreach (var (entity, body) in ...)`. It keeps the filters that were set on the builder, so add filters before calling `WithEntity()`.

```csharp Destroy sprites that fell below the floor
using System.Collections.Generic;
using Funke;

public class KillFloorSystem : SceneSystem
{
    public override void OnUpdate()
    {
        var fallen = new List<Entity>();
        foreach (var (entity, sprite) in Scene.Query<SpriteRenderer>().WithEntity())
        {
            if (entity.Transform2D is { } transform && transform.Position.Y < -20f)
                fallen.Add(entity);
        }

        foreach (Entity entity in fallen)
            entity.Destroy();
    }
}
```

# Funke.SceneQueryRefExtensions
> Adds `Scene.QueryRef`, which loops over unmanaged component data in place.

`QueryRef` hands you a `ref` straight into engine memory, so there are no wrapper objects and no native call per access. The types must be unmanaged [[IComponent]] structs: your own, or the views in `Funke.Native` such as [[NativeTransform2D]]. You can list up to eight types; all are writable.

Do not create or destroy entities, or add or remove components, while the loop runs. The engine rejects such changes. Record them in an [[EntityCommandBuffer]] and play it back after the loop. Call it on the scene (main) thread, and never keep a `ref` beyond the loop.

```csharp Move entities by a custom velocity component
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
            t.LocalRotation += 90f * dt;
    }
}
```

# Funke.QueryRefBuilder
> A filterable in-place query over unmanaged components, returned by `Scene.QueryRef`.

This page stands for the builders with one to eight component types, including the one-write, one-read-only variant. With one type the loop variable is `ref T`. With several, deconstruct each row into [[Ref<T>]] values (and [[RefRO<T>]] for read-only) and use `.Value`, or take the row and use `W1`, `W2`, and so on.

Only enabled entities are matched by default. Writing to transform views marks them changed, so use `Readonly` where you only read. See [[SceneQueryRefExtensions]] for the lifetime rules, and call `WithEntity()` when you need to know which entity a row belongs to.

```csharp Integrate gravity on custom particles
using Funke;
using Funke.Components;
using Funke.Native;

public struct Falling : IComponent { public float Speed; }
public struct Grounded : IComponent { public byte Unused; }

public class FallSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        var query = Scene.QueryRef<NativeTransform2D, Falling>().Without<Grounded>();

        foreach (var (transform, falling) in query)
        {
            falling.Value.Speed += 9.81f * dt;
            Vector2 position = transform.Value.Position;
            position.Y -= falling.Value.Speed * dt;
            transform.Value.Position = position;
        }
    }
}
```

## Members
- `Without`: Excludes entities that have the component `T`.
- `With`: Requires the component `T` without returning it.
- `EnabledOnly`: Matches only enabled entities. This is the default.
- `IncludeDisabled`: Matches enabled and disabled entities.
- `DisabledOnly`: Matches only disabled entities.
- `Readonly`: Adds one read-only component to a query with one writable component. Not available with two or more writable types.

# Funke.QueryRefEntityBuilder
> An in-place query that also yields an [[EntityRef]] per row, returned by `WithEntity()`.

This page stands for the versions with one to eight component types. Deconstruct each row as `(entity, a, b, ...)`. The `EntityRef` is meant for an [[EntityCommandBuffer]]; `entity.Entity` gives the full [[Entity]]. Set `Without`, `With` and enabled filters before calling `WithEntity()`.

```csharp Destroy expired entities after the loop
using Funke;
using Funke.Components;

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
        m_Ecb.Playback();
        m_Ecb.Clear();
    }

    public override void OnDestroy() => m_Ecb.Dispose();
}
```

# Funke.QueryRefWithEntityExtensions
> Provides `WithEntity()` for every `QueryRef` builder.

You do not call this class by name. See [[QueryRefEntityBuilder]].

## Members
- `WithEntity`: Turns a `QueryRef` builder into one whose rows also carry the [[EntityRef]]. Filters already set are kept.

# Funke.Components.IComponent
> Marker interface for unmanaged component structs that live in the engine's entity storage.

Declare a struct with plain value fields and implement `IComponent` to get your own component type. It is registered when your scripts load. Use it with `Scene.QueryRef`, [[IJobQuery]] and [[EntityCommandBuffer]], which give you fast access without wrapper objects.

The struct must use sequential layout, which is the C# default for structs. It cannot hold references such as strings, arrays or classes. `default(T)` zeroes all fields; field initializers run only when a parameterless constructor runs.

```csharp Define a component and add it to a live entity
using Funke;
using Funke.Components;

public struct Health : IComponent
{
    public float Current;
    public float Max;
}

public class HealthSetup : EntityScript
{
    public override void OnStart()
    {
        using var ecb = new EntityCommandBuffer();
        var health = new Health { Current = 100f, Max = 100f };
        ecb.AddComponent(Entity, in health);
        ecb.Playback();
    }
}
```

# Funke.Components.Ref<T>
>+ A writable reference to one component in a `QueryRef` row.

Change data through `Value`. Assigning `Value` to a normal local copies the struct; use `ref var v = ref item.Value;` to keep writing to the engine. It is invalid after structural changes and nothing checks that.

# Funke.Components.RefRO<T>
>+ A read-only reference to one component in a `QueryRef` row, produced by `Readonly<T>()`.

Borrow with `ref readonly var v = ref item.Value;` to avoid a copy. It is invalid after structural changes and nothing checks that.

# Funke.Components.TextureHandle
> Runtime handle of a loaded texture, stored in [[NativeSpriteRenderer]] and resolved by the engine.

Scripts normally never create or change one. Do not write it; set the texture through [[SpriteRenderer]] instead.

## Members
- `Index`: Slot of the texture in the engine's texture table.
- `Generation`: Counter that tells reused slots apart.
- `InvalidIndex`: Index value that means no texture (65535).
- `IsValid`: Whether `Index` differs from `InvalidIndex`.

# Funke.EntityCommandBuffer
> Records creation, destruction and component changes, then applies them all at once on the main thread.

Use it to change the set of entities or components while you iterate, to create many entities in one batch, or to record changes from jobs through `AsParallelWriter()`. Recording does not touch the scene; `Playback()` does. Components must be unmanaged [[IComponent]] structs, such as your own or the `Funke.Native` views.

`Playback()` applies the batch to the scene of the running script and returns the number of recorded creations, so a batch that only changes existing entities returns 0. It does not empty the buffer: call `Clear()` before recording again, or the commands run twice. References to live entities that are already gone are skipped. Prefabs that have behaviour scripts cannot be spawned through a command buffer and make `Playback()` throw; use `Entity.Instantiate` for those.

```csharp Spawn a ring of sprites in one batch
using System;
using Funke;
using Funke.Native;

public class RingSpawner : EntityScript
{
    public int Count = 64;

    public override void OnStart()
    {
        using var ecb = new EntityCommandBuffer();
        for (int i = 0; i < Count; i++)
        {
            float angle = i * MathF.Tau / Count;
            EntityRef e = ecb.CreateWith<NativeTransform2D, NativeSpriteRenderer>();
            var at = new Vector2(MathF.Cos(angle), MathF.Sin(angle)) * 5f;
            ecb.AddComponent(e, NativeTransform2D.FromPosition(at));
        }
        int created = ecb.Playback();
        Log.Info($"Created {created} entities");
    }
}
```

```csharp Spawn a prefab and move its root
using Funke;
using Funke.Native;

public class CoinDropper : EntityScript
{
    public Entity? CoinPrefab;

    public override void OnUpdate()
    {
        if (CoinPrefab is null || !Input.GetKeyDown(KeyCode.Space)) return;

        using var ecb = new EntityCommandBuffer();
        EntityRef coin = ecb.Instantiate(CoinPrefab);
        // Replaces the whole transform of the prefab root, scale included.
        ecb.AddComponent(coin, NativeTransform2D.FromPosition(new Vector2(0f, 3f)));
        ecb.Playback();

        Entity spawned = ecb.GetCreatedEntity((int)coin.Index);
        Log.Info($"Dropped {spawned.ID}");
    }
}
```

## Members
- `AddComponent`: With `data`, copies it now and adds or replaces the component at playback. Without data, adds engine defaults and keeps an existing component.
- `RemoveComponent`: Removes the component at playback. Removing a component the entity does not have does nothing.
- `CreateWith`: Records a new entity with the listed components at their engine default values.
- `CreateEntitiesWith`: Records `length` entities with the listed components at default values and writes their refs into `output`, which must be large enough.
- `GetCreatedEntity`: Returns the i-th entity created by the last `Playback()`; pass `EntityRef.Index`. Throws if the index is out of range.

# Funke.EntityCommandBuffer.ParallelWriter
>+ Records entity changes from inside parallel jobs.

Get one from [[EntityCommandBuffer.AsParallelWriter]] and copy it into a job. Each thread records into its own list, so no locking is needed. An [[EntityRef]] returned by a writer is only valid on the thread that created it: pass it to another worker and you corrupt the batch or get an exception. Refs to live entities can be shared freely.

All jobs must be finished before you call `Playback()`, `Clear()` or `Dispose()`. Entity creation order in the results is the main recorder first, then the workers in ascending thread ID, so do not rely on a fixed order between runs.

```csharp Create entities from a parallel job
using Funke;
using Funke.Jobs;
using Funke.Native;

public class MassSpawner : EntityScript
{
    private struct Spawn : IJobParallelFor
    {
        public EntityCommandBuffer.ParallelWriter Writer;

        public void Execute(int index)
        {
            EntityRef e = Writer.CreateWith<NativeTransform2D, NativeSpriteRenderer>();
            var at = new Vector2(index % 100 * 0.2f, index / 100 * 0.2f);
            Writer.AddComponent(e, NativeTransform2D.FromPosition(at));
        }
    }

    public override void OnStart()
    {
        using var ecb = new EntityCommandBuffer(64 * 1024);
        var job = new Spawn { Writer = ecb.AsParallelWriter() };
        Job.ScheduleParallelFor(job, length: 5000).Complete();
        ecb.Playback();
    }
}
```

## Members
- `AddComponent`: Records an add on this thread. With `data` it adds or replaces; without data it adds engine defaults.
- `RemoveComponent`: Records a removal at playback.
- `CreateWith`: Records a new entity on this thread with the listed components at default values.
- `CreateEntitiesWith`: Records `length` entities on this thread and writes their thread-local refs into `output`.

# Funke.Collections.Native.NativeArray<T>
> Fixed-length array of unmanaged values in native memory, outside the garbage collector.

Use it for data that jobs read and write, or to avoid garbage from large temporary arrays. All elements start at `default`. **Call `Dispose()` when you are done.** A forgotten array is only freed by its finalizer, at some later time.

A job struct can hold a `NativeArray<T>` in a field. Different jobs or batches may read the same elements, and may write different indices at the same time. Nothing stops two of them writing the same index, so do not. Do not dispose the array before the job has completed.

```csharp Compute distances on worker threads
using Funke;
using Funke.Collections.Native;
using Funke.Jobs;

public class DistanceField : EntityScript
{
    private NativeArray<Vector2> m_Points = null!;
    private NativeArray<float> m_Distances = null!;

    private struct Measure : IJobParallelFor
    {
        public NativeArray<Vector2>.ReadOnly Points;
        public NativeArray<float>.WriteOnly Distances;
        public Vector2 Origin;

        public void Execute(int i) => Distances[i] = (Points[i] - Origin).Length();
    }

    public override void OnStart()
    {
        m_Points = new NativeArray<Vector2>(10000);
        m_Distances = new NativeArray<float>(10000);
        for (int i = 0; i < m_Points.Length; i++)
            m_Points[i] = new Vector2(i % 100, i / 100);
    }

    public override void OnUpdate()
    {
        var job = new Measure
        {
            Points = m_Points.AsReadOnly(),
            Distances = m_Distances.AsWriteOnly(),
            Origin = Input.MousePosition
        };
        Job.ScheduleParallelFor(job, m_Points.Length).Complete();
    }

    public override void OnDestroy()
    {
        m_Points.Dispose();
        m_Distances.Dispose();
    }
}
```

## Members
- `Length`: Number of elements. Throws after `Dispose()`.
- `IsCreated`: Whether memory is allocated and not yet disposed. False for an array of length 0.
- `this[]`: Reference to the element, so you can modify it in place. Throws when the index is out of range.
- `GetUnsafePtr`: Raw pointer to the first element. No bounds checks; invalid after `Dispose()`.
- `CopyFrom`: Copies a managed array in. Its length must equal `Length`.
- `CopyTo`: Copies all elements into a managed array of exactly `Length` elements.
- `Fill`: Sets every element to the value.

# Funke.Collections.Native.NativeArray<T>.ReadOnly
> Read-only view of a [[NativeArray<T>]] for jobs.

Create it with `AsReadOnly()`. It copies no data and owns nothing. It skips the disposal check, so it must not be used after the array is disposed.

## Members
- `Length`: Number of elements.
- `this[]`: Copy of the element. The index is bounds checked.
- `GetUnsafeReadOnlyPtr`: Raw pointer to the data. Do not write through it.

# Funke.Collections.Native.NativeArray<T>.WriteOnly
> Write-only view of a [[NativeArray<T>]] for job output.

Create it with `AsWriteOnly()`. It copies no data and owns nothing. It must not be used after the array is disposed.

## Members
- `Length`: Number of elements.
- `this[]`: Stores a value. The index is bounds checked; there is no getter.
- `GetUnsafeWritePtr`: Raw pointer to the data.

# Funke.Collections.Native.NativeList<T>
> Growable list of unmanaged values in native memory.

Use it like a `List<T>` for unmanaged data. **Call `Dispose()` when you are done.** It is not thread safe: jobs may read it while nobody changes it, but must not add or remove.

The indexer returns a reference. Do not keep it across `Add` or `Reserve`, which can move the memory. Changing the list during `foreach` throws.

```csharp Collect nearby points and remove used ones
using Funke;
using Funke.Collections.Native;

public class Waypoints : EntityScript
{
    private readonly NativeList<Vector2> m_Route = new NativeList<Vector2>(16);

    public override void OnStart()
    {
        for (int i = 0; i < 8; i++)
            m_Route.Add(new Vector2(i * 2f, 0f));
    }

    public override void OnUpdate()
    {
        if (m_Route.Length == 0 || Entity.Transform2D is not { } transform) return;

        Vector2 target = m_Route[0];
        Vector2 delta = target - transform.Position;
        if (delta.Length() < 0.1f)
            m_Route.RemoveAt(0);
        else
            transform.Position += delta * (Time.DeltaTime * 2f);
    }

    public override void OnDestroy() => m_Route.Dispose();
}
```

## Members
- `Length`: Number of elements.
- `Capacity`: Number of elements that fit before the list reallocates.
- `IsCreated`: Whether memory is allocated and not disposed. A list created with capacity 0 reports false until it grows.
- `this[]`: Reference to the element. Throws when the index is out of range.
- `Add`: Appends a value and grows the list when full.
- `Remove`: Removes the first element equal to the value. Returns false when none matches.
- `RemoveAt`: Removes the element and shifts later ones down, which takes time proportional to their number.
- `Reserve`: Grows the capacity to at least `count`. Never shrinks.
- `IndexOf`: Index of the first equal element, or -1.

# Funke.Collections.Native.NativeQueue<T>
> First in, first out queue of unmanaged values in native memory.

Values come out in the order they went in. The queue grows when full. **Call `Dispose()` when you are done.** It is not thread safe, so fill and drain it on one thread.

```csharp Spread spawning over several frames
using Funke;
using Funke.Collections.Native;

public class SpawnQueue : EntityScript
{
    private readonly NativeQueue<Vector2> m_Pending = new NativeQueue<Vector2>(32);

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Space))
        {
            for (int i = 0; i < 20; i++)
                m_Pending.Enqueue(new Vector2(i - 10f, 0f));
        }

        if (m_Pending.TryDequeue(out Vector2 position))
            Entity.Create("Marker", new Vector3(position.X, position.Y, 0f));
    }

    public override void OnDestroy() => m_Pending.Dispose();
}
```

## Members
- `Count`: Number of queued values.
- `Capacity`: Number of values that fit before the queue reallocates.
- `IsCreated`: Whether memory is allocated and not disposed. False for a capacity of 0 until it grows.
- `IsEmpty`: Whether `Count` is 0.
- `Enqueue`: Adds a value at the back.
- `Dequeue`: Removes and returns the front value. Throws when empty.
- `TryDequeue`: Removes the front value into `value`. Returns false when empty.
- `Peek`: Returns the front value without removing it. Throws when empty.
- `TryPeek`: Reads the front value without removing it. Returns false when empty.
- `EnsureCapacity`: Grows the capacity to at least `min`.
- `Clear`: Removes all values and keeps the memory.

# Funke.Collections.Native.NativeStack<T>
> Last in, first out stack of unmanaged values in native memory.

The stack grows when full. **Call `Dispose()` when you are done.** It is not thread safe. With `usePool` set to true the buffer comes from [[NativeMemoryPool]] and goes back there on `Dispose()`, which helps when you create stacks often.

```csharp Flood fill a small grid
using Funke;
using Funke.Collections.Native;

public class FloodFill : EntityScript
{
    public override void OnStart()
    {
        const int size = 32;
        var visited = new bool[size * size];
        using var open = new NativeStack<int>(64, usePool: true);
        open.Push(0);

        while (open.TryPop(out int cell))
        {
            if (visited[cell]) continue;
            visited[cell] = true;

            if (cell % size < size - 1) open.Push(cell + 1);
            if (cell + size < size * size) open.Push(cell + size);
        }
        Log.Info("Fill done");
    }
}
```

## Members
- `Count`: Number of values on the stack.
- `Capacity`: Number of values that fit before the stack reallocates.
- `IsCreated`: Whether memory is allocated and not disposed. False for a capacity of 0 until it grows.
- `Push`: Puts a value on top.
- `Pop`: Removes and returns the top value. Throws when empty.
- `TryPop`: Removes the top value into `value`. Returns false when empty.
- `Peek`: Returns the top value without removing it. Throws when empty.
- `Clear`: Removes all values and keeps the memory.
- `Reserve`: Grows the capacity to at least `minCapacity`.

# Funke.Collections.Native.NativeDeque<T>
> Double-ended queue of unmanaged values: add and remove at both ends.

Use it when you need both queue and stack behaviour, for example a history with a size limit. The capacity is rounded up to a power of two. **Call `Dispose()` when you are done.** It is not thread safe.

```csharp Keep the last positions of a moving entity
using Funke;
using Funke.Collections.Native;

public class Trail : EntityScript
{
    private readonly NativeDeque<Vector2> m_History = new NativeDeque<Vector2>(64);

    public override void OnUpdate()
    {
        if (Entity.Transform2D is not { } transform) return;

        m_History.AddFirst(transform.Position);
        if (m_History.Count > 60)
            m_History.RemoveLast();

        if (Input.GetKeyDown(KeyCode.R))
            transform.Position = m_History.PeekLast();
    }

    public override void OnDestroy() => m_History.Dispose();
}
```

## Members
- `Count`: Number of values.
- `Capacity`: Current buffer size, a power of two.
- `IsCreated`: Whether memory is allocated and not disposed. False for a capacity of 0 until it grows.
- `AddFirst`: Inserts a value at the front.
- `AddLast`: Appends a value at the back.
- `RemoveFirst`: Removes and returns the front value. Throws when empty.
- `RemoveLast`: Removes and returns the back value. Throws when empty.
- `TryRemoveFirst`: Removes the front value into `value`. Returns false when empty.
- `TryRemoveLast`: Removes the back value into `value`. Returns false when empty.
- `PeekFirst`: Returns the front value without removing it. Throws when empty.
- `PeekLast`: Returns the back value without removing it. Throws when empty.
- `Clear`: Removes all values and keeps the memory.
- `EnsureCapacity`: Grows the buffer to hold at least `minCapacity` values.

# Funke.Collections.Native.NativePriorityQueue<T>
> Binary heap that always hands out the smallest item first.

Items are ordered by the comparer you pass, or by their default comparison. So `T` must be comparable (for example implement `IComparable<T>`) if you pass no comparer. To get the largest first, pass a reversed comparer. **Call `Dispose()` when you are done.** It is not thread safe.

```csharp Process events in time order
using System;
using Funke;
using Funke.Collections.Native;

public struct Scheduled : IComparable<Scheduled>
{
    public float Time;
    public int Id;
    public int CompareTo(Scheduled other) => Time.CompareTo(other.Time);
}

public class Scheduler : EntityScript
{
    private readonly NativePriorityQueue<Scheduled> m_Events = new NativePriorityQueue<Scheduled>(16);
    private float m_Clock;

    public override void OnStart()
    {
        m_Events.Enqueue(new Scheduled { Time = 3f, Id = 2 });
        m_Events.Enqueue(new Scheduled { Time = 1f, Id = 1 });
    }

    public override void OnUpdate()
    {
        m_Clock += Time.DeltaTime;
        while (m_Events.Count > 0 && m_Events.Peek().Time <= m_Clock)
            Log.Info($"Event {m_Events.Dequeue().Id}");
    }

    public override void OnDestroy() => m_Events.Dispose();
}
```

## Members
- `Count`: Number of items.
- `Capacity`: Number of items that fit before it reallocates.
- `IsCreated`: Whether memory is allocated and not disposed. False for a capacity of 0 until it grows.
- `Enqueue`: Adds an item in logarithmic time.
- `Dequeue`: Removes and returns the smallest item. Throws when empty. Items that compare equal have no fixed order.
- `TryDequeue`: Removes the smallest item into `value`. Returns false when empty.
- `Peek`: Returns the smallest item without removing it. Throws when empty.
- `Clear`: Removes all items and keeps the memory.
- `Reserve`: Grows the capacity to at least `minCapacity`.

# Funke.Collections.Native.NativeHashset<T>
> Set of unique unmanaged values in native memory.

Use it to test membership quickly. Implement `IEquatable<T>` on your own structs, or pass a comparer. **Call `Dispose()` when you are done.** It is not thread safe for changes. Adding or removing during `foreach` throws.

```csharp Count each visited cell once
using Funke;
using Funke.Collections.Native;

public class Explorer : EntityScript
{
    private readonly NativeHashset<long> m_Visited = new NativeHashset<long>(128);

    public override void OnUpdate()
    {
        if (Entity.Transform2D is not { } transform) return;

        long x = (long)Mathf.Floor(transform.Position.X);
        long y = (long)Mathf.Floor(transform.Position.Y);
        long cell = (x << 32) | (uint)y;

        if (m_Visited.Add(cell))
            Log.Info($"Cells explored: {m_Visited.Count}");
    }

    public override void OnDestroy() => m_Visited.Dispose();
}
```

## Members
- `Count`: Number of values in the set.
- `Capacity`: Number of slots. It is larger than `Count` because the table is kept at most about 70 % full.
- `IsCreated`: Whether memory is allocated and not disposed. False for a capacity of 0 until it grows.
- `Add`: Inserts a value. Returns false when it was already present.
- `Contains`: Whether the value is in the set.
- `Remove`: Removes a value. Returns false when it was not there.
- `Clear`: Removes all values and keeps the memory.
- `EnsureCapacity`: Grows the slot count to at least `min`, rounded up to a power of two.
- `Reset`: Like `Clear`; with `clearMemory` true it also zeroes the stored values.

# Funke.Collections.Native.NativeDictionary<TKey, TValue>
> Hash map from unmanaged keys to unmanaged values in native memory.

Keys must implement `IEquatable<TKey>`. Values are copied in and out: to change a stored struct, read it, modify it and assign it back. **Call `Dispose()` when you are done.** It is not thread safe for changes. Changing it during `foreach`, including overwriting a value, throws.

```csharp Track hit counts per entity ID
using Funke;
using Funke.Collections.Native;

public class HitCounter : EntityScript
{
    private readonly NativeDictionary<ulong, int> m_Hits = new NativeDictionary<ulong, int>(32);

    public void Register(Entity target)
    {
        m_Hits.TryGetValue(target.ID, out int count);
        m_Hits[target.ID] = count + 1;

        if (count + 1 >= 3)
        {
            m_Hits.Remove(target.ID);
            target.Destroy();
        }
    }

    public override void OnDestroy() => m_Hits.Dispose();
}
```

## Members
- `Count`: Number of entries.
- `Capacity`: Number of slots, larger than `Count`.
- `IsCreated`: Whether memory is allocated and not disposed. False for a capacity of 0 until it grows.
- `this[]`: Gets or sets a value. Reading a missing key throws; assigning adds or overwrites.
- `Add`: Adds an entry. Throws when the key already exists.
- `TryAdd`: Adds an entry. Returns false and keeps the old value when the key exists.
- `TryGetValue`: Copies the value for the key. Returns false when missing.
- `ContainsKey`: Whether the key is present.
- `Remove`: Removes the entry. Returns false when the key is missing.
- `Clear`: Removes all entries and keeps the memory.
- `EnsureCapacity`: Grows the slot count to at least `min`, rounded up to a power of two.

# Funke.Collections.Native.NativeBitArray
> Compact array of booleans, one bit each, in native memory.

Eight flags share a byte, so large masks stay small. All bits start cleared. **Call `Dispose()` when you are done.** Do not write it from several threads: neighbouring bits share a byte, so writes to different indices can still overwrite each other.

```csharp Remember which rooms were opened
using Funke;
using Funke.Collections.Native;

public class RoomFlags : EntityScript
{
    private readonly NativeBitArray m_Opened = new NativeBitArray(256);

    public void Open(int room)
    {
        if (m_Opened[room]) return;
        m_Opened.SetBit(room);
        Log.Info($"Room {room} opened");
    }

    public override void OnDestroy() => m_Opened.Dispose();
}
```

## Members
- `Length`: Number of bits.
- `IsCreated`: Whether memory is allocated and not disposed. False for length 0.
- `this[]`: Reads or writes one bit. Throws when the index is out of range.
- `Get`: Returns the bit.
- `Set`: Sets the bit to the value.
- `SetBit`: Sets the bit to true.
- `ClearBit`: Sets the bit to false.
- `Clear`: Sets all bits to false.
- `SetAll`: Sets all bits to the value.
- `GetUnsafePtr`: Raw pointer to the packed bytes, bit 0 in the lowest position of the first byte.

# Funke.Collections.Native.NativeBool
> Eight boolean flags packed into one byte.

A plain struct with no allocation, so nothing to dispose, and it fits in components and job data. `true` converts implicitly to a value with all eight bits set; casting back to `bool` reads bit 0 only.

```csharp Store movement flags in one byte
using Funke;
using Funke.Collections.Native;

public class MoveFlags : EntityScript
{
    private NativeBool m_Flags;

    public override void OnUpdate()
    {
        m_Flags.Set(0, Input.GetKey(KeyCode.Space));
        m_Flags.Set(1, Entity.Transform2D?.Position.Y > 0f);

        if (m_Flags.Get(0) && m_Flags.Get(1))
            Log.Info($"Flags: {m_Flags.ToByte()}");
    }
}
```

## Members
- `Get`: Returns bit `index`, 0 to 7. Other indices throw.
- `Set`: Sets bit `index`, 0 to 7.
- `ToByte`: Returns all eight flags as a byte, bit 0 lowest.
- `FromByte`: Replaces all eight flags with the bits of the byte.

# Funke.Collections.Native.NativeBuffer
> Fixed-length block of raw bytes in native memory.

Use it for binary data you pass to unsafe code. It starts zeroed. **Call `Dispose()` when you are done.** For typed data use [[NativeArray<T>]].

```csharp Copy bytes into native memory
using Funke;
using Funke.Collections.Native;

public class ByteCopy : EntityScript
{
    public override void OnStart()
    {
        byte[] source = { 1, 2, 3, 4 };
        using var buffer = new NativeBuffer(source.Length);
        buffer.CopyFrom(source);
        buffer[0] = 42;

        var result = new byte[buffer.Length];
        buffer.CopyTo(result);
        Log.Info($"First byte: {result[0]}");
    }
}
```

## Members
- `Length`: Size in bytes.
- `IsCreated`: Whether the buffer is not disposed. Also true for length 0.
- `this[]`: Reference to one byte. Throws when the index is out of range.
- `GetUnsafePtr`: Raw pointer to the data. Invalid after `Dispose()`.
- `Fill`: Sets every byte to the value.
- `CopyFrom`: Copies a byte array of exactly `Length` bytes in.
- `CopyTo`: Copies the buffer into a byte array of exactly `Length` bytes.

# Funke.Collections.Native.NativeString
> Null-terminated UTF-16 copy of a string in native memory, for unsafe code.

Use it when native code needs a stable `char*`. The content is fixed after creation. **Call `Dispose()` when you are done.** A `string` converts implicitly to a `NativeString`, which then also needs disposing.

```csharp Get a pointer to a name
using Funke;
using Funke.Collections.Native;

public class NameBuffer : EntityScript
{
    public override unsafe void OnStart()
    {
        using var name = new NativeString("player one");
        char* chars = name.Ptr;

        int spaces = 0;
        for (int i = 0; i < name.Length; i++)
            if (chars[i] == ' ') spaces++;

        Log.Info($"{name} has {spaces} space(s)");
    }
}
```

## Members
- `IsNull`: Whether there is no memory behind it. False for a constructed, undisposed string.
- `Length`: Number of UTF-16 characters without the terminator.
- `Ptr`: Pointer to the first character, followed by a zero character.
- `FromString`: Creates a copy of `s`, or returns null when `s` is null.
- `AsSpan`: View of the characters without copying. Invalid after `Dispose()`.

# Funke.Collections.Native.NativeMemoryPool
> Reuses native memory blocks to avoid repeated allocations.

`Rent` gives you a block, `Return` puts it back for the next caller that needs the same number of bytes. It is thread safe. Pooled memory stays allocated until you call `Clear()`. Rented memory is not zeroed unless you ask for it, and every rented block must be returned or released by you.

```csharp Use a temporary buffer from the pool
using Funke;
using Funke.Collections.Native;

public class Smoothing : EntityScript
{
    public override unsafe void OnStart()
    {
        const int count = 256;
        float* samples = NativeMemoryPool.Rent<float>(count, zeroFill: true);
        try
        {
            for (int i = 0; i < count; i++)
                samples[i] = i % 8;

            float sum = 0f;
            for (int i = 0; i < count; i++)
                sum += samples[i];
            Log.Info($"Average {sum / count}");
        }
        finally
        {
            NativeMemoryPool.Return(samples, count);
        }
    }
}
```

## Members
- `Rent`: Returns memory for `count` values, or null for count 0. Set `zeroFill` to start with zeros.
- `Return`: Puts a block back. Pass the same type and count. Returning a block twice throws.
- `Release`: With `returnToPool` true it behaves like `Return`; otherwise it frees the block.
- `Clear`: Frees all blocks currently held by the pool.

# Funke.Collections.PerformanceTimer
> High-resolution stopwatch as a struct, without allocations.

Use it to measure how long code takes. It is a struct, so copying it copies the measurement; keep it in one field and call methods on that field, not on a `readonly` one.

```csharp Time an expensive setup step
using Funke;
using Funke.Collections;

public class LoadTimer : EntityScript
{
    public override void OnStart()
    {
        PerformanceTimer timer = PerformanceTimer.StartNew();
        for (int i = 0; i < 500; i++)
            Entity.Create($"Item {i}");
        timer.Stop();

        Log.Info($"Created items in {timer.ElapsedSecondsF * 1000f:F1} ms");
    }
}
```

## Members
- `IsRunning`: Whether the timer is currently counting.
- `ElapsedSeconds`: Total measured time in seconds, including the running interval.
- `ElapsedSecondsF`: Same as `ElapsedSeconds` as a `float`.
- `ElapsedRawTicks`: Total in `Stopwatch` ticks, whose length depends on the machine.
- `Start`: Starts or resumes counting. Does nothing when already running.
- `Stop`: Pauses counting and keeps the total.
- `Restart`: Sets the total to zero and starts.
- `Reset`: Stops and sets the total to zero.
- `StartNew`: Creates a timer that is already running.

# Funke.Collections.Range<T>
> A lower and upper bound of a numeric type.

`T` is any number type such as `int` or `float`. Both bounds are inclusive. The constructor and setters throw `ArgumentOutOfRangeException` if `Min` would exceed `Max`, so widen the range in the right order: raise `Max` before raising `Min` above it. A `default(Range<T>)` has both bounds at zero.

```csharp Keep the zoom inside limits
using Funke;
using Funke.Collections;

public class ZoomControl : EntityScript
{
    private Range<float> m_Limits = new Range<float>(2f, 12f);
    private Camera2D? m_Camera;

    public override void OnStart() => m_Camera = Entity.GetComponent<Camera2D>();

    public override void OnUpdate()
    {
        if (m_Camera is null) return;

        float wanted = m_Camera.OrthographicSize - Input.GetScrollWheelDelta();
        m_Camera.OrthographicSize = m_Limits.Clamp(wanted);
    }
}
```

## Members
- `Min`: Inclusive lower bound. Setting a value above `Max` throws.
- `Max`: Inclusive upper bound. Setting a value below `Min` throws.
- `Clamp`: Returns the value limited to the range.
- `OutOfBounds`: Whether the value lies outside. With several values, true only when all of them lie outside.

# Funke.Jobs.IJob
> A struct job that runs once on a worker thread.

Implement it on a `struct` and pass it to `Job.Schedule`. The struct is copied when you schedule it, so fields you change inside `Execute` are not visible afterwards. Return results through reference types such as [[AtomicInt]] or a [[NativeArray<T>]] field.

Inside a job do not create or destroy entities, add or remove components, or touch component wrappers and `Scene`. Record structural changes with an [[EntityCommandBuffer.ParallelWriter]].

```csharp Sum an array in the background
using System;
using Funke;
using Funke.Jobs;

public class BackgroundSum : EntityScript
{
    private struct SumJob : IJob
    {
        public float[] Values;
        public AtomicFloat Result;

        public void Execute()
        {
            float sum = 0f;
            foreach (float v in Values) sum += v;
            Result.Store(sum);
        }
    }

    private readonly AtomicFloat m_Result = new AtomicFloat();
    private JobHandle m_Handle;

    public override void OnStart()
    {
        var values = new float[100000];
        Array.Fill(values, 0.5f);
        m_Handle = Job.Schedule(new SumJob { Values = values, Result = m_Result });
    }

    public override void OnUpdate()
    {
        if (!m_Handle.IsValid || !m_Handle.IsComplete) return;

        m_Handle.Complete();
        Log.Info($"Sum: {m_Result.Value}");
        m_Handle = default;
    }
}
```

## Members
- `Execute`: The work of the job. Called once on a worker thread, or on the calling thread when there are no workers.

# Funke.Jobs.IJobFor
> A struct job whose `Execute` is called once for each index.

`Job.Schedule(job, length)` runs all indices in order on one worker. `Job.ScheduleParallelFor(job, length)` splits them over workers, each batch working on its own copy of the struct. See [[IJobParallelFor]] for the marker interface used for the parallel form.

```csharp Fill an array in order on one worker
using Funke;
using Funke.Collections.Native;
using Funke.Jobs;

public class Terrain : EntityScript
{
    private struct Smooth : IJobFor
    {
        public NativeArray<float> Heights;

        public void Execute(int i)
        {
            if (i > 0)
                Heights[i] = (Heights[i] + Heights[i - 1]) * 0.5f;
        }
    }

    public override void OnStart()
    {
        using var heights = new NativeArray<float>(1024);
        for (int i = 0; i < heights.Length; i++)
            heights[i] = i % 7;

        Job.Schedule(new Smooth { Heights = heights }, heights.Length).Complete();
        Log.Info($"Last height: {heights[heights.Length - 1]}");
    }
}
```

## Members
- `Execute`: Processes the element at `index`, from 0 to the scheduled length minus one.

# Funke.Jobs.IJobParallelFor
> An [[IJobFor]] meant to run its indices across several threads.

It adds no members. It states that every index is independent, so `Execute` must not rely on an earlier index. Schedule it with `Job.ScheduleParallelFor`; `Job.Schedule` still runs it in order on one worker.

Plain fields are not shared between batches. Combine results with [[AtomicInt]], [[ParallelReducer<T>]] or writes to separate indices of a [[NativeArray<T>]].

```csharp Count values above a threshold
using Funke;
using Funke.Jobs;

public class Counter : EntityScript
{
    private struct CountHot : IJobParallelFor
    {
        public float[] Temperatures;
        public AtomicInt Hot;

        public void Execute(int i)
        {
            if (Temperatures[i] > 30f) Hot.Increment();
        }
    }

    public override void OnStart()
    {
        var temperatures = new float[50000];
        for (int i = 0; i < temperatures.Length; i++)
            temperatures[i] = i % 50;

        var hot = new AtomicInt();
        var job = new CountHot { Temperatures = temperatures, Hot = hot };
        Job.ScheduleParallelFor(job, temperatures.Length, batchSize: 1024).Complete();
        Log.Info($"Hot cells: {hot.Value}");
    }
}
```

# Funke.Jobs.IJobQuery
> A struct job that runs once per matching entity, with direct access to its components.

Give the struct one `Execute` method. Each parameter is a component passed by `ref` (read and write) or `in` (read only), up to eight, all different unmanaged [[IComponent]] types. An optional first `int` parameter receives the row index. Schedule it with [[JobQueryExtensions]].

Filter with [[WithAllAttribute]], [[WithoutAllAttribute]] and [[EnabledFilterAttribute]]; without the last one only enabled entities are processed. Do not change which entities or components exist while the job runs. Two jobs that write the same component, or one reading what another writes, cannot run at the same time.

```csharp Move 3D particles on worker threads
using Funke;
using Funke.Components;
using Funke.Jobs;
using Funke.Native;

public struct Velocity : IComponent { public Vector3 Value; }
public struct Frozen : IComponent { public byte Unused; }

public class MoveSystem : SceneSystem
{
    [WithoutAll(typeof(Frozen))]
    private struct Move : IJobQuery
    {
        public float DeltaTime;

        public void Execute(ref NativeTransform3D transform, ref Velocity velocity)
        {
            velocity.Value.Y -= 9.81f * DeltaTime;
            transform.Position += velocity.Value * DeltaTime;

            if (transform.Position.Y < 0f)
                velocity.Value.Y = -velocity.Value.Y;
        }
    }

    public override void OnUpdate()
        => Scene.ScheduleParallel(new Move { DeltaTime = Time.DeltaTime }, batchSize: 512).Complete();
}
```

# Funke.Jobs.JobQueryExtensions
> Adds `Schedule` and `ScheduleParallel` to [[Scene]] for [[IJobQuery]] jobs.

Call them on the scene thread. They throw `InvalidOperationException` when a conflicting query job is still running or a `QueryRef` loop is active. Complete the handle before the next update that touches the same components, and before any change to the set of entities or components. An empty result returns a handle that is already done.

```csharp Run a query job and use the result later
using Funke;
using Funke.Components;
using Funke.Jobs;
using Funke.Native;

public struct Spin : IComponent { public float DegreesPerSecond; }

public class SpinSystem : SceneSystem
{
    private struct Rotate : IJobQuery
    {
        public float DeltaTime;

        public void Execute(ref NativeTransform2D transform, in Spin spin)
            => transform.LocalRotation += spin.DegreesPerSecond * DeltaTime;
    }

    public override void OnUpdate()
    {
        JobHandle handle = Scene.Schedule(new Rotate { DeltaTime = Time.DeltaTime });
        // Unrelated main thread work can go here.
        handle.Complete();
    }
}
```

## Members
- `ScheduleParallel`: Splits the matching entities into batches over the workers. `batchSize` 0 picks a size automatically.
- `Schedule`: Runs all matching entities on one worker.

# Funke.Jobs.WithAllAttribute
> Restricts an [[IJobQuery]] to entities that also have the listed components.

The listed types are not passed to `Execute`. They must be [[IComponent]] structs.

## Members
- `Types`: The required component types.

# Funke.Jobs.WithoutAllAttribute
> Excludes entities that have any of the listed components from an [[IJobQuery]].

## Members
- `Types`: The excluded component types.

# Funke.Jobs.EnabledFilterAttribute
> Chooses whether an [[IJobQuery]] sees enabled, disabled or all entities.

## Members
- `Mode`: The selected [[EnableMode]].

# Funke.Jobs.EnableMode
> Which entities an [[IJobQuery]] processes, by enabled state. Without the attribute it is `EnabledOnly`.

# Funke.Jobs.ReadOnlyAttribute
>+ Marks a job field that the job only reads.

A label on a job struct field. It only triggers a log warning when the field type contradicts it, such as a write-only view; it does not stop writes. Use `NativeArray<T>.AsReadOnly()` to have the type system enforce it.

# Funke.Jobs.WriteOnlyAttribute
>+ Marks a job field that the job only writes.

A label on a job struct field. It only triggers a log warning when the field type contradicts it; it does not stop reads. Use `NativeArray<T>.AsWriteOnly()` to have the type system enforce it.

# Funke.Jobs.Job
> Starts work on worker threads and waits for it.

Use `Schedule` for one task, `ScheduleParallelFor` for a loop split over threads, and `ParallelFor` for the same loop when you want to block until it is done. All `Schedule` methods return a [[JobHandle]] at once; pass it as `dependency` to run work afterwards. A `batchSize` of 0 picks a size from the worker count.

Bodies run on other threads: do not touch entities, component wrappers or scenes, and do not add to shared fields without [[AtomicInt]] or [[ParallelReducer<T>]]. Do not pass an `async` lambda. Where [[JobSystem]] has no workers (Web builds with C#) the work runs immediately inside `Schedule`.

```csharp Chain two steps and poll for completion
using System;
using Funke;
using Funke.Jobs;

public class MapBuilder : EntityScript
{
    private readonly float[] m_Heights = new float[65536];
    private JobHandle m_Build;
    private bool m_Ready;

    public override void OnStart()
    {
        JobHandle noise = Job.ScheduleParallelFor(m_Heights.Length,
            i => m_Heights[i] = Mathf.Sin(i * 0.01f));

        m_Build = Job.Schedule(() => Array.Sort(m_Heights), noise);
    }

    public override void OnUpdate()
    {
        if (m_Ready || !m_Build.IsComplete) return;

        m_Build.Complete();
        m_Ready = true;
        Log.Info($"Lowest: {m_Heights[0]}");
    }
}
```

## Members
- `Schedule`: Runs an action or an [[IJob]] once, or an [[IJobFor]] over `length` indices in order, on a worker. Returns immediately.
- `ScheduleParallelFor`: Calls the body or job once per index in `[0, length)` or `[begin, end)`, split across workers.
- `ScheduleParallelForRange`: Calls the body once per batch with its bounds `[lo, hi)`, after an optional `dependency`.
- `ParallelForRange`: Like `ScheduleParallelForRange`, but blocks until all batches are done.
- `ParallelFor`: Runs the loop in parallel and returns when it is complete. Exceptions from the body are rethrown here.
- `RunFor`: Runs an [[IJobFor]] in order on one worker and waits for it.
- `Wait`: Blocks until the job is done and rethrows its exception. Same as `handle.Complete()`.
- `IsComplete`: Whether the job behind the handle has finished, without waiting.
- `CombineDependencies`: Returns one handle that completes when all given jobs complete. Invalid handles are ignored.
- `WaitAll`: Blocks until all the jobs are done.

# Funke.Jobs.ParallelFor
> Short names for the parallel loop methods of [[Job]].

`ParallelFor.Schedule` equals `Job.ScheduleParallelFor`, and `ParallelFor.Run` equals `Job.ParallelFor`.

```csharp Run a blocking parallel loop
using Funke;
using Funke.Jobs;

public class Brighten : EntityScript
{
    public override void OnStart()
    {
        var pixels = new float[256 * 256];
        ParallelFor.Run(pixels.Length, i => pixels[i] = (i % 256) / 255f);
        Log.Info($"Last: {pixels[^1]}");
    }
}
```

## Members
- `Schedule`: Starts a parallel loop over a delegate or [[IJobFor]] and returns its [[JobHandle]].
- `Run`: Runs the parallel loop and waits for it.

# Funke.Jobs.JobHandle
> Refers to a scheduled job, so you can wait for it, check it or chain after it.

It is a small struct you can copy. The `default` value means "no job": `IsValid` is false and `IsComplete` is true. You do not have to call `Complete()` to free resources, but it is how you learn about exceptions; call `ObserveFaults()` for fire-and-forget jobs. You can `await` a handle.

```csharp Await a job from an async method
using System.Threading.Tasks;
using Funke;
using Funke.Jobs;

public class Loader : EntityScript
{
    public override void OnStart() => _ = CountInBackground();

    private async Task CountInBackground()
    {
        int total = 0;
        JobHandle job = Job.Schedule(() =>
        {
            for (int i = 0; i < 1000000; i++) total += i % 3;
        });

        await job;
        Log.Info($"Total: {total}");
    }
}
```

## Members
- `IsValid`: Whether the handle refers to a scheduled job.
- `IsComplete`: Whether the job has finished, successfully or not. True for a default handle.
- `IsCompleted`: Same as `IsComplete`.
- `IsFaulted`: Whether the job ended with an exception.
- `IsCanceled`: Whether the job was canceled. A canceled job is not faulted; `Complete` still rethrows the cancellation.
- `Exception`: The exception thrown by the job, or null.
- `Complete`: Blocks until the job is done and rethrows its exception.
- `AsTask`: Returns a `Task` that finishes with the job.
- `GetAwaiter`: Makes `await handle` work.

# Funke.Jobs.JobSystem
> Information about the worker threads, and control over their number.

The engine starts the workers itself, so most games only read `IsParallel` and `WorkerCount`. When there are no workers, which is the case in Web builds with C#, every job runs on the calling thread inside `Schedule`, and long work blocks the frame.

```csharp Split heavy work only when there are workers
using Funke;
using Funke.Jobs;

public class Planner : EntityScript
{
    public override void OnStart()
    {
        if (JobSystem.IsParallel)
            Log.Info($"{JobSystem.WorkerCount} workers available");
        else
            Log.Info("No workers: spread large tasks over several frames");
    }
}
```

## Members
- `IsInitialized`: Always true in C#.
- `WorkerCount`: Number of worker threads; 0 when jobs run on the calling thread.
- `IsCallerWorker`: Whether the current thread runs jobs: one of the engine's workers or a .NET thread pool thread.
- `WorkerIndex`: Index of the engine worker running the current code, or -1 on every other thread.
- `Initialize`: Same as `Configure` with the spec's worker count.
- `Configure`: Restarts the workers with the given count; -1 picks one from the CPU. Call on the main thread while no jobs run.
- `Shutdown`: Does nothing in C#.
- `GetWorkerCount`: Same as `WorkerCount`.
- `IsCallerWorkerThread`: Same as `IsCallerWorker`.
- `GetWorkerIndex`: Same as `WorkerIndex`.

# Funke.Jobs.JobSystemSpec
> Settings passed to `JobSystem.Initialize`.

## Members
- `WorkerCount`: Requested number of workers; -1 or 0 picks one from the CPU.

# Funke.Jobs.JobContext
>+ Data that a job needs from the current frame: a command buffer writer, delta time, frame number and a random seed.

Create it on the main thread with `ForFrame` and store it in a job struct field.

`GetRng()` returns a generator seeded from the base seed, the frame and the current thread. Every call restarts the same sequence, so a parallel job that calls it for each index repeats values within a thread. Mix the index into the seed if each index needs its own numbers. Results depend on which thread ran a batch, even with a fixed seed.

```csharp Scatter new entities from a job
using Funke;
using Funke.Jobs;
using Funke.Native;

public class Scatter : EntityScript
{
    private struct Spawn : IJobParallelFor
    {
        public JobContext Context;

        public void Execute(int index)
        {
            var rng = JobRandom.ForCurrentWorker(Context.BaseSeed ^ (uint)(index * 7919), Context.FrameNumber);
            var at = new Vector2(rng.NextFloat(-8f, 8f), rng.NextFloat(-4f, 4f));

            EntityRef e = Context.Ecb.CreateWith<NativeTransform2D, NativeSpriteRenderer>();
            Context.Ecb.AddComponent(e, NativeTransform2D.FromPosition(at));
        }
    }

    public override void OnStart()
    {
        using var ecb = new EntityCommandBuffer();
        var context = JobContext.ForFrame(ecb.AsParallelWriter(), baseSeed: 1234);
        Job.ScheduleParallelFor(new Spawn { Context = context }, 200).Complete();
        ecb.Playback();
    }
}
```

# Funke.Jobs.JobRandom
>+ A small, fast random generator for use inside jobs.

It is a struct that keeps its state, so keep it in a local variable and draw from it repeatedly. Get one from [[JobContext]] or `ForCurrentWorker`.

```csharp Jitter values in parallel
using Funke;
using Funke.Jobs;

public class Jitter : EntityScript
{
    public override void OnStart()
    {
        var values = new float[4096];
        Job.ParallelForRange(0, values.Length, (lo, hi) =>
        {
            var rng = JobRandom.ForCurrentWorker((uint)lo + 1u, 0);
            for (int i = lo; i < hi; i++)
                values[i] = rng.NextFloat(-1f, 1f);
        });
        Log.Info($"First: {values[0]}");
    }
}
```

## Members
- `ForCurrentWorker`: Creates a generator from a seed, a frame number and the calling thread's ID.

# Funke.Jobs.AtomicInt
>+ An `int` that many threads can change safely.

Jobs share it by reference, so put one instance in a job field. In a hot inner loop, many threads updating one counter slow each other down; use [[ParallelReducer<T>]] there.

```csharp Count matches from many threads
using Funke;
using Funke.Jobs;

public class Matches : EntityScript
{
    public override void OnStart()
    {
        var found = new AtomicInt();
        var highest = new AtomicInt(int.MinValue);

        Job.ParallelFor(10000, i =>
        {
            int value = i * 37 % 1001;
            if (value == 0) found.Increment();
            highest.FetchMax(value);
        });

        Log.Info($"{found.Value} zeros, highest {highest.Value}");
    }
}
```

## Members
- `Value`: The current value; reads and writes are thread safe. `Value++` is not atomic, use `Increment()`.
- `Load`: Returns the current value.
- `Store`: Replaces the value.
- `Add`: Adds the operand and returns the new value.
- `Sub`: Subtracts the operand and returns the new value.
- `Increment`: Adds 1 and returns the new value.
- `Decrement`: Subtracts 1 and returns the new value.
- `Exchange`: Sets a new value and returns the old one.
- `CompareExchange`: Sets `newValue` if the current value equals `comparand`. Returns the value from before.
- `Or`: Applies a bitwise OR and returns the value from before.
- `And`: Applies a bitwise AND and returns the value from before.
- `FetchMax`: Keeps the larger of current and operand. Returns the value from before.
- `FetchMin`: Keeps the smaller of current and operand. Returns the value from before.

# Funke.Jobs.AtomicLong
>+ A thread-safe `long`, for counts that can exceed the range of [[AtomicInt]].


```csharp Total a large number of bytes
using Funke;
using Funke.Jobs;

public class Totals : EntityScript
{
    public override void OnStart()
    {
        var bytes = new AtomicLong();
        Job.ParallelFor(100000, i => bytes.Add(65536));
        Log.Info($"Bytes: {bytes.Value}");
    }
}
```

## Members
- `Value`: The current value; reads and writes are thread safe.
- `Load`: Returns the current value.
- `Store`: Replaces the value.
- `Add`: Adds the operand and returns the new value.
- `Sub`: Subtracts the operand and returns the new value.
- `Increment`: Adds 1 and returns the new value.
- `Decrement`: Subtracts 1 and returns the new value.
- `Exchange`: Sets a new value and returns the old one.
- `CompareExchange`: Sets `newValue` if the current value equals `comparand`. Returns the value from before.
- `Or`: Applies a bitwise OR and returns the value from before.
- `And`: Applies a bitwise AND and returns the value from before.
- `FetchMax`: Keeps the larger value. Returns the value from before.
- `FetchMin`: Keeps the smaller value. Returns the value from before.

# Funke.Jobs.AtomicFloat
>+ A thread-safe `float`.

Addition retries until it succeeds, so heavy contention is slower than with integers.

```csharp Find the longest distance
using Funke;
using Funke.Jobs;

public class Farthest : EntityScript
{
    public override void OnStart()
    {
        var longest = new AtomicFloat();
        Job.ParallelFor(5000, i => longest.FetchMax(Mathf.Abs(Mathf.Sin(i) * i)));
        Log.Info($"Longest: {longest.Value}");
    }
}
```

## Members
- `Value`: The current value; reads and writes are thread safe.
- `Load`: Returns the current value.
- `Store`: Replaces the value.
- `Exchange`: Sets a new value and returns the old one.
- `CompareExchange`: Sets `newValue` if the current value equals `comparand`. Returns the value from before.
- `Add`: Adds the operand and returns the new value.
- `Sub`: Subtracts the operand and returns the new value.
- `FetchMax`: Keeps the larger value. Returns the value from before.
- `FetchMin`: Keeps the smaller value. Returns the value from before.

# Funke.Jobs.AtomicDouble
>+ A thread-safe `double`, for sums that need more precision than [[AtomicFloat]].


```csharp Sum precisely across threads
using Funke;
using Funke.Jobs;

public class PreciseSum : EntityScript
{
    public override void OnStart()
    {
        var sum = new AtomicDouble();
        Job.ParallelFor(10000, i => sum.Add(0.001));
        Log.Info($"Sum: {sum.Value}");
    }
}
```

## Members
- `Value`: The current value; reads and writes are thread safe.
- `Load`: Returns the current value.
- `Store`: Replaces the value.
- `Exchange`: Sets a new value and returns the old one.
- `CompareExchange`: Sets `newValue` if the current value equals `comparand`. Returns the value from before.
- `Add`: Adds the operand and returns the new value.
- `Sub`: Subtracts the operand and returns the new value.
- `FetchMax`: Keeps the larger value. Returns the value from before.
- `FetchMin`: Keeps the smaller value. Returns the value from before.

# Funke.Jobs.AtomicBool
>+ A thread-safe flag, typically used to stop other batches early or to mark that something happened.


```csharp Stop searching once a match is found
using Funke;
using Funke.Jobs;

public class Search : EntityScript
{
    public override void OnStart()
    {
        var found = new AtomicBool();
        var first = new AtomicInt(-1);

        Job.ParallelFor(100000, i =>
        {
            if (found.Value) return;
            if (i % 9973 == 9000 && found.TrySet())
                first.Store(i);
        });

        Log.Info($"Match at {first.Value}");
    }
}
```

## Members
- `Value`: The current flag; reads and writes are thread safe.
- `Load`: Returns the current flag.
- `Store`: Sets the flag.
- `Exchange`: Sets the flag and returns the previous one.
- `CompareExchange`: Sets `newValue` if the flag equals `comparand`. Returns the flag from before.

# Funke.Jobs.AtomicRef<T>
>+ A thread-safe slot holding one object reference.

The object itself is not protected.

```csharp Keep the first message found
using Funke;
using Funke.Jobs;

public class FirstError : EntityScript
{
    public override void OnStart()
    {
        var error = new AtomicRef<string>();
        Job.ParallelFor(1000, i =>
        {
            if (i % 333 == 332) error.TrySetIfNull($"Bad item {i}");
        });

        if (error.Value is { } message)
            Log.Warn(message);
    }
}
```

## Members
- `Value`: The stored reference or null; reads and writes are thread safe.
- `Load`: Returns the stored reference.
- `Store`: Replaces the reference.
- `Exchange`: Stores a new reference and returns the previous one.
- `CompareExchange`: Stores `newValue` if the current reference is `comparand`. Returns the reference from before.

# Funke.Jobs.ParallelReducer<T>
>+ Gives each thread its own accumulator and merges them when you call `Result()`, so there is no contention.

Create common ones with [[ParallelReducer]]. Read the result only after the jobs have completed, and call `Dispose()` when done.

```csharp Add up damage from a parallel loop
using Funke;
using Funke.Jobs;

public class DamageSum : EntityScript
{
    private readonly ParallelReducer<float> m_Total = ParallelReducer.SumFloat();

    public override void OnUpdate()
    {
        m_Total.Reset();
        Job.ParallelFor(2000, i => m_Total.Add(0.25f));
        float total = m_Total.Result();
        if (Input.GetKeyDown(KeyCode.Space))
            Log.Info($"Total: {total}");
    }

    public override void OnDestroy() => m_Total.Dispose();
}
```

# Funke.Jobs.ParallelReducer
> Factory methods for common [[ParallelReducer<T>]] instances.

```csharp Find the smallest and largest value
using Funke;
using Funke.Jobs;

public class MinMax : EntityScript
{
    public override void OnStart()
    {
        using var min = ParallelReducer.MinFloat();
        using var max = ParallelReducer.MaxFloat();

        Job.ParallelFor(10000, i =>
        {
            float value = Mathf.Sin(i);
            min.Add(value);
            max.Add(value);
        });

        Log.Info($"{min.Result()} to {max.Result()}");
    }
}
```

## Members
- `SumInt`: Adds `int` values, starting at 0.
- `SumLong`: Adds `long` values, starting at 0.
- `SumFloat`: Adds `float` values, starting at 0.
- `SumDouble`: Adds `double` values, starting at 0.
- `MinInt`: Keeps the smallest `int`; the result is `int.MaxValue` when nothing was added.
- `MaxInt`: Keeps the largest `int`; the result is `int.MinValue` when nothing was added.
- `MinFloat`: Keeps the smallest `float`; the result is positive infinity when nothing was added.
- `MaxFloat`: Keeps the largest `float`; the result is negative infinity when nothing was added.

# Funke.Native.NativeTransform2D
> Unmanaged view of the 2D transform, for `QueryRef`, jobs and command buffers.

It holds both the world values (`Position`, `Rotation`, `Scale`) and the values relative to the parent (`LocalPosition`, `LocalRotation`, `LocalScale`). Rotations are in degrees, positions in world units. For parented entities write the local values.

Create values with `new()` or a `From...` factory. `default(NativeTransform2D)` skips the constructor and has a scale of zero.

```csharp Spin and drift every entity with a marker
using Funke;
using Funke.Components;
using Funke.Native;

public struct Debris : IComponent { public Vector2 Velocity; }

public class DebrisDriftSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (transform, debris) in Scene.QueryRef<NativeTransform2D, Debris>())
        {
            transform.Value.LocalPosition += debris.Value.Velocity * dt;
            transform.Value.LocalRotation += 180f * dt;
        }
    }
}
```

## Members
- `Dirty`: Whether the engine still has to update the transform. Writing a value through this struct sets it.
- `Up`: Unit vector of the local up axis, from the world rotation.
- `Down`: Opposite of `Up`.
- `Right`: Unit vector of the local right axis, from the world rotation.
- `Left`: Opposite of `Right`.
- `RotationDegrees`: Same as `Rotation`, in degrees.
- `FromPosition`: Creates a transform at a position with scale one and no rotation.
- `FromScale`: Creates a transform with the given scale.
- `FromRotation`: Creates a transform with a rotation in degrees.
- `FromPositionScaleRotation`: Creates a transform from all three; rotation is in degrees.
- `SetPosition`: Sets the position.
- `SetScale`: Sets the scale; a single number applies to both axes.
- `SetRotation`: Sets the rotation in degrees.

# Funke.Native.NativeTransform3D
> Unmanaged view of the 3D transform, for `QueryRef`, jobs and command buffers.

`Position`, `Rotation` and `Scale` are relative to the parent. `Rotation` is in Euler degrees. The world values are read from the matrix of the last transform update, so they can lag behind a change you just made. The engine is right handed with -Z as forward.

Create values with `new()` or a factory; `default` has a scale of zero.

```csharp Bob objects up and down
using Funke;
using Funke.Components;
using Funke.Native;

public struct Bob : IComponent
{
    public float Phase;
    public float Height;
}

public class BobSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (transform, bob) in Scene.QueryRef<NativeTransform3D, Bob>())
        {
            bob.Value.Phase += dt * 2f;
            Vector3 position = transform.Value.Position;
            position.Y = Mathf.Sin(bob.Value.Phase) * bob.Value.Height;
            transform.Value.Position = position;
        }
    }
}
```

## Members
- `Position`: Position relative to the parent, in world units.
- `Scale`: Scale relative to the parent. Default (1, 1, 1).
- `WorldPosition`: World space position, from the last transform update.
- `Right`: World space right direction.
- `Up`: World space up direction.
- `Forward`: World space forward direction (the entity's -Z axis).
- `FromPosition`: Creates a transform at a local position.
- `FromPositionRotationScale`: Creates a transform from local position, Euler degrees and scale.

# Funke.Native.NativeSpriteRenderer
> Unmanaged view of [[SpriteRenderer]] data, for high sprite counts through `QueryRef`, jobs and command buffers.

Writes take effect at the next render. Use `new()` or `CreateWith` when you create one; `default` has a transparent black color. The texture is normally set through the wrapper component, which also loads the file.

```csharp Fade sprites by their remaining life
using Funke;
using Funke.Components;
using Funke.Native;

public struct Fade : IComponent { public float Remaining; }

public class SpriteFadeSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (sprite, fade) in Scene.QueryRef<NativeSpriteRenderer, Fade>())
        {
            fade.Value.Remaining = Mathf.Max(0f, fade.Value.Remaining - dt);
            sprite.Value.Color.A = Mathf.Min(1f, fade.Value.Remaining);
        }
    }
}
```

## Members
- `SortingOrder`: Order within the sorting layer; higher values draw on top.
- `SortingLayer`: Layer from 0 to 255; a higher layer draws over a lower one regardless of order.
- `TextureHandle`: Engine-resolved texture reference. Do not write it.
- `TextureAssetId`: GUID of the texture asset.
- `Color`: Tint multiplied with the texture. Default white.
- `FilterMode`: Per-entity texture filter; `Default` uses the texture's import setting. Writing here does not rebuild the sampler like the wrapper does.
- `Material`: GUID of the material asset, or 0 for the standard sprite material.
- `PixelsPerUnit`: 0 makes the sprite fill the transform scale; above 0 the size is the image pixels divided by this, times scale.
- `FlipX`: Mirrors horizontally around the pivot.
- `FlipY`: Mirrors vertically around the pivot.

# Funke.Native.NativeImage
> Unmanaged view of the UI [[Image]] component.

Writes take effect at the next render. Border values are texture pixels and matter for sliced and tiled images.

```csharp Tint every UI image with a marker
using Funke;
using Funke.Components;
using Funke.Native;

public struct Pulse : IComponent { public float Time; }

public class PulseSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (var (image, pulse) in Scene.QueryRef<NativeImage, Pulse>())
        {
            pulse.Value.Time += dt;
            image.Value.Color.A = 0.5f + 0.5f * Mathf.Sin(pulse.Value.Time * 4f);
        }
    }
}
```

## Members
- `Color`: Tint multiplied with the texture. Default white.
- `SortingOrder`: Order within the sorting layer; higher draws on top.
- `SortingLayer`: Layer from 0 to 255, compared before the order.
- `BorderBottom`: Bottom slice border in texture pixels.
- `BorderRight`: Right slice border in texture pixels.
- `BorderTop`: Top slice border in texture pixels.
- `BorderScale`: UI units per texture pixel for borders, and tile size when tiled. Default 1.
- `TextureAssetId`: GUID of the texture asset, read only here.
- `FilterMode`: Texture filtering. Default is bilinear.
- `Type`: How the image is drawn: simple, sliced or tiled.

# Funke.Native.NativeRectTransform
> Unmanaged view of [[RectTransform]], the layout data of UI elements.

Sizes and positions are in UI units with y pointing up. Anchors and pivot are fractions from 0 to 1, where 0 is left or bottom. Layout groups overwrite the anchors, pivot and position of their children.

```csharp Slide UI panels in from the left
using Funke;
using Funke.Components;
using Funke.Native;

public struct SlideIn : IComponent { public float TargetX; }

public class SlideSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float t = Mathf.Min(1f, Time.DeltaTime * 8f);
        foreach (var (rect, slide) in Scene.QueryRef<NativeRectTransform, SlideIn>())
        {
            Vector2 position = rect.Value.AnchoredPosition;
            position.X = Mathf.Lerp(position.X, slide.Value.TargetX, t);
            rect.Value.AnchoredPosition = position;
        }
    }
}
```

## Members
- `AnchorMin`: Lower anchor point in the parent. Default (0.5, 0.5).
- `AnchorMax`: Upper anchor point. It does not stretch the element; when it differs from `AnchorMin` their centre is used.
- `Pivot`: Point of the element that is placed and rotated around. Default (0.5, 0.5).
- `AnchoredPosition`: Offset of the pivot from the anchor, in UI units.
- `SizeDelta`: Size in UI units. Default (100, 100).
- `LocalScale`: Scale relative to the parent. Default (1, 1).
- `IgnoreSafeArea`: Whether the element may reach the screen edges instead of the safe area.
- `FillWidth`: Whether the element spans the parent's width; the horizontal position is then ignored.
- `FillHeight`: Whether the element spans the parent's height; the vertical position is then ignored.
- `ResolvedPivot`: Pivot position from the last layout pass, in UI units.

# Funke.Native.NativeCamera3D
> Unmanaged view of [[Camera3D]]: projection, background, sky and fog settings.

Writes are not clamped, so keep values within the ranges the Inspector offers. They take effect at the next render. Distances are world units.

```csharp Thicken the fog over time
using Funke;
using Funke.Native;

public class FogRollSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (ref NativeCamera3D camera in Scene.QueryRef<NativeCamera3D>())
        {
            camera.FogEnabled = true;
            camera.FogStart = Mathf.Max(5f, camera.FogStart - dt);
            camera.FogEnd = Mathf.Max(30f, camera.FogEnd - dt * 2f);
        }
    }
}
```

## Members
- `NearClip`: Nearest drawn distance. Default 0.1.
- `FarClip`: Farthest drawn distance. Default 1000.
- `PostProcessingEnabled`: Whether post processing applies to this camera. Default true.
- `ClearColor`: Color behind the scene when the background is a solid color.
- `SkyTopColor`: Upper color of the built-in gradient sky.
- `SkyHorizonColor`: Color of the sky at the horizon.
- `SkyGroundColor`: Color below the horizon.
- `SunSize`: Angular radius of the sun disc in degrees. 0 hides it. Default 2.
- `SkyAmbient`: Strength of ambient light from the sky. 0 turns it off. Default 0.5.
- `AmbientFromSkybox`: Whether ambient light is taken from the skybox.
- `FogEnabled`: Whether distance fog is drawn.
- `FogColor`: Color of the distance fog.
- `FogStart`: Distance from the camera where fog begins. Default 40.
- `FogEnd`: Distance where fog is complete. Default 160.
- `EnvironmentIntensity`: Brightness of the environment lighting. Default 1.
- `VolumetricFogColor`: Color of the volumetric fog. Default white.
- `VolumetricDensity`: Fog density per world unit. Default 0.03.
- `VolumetricHeight`: World height up to which the density is full.
- `VolumetricHeightFalloff`: How quickly density drops above that height; 0 keeps it uniform.
- `VolumetricAnisotropy`: Above 0 the fog glows more when looking toward a light. Default 0.5.
- `VolumetricLightIntensity`: Strength of light scattered in the fog. Default 1.
- `VolumetricAmbient`: Ambient brightness inside the fog. Default 0.25.
- `VolumetricDistance`: Range covered by the volumetric fog. Default 64.
- `Output`: Where the camera renders: target, viewport rectangle and order.
- `Projection`: Perspective (default) or orthographic.
- `Background`: What is drawn behind the scene.

# Funke.Native.NativeCharacterController3D
> Unmanaged view of [[CharacterController3D]]: capsule shape, movement limits and ground state.

It needs the Funke.Physics3D module. Sizes are world units and ignore the entity's scale. `IsGrounded`, `GroundNormal` and `Velocity` are written by the physics step. Changing radius, height, center or skin width rebuilds the shape.

```csharp Turn off gravity for floating characters
using Funke;
using Funke.Components;
using Funke.Native;

public struct Floating : IComponent { public float Seconds; }

public class FloatSystem : SceneSystem
{
    public override void OnFixedUpdate()
    {
        float dt = Time.FixedDeltaTime;
        foreach (var (controller, floating) in
            Scene.QueryRef<NativeCharacterController3D, Floating>())
        {
            floating.Value.Seconds -= dt;
            controller.Value.GravityScale = floating.Value.Seconds > 0f ? 0f : 1f;
        }
    }
}
```

## Members
- `Radius`: Capsule radius. Default 0.4.
- `Height`: Capsule height from end to end. Default 1.8; keep it at least twice the radius.
- `Center`: Capsule centre relative to the entity origin. Default (0, 0.9, 0), so the origin is at the feet.
- `StepHeight`: Highest step it walks up or snaps down. Default 0.3.
- `SkinWidth`: Gap kept to geometry. Default 0.02.
- `GravityScale`: Multiplier for gravity. Default 1.
- `Interpolate`: Whether rendering blends between the last two physics steps. Default true.
- `HasBody`: Whether it also has a solid capsule in the physics world. Default false.
- `IsGrounded`: Whether it stood on ground at the last physics step.
- `IsOnSteepGround`: Whether it rests on a slope too steep to walk on.
- `GroundNormal`: Normal of the ground below.

# Funke.Native.NativeAnimator
> Unmanaged view of the [[Animator]] playback settings.

Changes take effect at the next animation update.

```csharp Play all animations in slow motion while Tab is held
using Funke;
using Funke.Native;

public class SlowMotionSystem : SceneSystem
{
    public override void OnUpdate()
    {
        float speed = Input.GetKey(KeyCode.Tab) ? 0.25f : 1f;
        foreach (ref NativeAnimator animator in Scene.QueryRef<NativeAnimator>())
            animator.Speed = speed;
    }
}
```

## Members
- `Speed`: Playback speed factor. Default 1; 0 holds the pose.
- `ApplyInEditMode`: Whether the animation is previewed in the editor.
- `HalfRateDistance`: Distance beyond which it updates at half rate, only for the Custom distance rate. Default 20.
- `QuarterRateDistance`: Distance beyond which it updates at quarter rate, only for Custom. Default 40.
- `UpdateMode`: Which clock drives the animation.
- `CullingMode`: What happens while the entity is off screen. Default is always animate.
- `DistanceRate`: Whether far entities update less often: project setting (default), off or custom. Ignored in fixed update mode.

# Funke.Native.NativeDirectionalLight
> Unmanaged view of [[DirectionalLight]], a sun-like light with one direction.

```csharp Dim the sun at dusk
using Funke;
using Funke.Native;

public class DuskSystem : SceneSystem
{
    public override void OnUpdate()
    {
        foreach (ref NativeDirectionalLight sun in Scene.QueryRef<NativeDirectionalLight>())
            sun.Intensity = Mathf.Max(0.1f, sun.Intensity - Time.DeltaTime * 0.02f);
    }
}
```

## Members
- `Color`: Light color. Default a warm white.
- `Intensity`: Brightness. Default 1.
- `Ambient`: Ambient color added to the scene.
- `CastShadows`: Whether it casts shadows. Only the main directional light does.

# Funke.Native.NativePointLight
> Unmanaged view of [[PointLight]], a light that shines in all directions from one point.

```csharp Flicker torches
using Funke;
using Funke.Components;
using Funke.Native;

public struct Torch : IComponent { public float Base; }

public class FlickerSystem : SceneSystem
{
    public override void OnUpdate()
    {
        foreach (var (light, torch) in Scene.QueryRef<NativePointLight, Torch>())
            light.Value.Intensity = torch.Value.Base + Mathf.Sin(Time.FrameCount * 0.7f) * 0.4f;
    }
}
```

## Members
- `Color`: Light color. Default white.

# Funke.Native.NativeSpotLight
> Unmanaged view of [[SpotLight]], a cone of light.

```csharp Sweep the spot light range
using Funke;
using Funke.Native;

public class SweepSystem : SceneSystem
{
    private float m_Time;

    public override void OnUpdate()
    {
        m_Time += Time.DeltaTime;
        foreach (ref NativeSpotLight light in Scene.QueryRef<NativeSpotLight>())
            light.Range = 15f + Mathf.Sin(m_Time) * 5f;
    }
}
```

## Members
- `Color`: Light color. Default white.
- `Intensity`: Brightness. Default 6.
- `Range`: Reach in world units. Default 15.

# Funke.Native.NativeLightProbeVolume
>+ Unmanaged view of [[LightProbeVolume]], for changing its strength through `QueryRef`.


## Members
- `Intensity`: Brightness of the probe lighting. Default 1.

# Funke.Native.NativeReflectionProbe
>+ Unmanaged view of [[ReflectionProbe]].


## Members
- `Intensity`: Brightness of the reflections. Default 1.
- `BoxProjection`: Whether reflections are aligned to the walls of the box instead of being treated as infinitely far. Default true.

# Funke.Native.NativePlanarReflection
>+ Unmanaged view of [[PlanarReflection]].


## Members
- `IncludeParticles`: Whether 3D particles appear in the reflection. Default true.

# Funke.Native.NativePhysicsLayer
>+ Unmanaged view of [[PhysicsLayer]], the collision layer bits of an entity.


## Members
- `Mask`: Collision layer bits. Default 1. Physics applies changes at the next step.

# Funke.Native.NativeMeshRenderer2D
>+ Unmanaged view of [[MeshRenderer2D]] with mesh, texture, color and draw order.


## Members
- `SortingOrder`: Order within the sorting layer; higher draws on top.
- `SortingLayer`: Layer from 0 to 255, compared before the order.

# Funke.Native.NativeSkinnedMeshRenderer
>+ Unmanaged view of [[SkinnedMeshRenderer]], the model and material of an animated mesh.


## Members
- `Model`: GUID of the model asset.
- `Material`: GUID of the material asset.
