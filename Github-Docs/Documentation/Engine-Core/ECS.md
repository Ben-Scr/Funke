# ECS — Entities & Components

Funke organizes everything in your game with an **Entity Component System (ECS)**. This page explains the model: what entities and components are, the components Funke ships with, and how you work with them.

If you just want the short version: an **entity** is an empty "thing" in your scene. You give it **components** (data like a position, a sprite, a collider) to make it *something*. Code then reads and changes those components.

> Funke uses the [EnTT](https://github.com/skypjack/entt) library under the hood, but you rarely touch it directly — Funke wraps it in a friendly `Entity` type.

---

## The three pieces

ECS splits a game object into three separate ideas:

| Piece | What it is | Example |
|-------|-----------|---------|
| **Entity** | An ID — a lightweight handle for "a thing." Has no data of its own. | "Object #42" |
| **Component** | A bundle of data attached to an entity. | `Transform2D { position, rotation, scale }` |
| **System / Script** | Code that runs over entities with certain components. | "Move everything with a `Rigidbody2D`." |

The power of this split: an entity is whatever its components say it is. Add a `SpriteRenderer` and it draws; add a `Rigidbody2D` and it falls; remove them and it stops. You compose behavior instead of inheriting it.

---

## Entities

An **entity** is essentially an ID. In code, Funke gives you an `Entity` handle that bundles that ID with the scene it belongs to, so you can call methods on it.

Creating and using an entity in C++:

```cpp
Entity e = Entity::Create("Player");      // make a named entity
e.AddComponent<SpriteRendererComponent>(); // give it a sprite
auto& tr = e.GetComponent<Transform2DComponent>();
tr.SetPosition({ 5.0f, 0.0f });
```

The same idea in a C# script:

```csharp
Entity e = Entity.Create2D("Player", new Vector2(5f, 0f));
e.AddComponent<SpriteRenderer>();
```

The core entity operations are the same everywhere:

- `AddComponent<T>()` / `RemoveComponent<T>()`
- `GetComponent<T>()` / `HasComponent<T>()`
- `Create(...)` / `Destroy()`
- In C#, `SetParent(...)`, `Parent` and `GetChildren()` manage hierarchy relationships.

### Entity identity

Entities carry a bit of bookkeeping so the engine knows where each one came from:

- a **name** (the `NameComponent`),
- a stable **UUID** for entities saved in a scene,
- an **origin**: was this entity authored in a **Scene**, spawned from a **Prefab**, or created at **Runtime**?

This is how the engine knows, for example, that runtime-spawned entities shouldn't be written back into your scene file.

---

## Components

A component is just **data**. In C++ they're plain structs — no base class required:

```cpp
struct HealthComponent {
    float Current = 100.0f;
    float Max     = 100.0f;
};
```

Some components hold no data at all — these are **tags**, used purely as markers (for example a `DisabledTag` that flags an entity as turned off). Code can quickly ask "give me every entity with this tag."

### Built-in components

Funke ships a large set of components, grouped by area. Here are the main ones:

**General**
- `Transform2D` — position, rotation, and scale (the most fundamental component). Supports local *and* world space, and follows its parent in a hierarchy.
- `Name` — the entity's display name.
- `Hierarchy` — parent and children links.
- `RectTransform2D` — a UI-oriented transform for layout.

**Graphics**
- `SpriteRenderer` — draws a texture/sprite.
- `Camera2D` — a 2D camera with optional [split-screen and texture output](3D.md#split-screen-and-camera-outputs).
- `TextRenderer` — draws text with a font.
- `Image` — a UI image. **Image Type = Sliced** (9-slice) keeps **Border Left/Right/Top/Bottom** (texture pixels, scaled by **Border Scale**) at their size while the middle stretches, so one rounded-rectangle sprite fits buttons and panels of any size. Border Scale gives UI units, so the borders follow the UI scale (reference resolution) and the rect's own scale just like its size: a sliced panel looks the same in a small window and on a large screen. **Image Type = Tiled** keeps the corners as well but repeats the edges and the middle at **Border Scale** UI units per texture pixel instead of stretching them (without a border the whole sprite repeats). When all four borders are 0, the image uses the border stored with its texture: the texture Inspector's **Border** for a whole image, or the Sprite Editor's per-slice border for a sprite slice (`.meta`: `"border": [left, bottom, right, top]`; `funke sprite border` sets it from the command line). **Material** takes a `.material` whose shader targets `UI` (see *Custom Shaders*). Scene keys: `imageType` (1 = Sliced, 2 = Tiled), `border` `[left, bottom, right, top]`, `borderScale`, `materialAsset`. C#: `Image.Type`, `Image.Border` (X left, Y bottom, Z right, W top), `Image.BorderScale`, `Image.Material`.
- `ParticleSystem2D` — particle effects.
- `ParticleSystem3D` — 3D billboard and instanced mesh particle effects (see [3D](3D.md#particles)).
- `PostProcessing2D` — screen effects like bloom or vignette.

**Physics**
- `Rigidbody2D` — makes an entity participate in physics.
- `BoxCollider2D`, `CircleCollider2D`, `PolygonCollider2D` — collision shapes.
- `RevoluteJoint2D`, `PrismaticJoint2D`, `WeldJoint2D`, `DistanceJoint2D`, `WheelJoint2D` — connect two bodies (see [Physics 2D](Physics-2D.md)).
- `Rigidbody3D`, `BoxCollider3D`, `SphereCollider3D`, `CapsuleCollider3D`, `MeshCollider3D` — the 3D equivalents (Jolt Physics, see [Physics 3D](Physics-3D.md)).

**UI**
- `Button`, `Slider`, `Toggle`, `InputField`, `Dropdown`, `ScrollRect`, layout groups, and more.

UI labels use `Funke.TextRenderer` (`using Funke;`). It lives in the root `Funke` namespace because the same component renders world and UI text; widgets such as `Button` and `Slider` live in `Funke.UI`.

**Audio**
- `AudioSource` — plays a sound from an entity, flat (2D) or as 3D sound from the entity's position.

You add any of these in the editor through the **Add Component** menu, or in code with `AddComponent<T>()`.

### How components become "known"

For a component to appear in the editor and save/load with scenes, it must be **registered** — given a display name, a category, a serialized name, and a list of editable fields. The engine registers all its built-ins at startup; **packages register their own** the same way (see [Writing Packages](../Packages/Writing-Packages.md)).

Registration is also where the engine declares rules like "these two components can't be on the same entity at once" (conflicts), which the Add Component menu respects.

---

## Hierarchy (parents and children)

Entities can be nested. A child's `Transform2D` is **relative to its parent**, so moving a parent moves all its children with it. This is stored with the `Hierarchy` component (a parent link plus a list of children).

```csharp
child.SetParent(parent);   // child now follows parent
```

In the editor you build hierarchy by dragging entities onto each other in the **Entities** panel.

> **Scripting note:** writable native transform access marks the scene for transform re-evaluation. Use read-only access when inspecting transforms, and reacquire refs after structural changes. The higher-level `Transform` API handles its own dirty tracking.

---

## How entities are stored

All the entities of a scene live in that scene's **registry** (the EnTT world). Each [Scene](Scenes.md) owns its own registry, so entities in one scene are completely separate from another's.

Components of the same type are stored together in tight arrays, which makes iterating over "every entity with component X" very fast.

---

## Working with many entities

Game logic usually runs over *all* entities that have a certain set of components. This is what **systems** (C++) and **scripts** (C#) do.

In C#, you query a scene for the combination you care about:

```csharp
// Every entity with a Transform2D:
foreach (ref var t in Scene.QueryRef<NativeTransform2D>())
{
    t.LocalRotation += Time.DeltaTime;  // spin everything
}
```

For retained component access, prefer `entity.GetHandle<T>()` and its checked
`Read`/`Write` value methods. Handles fail after structural changes instead of
silently following recycled storage. See [component access lifetimes](../Scripting/Component-Access-Lifetimes.md)
for the scope of the QueryRef borrow and its costs in each build configuration.

For a single entity, `entity.TransformRef` (or `GetNativeComponent<T>()`) returns a writable `ref` straight into component memory. When you only **read** a transform, use `entity.TransformRefReadOnly` (or `GetNativeComponentReadOnly<T>()`): a writable transform ref makes the engine re-check every transform in the scene that frame, a read-only one does not.

Native component access uses a checked `try_get` lookup instead of separate presence checks and retrieval. Flat 2D full-scene propagation iterates component references directly; 2D model matrices are assembled without general matrix multiplication. When only a 3D position changes, the engine retains the cached rotation/scale basis and updates the translation column. These paths benefit existing scripts without changing the public scripting API or reference-lifetime rules. See [entity movement measurements](Entity-Movement-Measurements.md) for the measured scope, results, and limitations.

```csharp
ref readonly var self = ref Entity.TransformRefReadOnly;
ref readonly var target = ref Target.TransformRefReadOnly;   // Target: an Entity field
float distance = Vector2.Distance(self.Position, target.Position);
```

In C++, a system iterates a *view* of the registry:

```cpp
auto view = registry.view<Transform2DComponent, Rigidbody2DComponent>();
for (auto entity : view) {
    auto& tr = view.get<Transform2DComponent>(entity);
    // ...move it...
}
```

For details on **systems** (the C++ side, with `Awake`/`Start`/`Update`) see [Scenes](Scenes.md#systems). For **scripts** (the C# side) see [Scripting](../Scripting/Scripting.md). For running queries across many threads, see the [Job System](Job-System.md).

### Batched structural changes in C#

`EntityCommandBuffer` records entity creation, destruction, and component additions/removals. Call `Playback()` on the **main thread** in the executing scene; it returns after the entire batch has finished. Supported native data operations can use workers during that call. Recording does not change the scene.

Component operations use **unmanaged `IComponent` structs**: built-in types such as `Funke.Native.NativeTransform2D`, `NativeSpriteRenderer`, `NativeTransform3D` and `NativeMeshRenderer` (all of them are listed under [Native component structs](../Scripting/Scripting.md#native-component-structs)), or your own structs. Managed wrapper classes such as `Transform2D` and `SpriteRenderer` do not satisfy this constraint.

```csharp
using Funke;
using Funke.Native;

public static class EcbExample
{
    public static Entity Apply(Entity addTo, Entity removeFrom, Entity destroy)
    {
        using var ecb = new EntityCommandBuffer();
        EntityRef spawned = ecb.CreateWith<NativeTransform2D, NativeSpriteRenderer>();

        ecb.AddComponent<NativeSpriteRenderer>(addTo);
        EntityRef live = addTo.ToCommandBufferRef();
        var sprite = new NativeSpriteRenderer { Color = new Color(1f, 0.5f, 0f, 1f) };
        ecb.AddComponent(live, in sprite);
        ecb.RemoveComponent<NativeSpriteRenderer>(removeFrom);
        ecb.Destroy(destroy.ToCommandBufferRef());

        ecb.Playback();
        return ecb.GetCreatedEntity((int)spawned.Index);
    }
}
```

Both `AddComponent` overloads and `RemoveComponent` accept a live `Entity` or an `EntityRef`. Local refs from `Create()` / `CreateWith<...>()` work too; `Destroy` accepts an `EntityRef`. Live references are resolved at playback, and references to entities already destroyed or outside the executing scene are skipped. Removing an absent component does nothing.

The default and payload forms have different initialization rules:

| Operation | Initialization at playback |
|-----------|----------------------------|
| `CreateWith<T>()` or `AddComponent<T>(localRef)` | Uses native member defaults and registered dependencies/conflicts, without the root component's smart-default callback. |
| `AddComponent<T>(liveEntityOrRef)` | Uses the normal registered add path, including dependencies, conflicts, and smart defaults. An existing component keeps its value. |
| `AddComponent(entityOrRef, in data)` | Copies `data` when recorded, then adds or replaces the value at playback. Root smart defaults do not overwrite that payload. Constructors and initializers run before recording; `default(T)` zeroes fields. |

`Playback()` returns the number of recorded entity creations, so a batch that only modifies existing entities returns `0`. Reuse a buffer with `Clear()` before recording the next batch; playback does not clear it. Native component references must be reacquired after structural changes. A managed wrapper for a removed component becomes invalid; fetch a new wrapper after re-adding it.

Choose playback execution with `ecb.Playback(EntityCommandBufferPlaybackMode.Parallel)` or the equivalent mode argument on `PlaybackInto(destination, mode)`:

| Mode | Behavior |
|------|----------|
| `Automatic` | Default (`Auto` in C++). Ordered below 512; eligible batches use staged inline execution from 512 and may use workers from 8192. Size is `max(recorded creations, commands)`. |
| `Sequential` | Uses the ordered serial playback path. Useful when comparing performance. |
| `Parallel` | Requests the supported native parallel path. Unsupported batches still fall back; small kernels or unavailable workers may execute inline. |

The staged native path supports creation and eligible additions/removals of `NativeTransform2D` and `NativeSpriteRenderer`, plus destruction of entities containing only supported components. UUID candidate generation, component initialization, and disjoint payload moves/destruction can run on workers. Entity-handle allocation, storage bookkeeping, identity-index commits, and lifecycle callbacks remain serial on the main thread.

Batches requiring prefab loading, hierarchy or script lifecycle handling, custom component logic, extra callbacks, or ordering between mixed operations use the ordered path. Playback is synchronous in every mode. Finish all jobs that access the scene before playback; native parallel playback does not make direct entity/component structural calls thread-safe.

For many entities with the same default components, use `CreateEntitiesWith<T1, T2, ...>(count, refs)`. It resolves component IDs and reserves command storage once for the batch, preserving the same entity order and native default-construction semantics as repeated `CreateWith` calls. Reuse the ECB with `Clear()` and reuse the output array between batches. Include `Playback()` when measuring creation; recording alone only queues work.

Parallel writers cache their current thread's recorder without retaining abandoned or disposed buffers. `CreateWith` resolves that recorder once per entity, and `CreateEntitiesWith` resolves it once per batch. Live scene refs remain thread-independent, but newly recorded refs still belong to their producing worker. These optimizations do not change playback eligibility, callback order, or the requirement to finish all recording jobs before playback.

Native staged creation reuses handle and identity scratch arrays between playbacks. Their capacity follows the largest batch on that thread; nested playback gets independent scratch while the outer batch is active. The focused [recording benchmark](../../../scripts/benchmarks/ecs-recording/README.md) separates managed recording/wire assembly from real native scene creation.

#### Playback capability matrix

Eligibility is checked for the entire batch before staged mutation. A single ineligible command selects ordered playback for the whole batch. `Parallel` requests the staged path even below the automatic threshold; it does not promise worker execution.

| Operation / component | Staged eligibility | Ordered fallback reason |
|---|---|---|
| Create bare runtime entities | No component commands; no external signals on entity, metadata or UUID storage | `creation_signals` |
| Create with default or byte-payload `Transform2D` / `SpriteRenderer` | Only local targets; each entity/component pair once; default and payload adds may coexist | `duplicate_component`, `mixed_targets` |
| Add default or byte-payload `Transform2D` / `SpriteRenderer` to live entities | Component absent, target valid, no component conflicts; Transform2D target has neither hierarchy nor Rigidbody2D | `component_already_present`, `stale_target`, `component_conflict`, `transform_lifecycle` |
| Remove `Transform2D` / `SpriteRenderer` from live entities | Component present; each entity/component pair once; trusted managed invalidation | `component_missing`, `duplicate_component`, `component_invalidation_callback` |
| Destroy live entities | Unique valid targets containing only entity metadata, UUID, Transform2D and SpriteRenderer; eligible signals and lifecycle/invalidation state | `duplicate_target`, `stale_target`, `destroy_lifecycle_or_storage` |
| Native explicit Parallel: add/remove `Transform3D` on live entities | Narrow opt-in family described below; no creation, hierarchy, physics, custom hooks or mixed operations | Ordered fallback on any ineligible command |
| Add/remove other components, including dynamic/custom types | Ordered; no broader certification | `uncertified_component` |
| Set component (reserved wire opcode), enable/disable | Ordered | `unsupported_operation` |
| Instantiate prefab | Ordered; existing prefab validation and hydration still apply | `prefab_loading` |
| Add/remove/destroy mixed in one batch; destruction of newly created entities | Ordered, preserving recorded command order | `mixed_operations` |
| Creation combined with live-target commands | Ordered | `mixed_targets` |
| Native C++ value/configure overloads | Ordered typed construction, even for an otherwise supported component | `native_custom_command` |
| Native default add/remove without a registered wire operation | Ordered typed fallback | `native_component_not_serializable` |

Both staged component types must retain their native type/storage identity, native `has` operation, no dynamic storage, no `onAdd` callback and no declared dependencies. Default adds additionally certify `defaultEmplace` and `add`; payload adds certify `emplaceFromBytes` and its byte size; removes certify `remove`. Overrides fail with `uncertified_component`. Extra construct/update/destroy signal listeners fail with `component_signals`; the engine's known Transform2D/SpriteRenderer hooks remain supported. A declared conflict between the two component batches produces `batch_component_conflict`. Destroy's combined guard also excludes tags, hierarchy, physics, scripts and dynamic components on the targets, reentrant destruction, and untrusted invalidation callbacks. Unsupported storage on unrelated entities does not itself prevent a destroy batch.

#### Native Transform3D opt-in batch

Native `EntityCommandBufferPlaybackMode::Parallel` also accepts homogeneous
Transform3D additions (defaults or certified byte payloads) or removals on existing
entities. It preflights the entire batch before mutation: unique valid targets,
correct component presence, canonical storage/callbacks, no declared dependencies,
custom signals, hierarchy or Rigidbody3D, and no conflicting component on an add.
Mixed commands, creation and custom native constructors retain ordered playback.
The managed ECB planner and `Auto` do not select this new family.

Registry planning, signal/lifecycle notification and identity/invalidation work
remain serial. Only the existing bulk storage kernels can distribute independent
payload work to workers. Small batches run inline. `EcbTransform3DTests` checks
add/remove results, byte payload equivalence, rejection without partial mutation,
and public-API fallback for mixed add/destroy commands.

The concrete target is the Transform3D population used by FunkeBench's 3D workload.
The following focused Windows Release measurement covers complete native playback
including wire assembly, eligibility and storage, but excludes command recording,
scene creation, meshes and rendering. It is not an end-to-end FunkeBench result.
Four workers; one warmup and eight measured iterations; middle sorted sample:

| Existing entities receiving default Transform3D | Sequential ms | Explicit Parallel ms |
|---:|---:|---:|
| 512 | 0.2695 | 0.0219 |
| 8,192 | 4.4799 | 0.3999 |
| 32,768 | 17.1477 | 1.2131 |

Batching contributes to this difference; the 512-row workload is below the worker
grain. These values do not imply that arbitrary parallel ECS work is faster.
Reproduce with `FUNKE_ECB_3D_BENCH=1` and the native test filter
`Transform3D ECB total planning and storage cost comparison` in Release.
`Auto` remains unchanged pending an end-to-end target-project comparison.

#### Diagnosing selection

Set `FUNKE_ECB_PARALLEL_DIAGNOSTICS=1` **before starting the process**. The existing `[EcbParallel]` core log now reports numeric `mode` (`0` automatic, `1` sequential, `2` parallel), `path`, and `reason`. Ordered selection reports the first rejected eligibility check, with zero-based `command` and `type_id` when available; `command=4294967295` means a batch-wide decision. It is a selection diagnostic, not an error or a list of every possible fallback reason.

- `path=ordered`: reasons include the matrix above, `sequential_requested`, and `auto_below_threshold`. Internal guards also identify `worker_caller`, `target_out_of_range`, `unknown_component`, `component_module_unavailable` or `component_registry_unavailable`. Public native playback rejects a worker caller before this planner; normal wire preflight rejects invalid/unavailable components before selection.
- `path=staged execution=workers reason=none`: at least one worker actually processed items. `worker_items`, `worker_pool_tasks`, `worker_mask` and `max_active` remain available; they do not imply that every phase ran concurrently.
- `path=staged execution=inline`: reasons are `auto_inline_threshold`, `workers_unavailable`, `below_kernel_grain`, `serial_kernels`, `dispatch_unavailable`, or `caller_completed_work` (jobs were submitted but the caller claimed all items). Linear kernels use grain 2048; creation/destruction also have pool tasks with grain 1. `FUNKE_ECB_SERIAL_KERNELS=1` deliberately disables workers while retaining the staged algorithm.

For example, a 512-entity bare creation with automatic mode reports `mode=0 path=staged execution=inline reason=auto_inline_threshold`. A batch creating 512 Transform2D entities then adding Transform2D again to local entity 0 reports `mode=2 path=ordered reason=duplicate_component` in parallel mode. Both cases are exercised by `EcbParallelPlaybackTests.cpp`. Run the existing suite with diagnostics enabled to assert the log fields as well as scene results:

```powershell
$env:FUNKE_ECB_PARALLEL_DIAGNOSTICS = '1'
$env:FUNKE_ECB_SERIAL_KERNELS = '0'
scripts/dev/Test.ps1 -Suite Engine -Config Release -Filter '*ECB*' -NoBuild
```

Use `-NoBuild` only after the engine and engine-test targets have been built. Core diagnostics go to stdout and the engine log file, and in the editor also to the Log panel. Preflight failures return before path selection; staged completion statistics are emitted only after successful execution.

#### Return values and failures

All modes return recorded creation count, including roots subsequently destroyed in that batch; those output slots are `0` in C# and `entt::null` in C++. Mutation-only and empty batches return `0`. UUID values vary between runs; equality means equivalent component values, entity validity and counts, output-slot ordering, and unique resolvable identities. Default adds retain existing values, byte-payload adds replace them, missing removals and stale live targets are skipped, and dependent commands preserve order through fallback.

The shared wire backend validates mode, buffer shape, output capacity, components and payload sizes before scene mutation, independent of mode. It returns negative error codes (for example `-1` malformed payload, `-3` insufficient output, `-4` unavailable component, `-7` execution exception, `-9` invalid mode); the managed API turns backend errors into `InvalidOperationException` and validates invalid enum values itself with `ArgumentOutOfRangeException`. Execution exceptions are not a transaction guarantee: earlier mutations may remain. Native typed/custom fallback preserves its C++ exception behavior; scene/thread misuse also throws. Changing playback mode does not change these boundaries.

### Recording from parallel jobs

`AsParallelWriter()` exposes the same creation, destruction, and component operations to workers. Prepare live refs before scheduling, finish all writers, then call `Playback()` on the main thread:

```csharp
using Funke;
using Funke.Jobs;
using Funke.Native;

public static class ParallelEcbExample
{
    private struct RemoveSpritesJob : IJobParallelFor
    {
        public EntityCommandBuffer.ParallelWriter Writer;
        public EntityRef[] Entities;

        public void Execute(int index)
            => Writer.RemoveComponent<NativeSpriteRenderer>(Entities[index]);
    }

    public static void RemoveSprites(Entity[] entities)
    {
        var refs = new EntityRef[entities.Length];
        for (int i = 0; i < entities.Length; ++i)
            refs[i] = entities[i].ToCommandBufferRef();

        using var ecb = new EntityCommandBuffer();
        var job = new RemoveSpritesJob { Writer = ecb.AsParallelWriter(), Entities = refs };
        Job.ScheduleParallelFor(job, refs.Length, batchSize: 256).Complete();
        ecb.Playback();
    }
}
```

Live refs can be shared between workers. A local ref returned by a worker's `Create()` / `CreateWith<...>()` belongs to that worker and must stay there. Commands retain order within each recorder; do not rely on ordering between workers. Keep dependent operations such as remove-then-add for one entity in the same recorder. Call `Clear()` or `Dispose()` only after all writers have finished.

### Batched structural changes in C++

`NativeEntityCommandBuffer` supports `CreateEntity()`, `CreateWith<T...>()`, `Instantiate()`, `AddComponent<T>()`, `RemoveComponent<T>()`, `Destroy()` and `SetEnabled()`. Use `NativeEntityCommandBuffer::Existing(entity)` to capture a live target before scheduling workers. A live reference retains the scene lifetime and entity generation without keeping the scene alive. Local creation references belong to their recorder and become invalid after `Clear()`.

`ParallelEntityCommandBuffer` merges independent recorders and uses the same native playback backend as C#. This example removes sprite components from existing entities:

```cpp
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Scripting/ParallelEntityCommandBuffer.hpp"

void RemoveSprites(Funke::Scene& scene, std::span<const Funke::Entity> entities) {
    using namespace Funke;
    std::vector<NativeEntityCommandBuffer::EntityRef> refs;
    refs.reserve(entities.size());
    for (const Entity& entity : entities)
        refs.push_back(NativeEntityCommandBuffer::Existing(entity));

    ParallelEntityCommandBuffer commands;
    ParallelFor(0, refs.size(), [&](size_t begin, size_t end) {
        auto& writer = commands.AsWriter();
        for (size_t i = begin; i < end; ++i)
            writer.RemoveComponent<SpriteRendererComponent>(refs[i]);
    }, 256);
    commands.Playback(scene, EntityCommandBufferPlaybackMode::Parallel);
}
```

`AsWriter()` selects a slot for the current JobSystem worker or the thread that constructed the buffer. For external threads, construct `ParallelEntityCommandBuffer commands(writerCount)` and give each producer a distinct `commands.AsWriter(index)`. Join all producers before playback, inspection or clearing. Do not mix explicit slot ownership with automatic JobSystem slot selection during one recording interval.

Playback runs synchronously on the main thread. `Auto` chooses the supported parallel path for sufficiently large batches; `Sequential` requests ordered serial execution; `Parallel` requests native parallel playback with a serial fallback. Supported default native component operations can run in parallel. Custom components, value/configure callbacks, prefab loading and dependent mixed operations retain ordered execution. The typed native value/configure overloads retain their existing C++ construction behavior.

Commands preserve order inside a recorder; recorders merge in slot order. Job scheduling may choose different slots between runs, so put operations that depend on each other in the same recorder. Direct `Entity::AddComponent`/`RemoveComponent` calls remain structural operations on the main thread.

The playback scene must match every recorded live target. A mismatched or expired scene is rejected before mutation; destroyed/recycled target handles are skipped. Native playback retains generation-checked handles throughout execution, so clone/paste UUID remapping cannot redirect a recorded native target. Playback returns the number of recorded creations (`0` for mutation-only batches), or a negative backend error code. `GetCreatedEntity(index)` returns a native entity handle; `Clear()` retains buffer capacity for reuse. Recompile native script DLLs after this API update (native script ABI 5).

Native commands use stable pages of 256 commands (16 KiB per allocated page); captures keep their addresses as the buffer grows. Buffers without nontrivial captures clear without scanning their commands. Playback still validates components and serializes supported commands for the shared backend, but skips UUID conversions for native targets and results. Parallel recording does not guarantee a lower total cost than direct typed C++ calls.

---

## Summary

- An **entity** is an ID; **components** are the data attached to it; **systems/scripts** are the code.
- Components are plain data; empty ones are **tags**.
- Funke ships components for transforms, graphics, physics, UI, and audio; packages add more.
- Each **scene** owns its entities. Entities can form **parent/child** hierarchies.
- You work with entities via `AddComponent` / `GetComponent` and query many at once with views (C++) or `Query` (C#).

## Related pages

- [Scenes](Scenes.md) — the container entities live in, plus systems and their lifecycle.
- [Scripting](../Scripting/Scripting.md) — writing C# logic over entities and components.
- [Writing Packages](../Packages/Writing-Packages.md) — adding your own components.
- [Job System](Job-System.md) — processing many entities in parallel.
- [Structural change measurements](Entity-Structural-Measurements.md) - component addition/removal and entity destruction, including batch behavior and measured limits.

### Native component conflicts

`Entity::AddComponent<T>`, `Scene::AddComponent<T>` and `ComponentUtils::AddComponent<T>` check the registered component conflicts before insertion. Adding a second, different 2D collider throws `FunkeException(InvalidArgument)` without allocating a body or shape or removing the existing collider. Adding the same component again still returns the existing component. A rigidbody and a single collider are supported in either insertion order.

Native entity command buffers use the same metadata: default additions follow the existing playback rejection/reporting contract; conflicting configured/value additions throw before constructing the component or invoking the configuration callback. Components larger than the buffer's inline payload limit require a configure callback. Direct `entt::registry::emplace` is a lower-level operation and bypasses these API checks; callers using it must uphold the component invariants themselves.

## Explicit job completion before structural playback

`commands.Playback(producerHandle)` completes the supplied dependency before even
counting the recorded commands. Call this on the main thread. A failed producer
propagates its exception and no playback is attempted. Combine all relevant
producer/reader/writer handles before passing the dependency: this overload does
not discover unrelated jobs or make direct entity operations thread-safe.

| Operation | Lifetime contract |
|---|---|
| Read-only transform reference | Does not mark the transform hierarchy dirty; still expires on structural changes. |
| Writable transform reference | Conservatively dirties the whole scene because subsequent writes through the reference cannot be observed. |
| Transform property setter | Uses the existing targeted dirty path; children still need propagation. |
| Query job and ECB playback | Complete every borrowing job before playback; the explicit dependency overload enforces the supplied fence. |
| Competing writers | Supply dependencies or partition disjoint storage; automatic conflict detection is not provided. |
| Scene unload while query jobs borrow storage | Not supported: complete borrowers first. Global reload/shutdown draining is not a per-scene borrow guard. |

The audit of `IJobQuery.ScheduleInternal` found raw pointer rows retained until job
completion, without a per-scene lease. `SceneManager::ReleaseScene` does not itself
drain these jobs. Do not infer scene lifetime safety from the assembly resource
scope. A deterministic native scene-close regression and a scene-level ownership
mechanism remain work items.

Transform audit (2026-11-13): `NativeRefs.cs` and the benchmark origin capture use
`TransformRefReadOnly`; the benchmark's writable pointer capture is intentional.
The managed regression verifies that read-only access never requests writable
storage and repeated writes update the same native bytes. Hierarchy measurements
and their limitations are in [Entity movement measurements](Entity-Movement-Measurements.md).
