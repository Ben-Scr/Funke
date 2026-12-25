---
name: funke-native-performance
description: "Decide when Funke game code belongs in native C++ instead of C#, and how to write the hot path there: native scene systems, iterating components with ForEach and ParallelForEach, data layout, splitting work between C# and C++, and measuring the result. Use when game code is performance-intensive, when a C# system is too slow or must run well on phones or the web, or when porting a hot loop to C++."
---

# Performance-critical code goes into C++

**Rule:** code that runs every frame over many entities, or does heavy math, is written as a native C++ script from the start. C# is for gameplay rules, events, UI, scene flow and saves. Do not write a hot path in C# first and plan to optimize it later.

Why: native scripts use engine components directly with no managed-to-native transition per access, they are not garbage collected, and they compile to machine code on every target. C# on iOS and Web is interpreted and several times slower than on desktop (the Web option `precompileScripts` makes it 2 to 5 times as fast); on Android it runs on Mono.

## Where the line is

| Belongs in C++ | Stays in C# |
|---|---|
| Per-frame updates over thousands of entities (swarms, bullets, particles of your own, crowd steering) | Player controller, a few dozen NPCs |
| Custom physics, collision broad phases, spatial grids | Triggers, pickups, damage rules |
| Pathfinding, flow fields, visibility, cellular automata | Quest and dialogue logic |
| Terrain, voxel and mesh generation, noise evaluation over grids | Deciding what to generate and when |
| Simulation steps (fluids, cloth-like chains, large economies per tick) | UI, menus, HUD updates |
| Anything measured above its frame budget in C# | Save and load, scene transitions |

When unsure, estimate the work per frame: entities × operations. Hundreds are fine in C#. Tens of thousands of component accesses per frame, or any loop the target is a phone or browser for, is native work.

Before going native, check that the engine or a package does not already do it natively: physics, particles, animation, tile maps, navigation (`Funke.Navigation3D`, `Funke.Pathfinding`). Calling an engine feature from C# is cheaper than reimplementing it in either language.

## Shape of a native hot path

Put the loop in a native scene system and let it process components. Entities carry the data; C# sets up and reacts.

```cpp
#include <Funke/Scripting.hpp>
#include <Scripting/EntityForEach.hpp>

using namespace Funke;

class DriftSystem : public NativeScript {
public:
    float Speed = 2.0f;                       // tunable in the Inspector

    void Update() override {
        Scene* scene = GetScene();
        if (!scene) return;
        const float step = Speed * Time::GetDeltaTime();

        ForEach<Transform2DComponent, SpriteRendererComponent>(*scene,
            [step](Transform2DComponent& transform, SpriteRendererComponent&) {
                Vec2 position = transform.LocalPosition;
                position.x += step;
                transform.SetPosition(position);          // marks the transform dirty
            });
    }
};

REGISTER_SCENE_SYSTEM(DriftSystem)
```

- `ForEach<Components...>(scene, body)` visits every entity that has all listed components. The body takes `(Components&...)` or `(EntityHandle, Components&...)`.
- `ParallelForEach<Components...>(scene, body, grainSize)` runs the body on the job system's workers. The body may only touch its own entity's components and data that is safe to share. No structural changes, no scene calls, no logging per entity.
- Lower-level parallel loops: `ParallelFor(begin, end, [](size_t lo, size_t hi) { … })` from `<Jobs/ParallelFor.hpp>`, and the job system in `<Jobs/JobSystem.hpp>`.
- Use the component's setters where they exist (`SetPosition`, `SetScale`); they mark the data dirty so rendering and physics pick the change up. Check a component's header for the units of each field before writing to it directly.

## Rules for the loop

1. **No structural changes inside the loop.** Creating or destroying entities and adding or removing components invalidates the iteration and any reference in hand. Collect the entity handles and apply the changes after the loop.
2. **No allocation per entity.** Reserve containers once as members and reuse them.
3. **Data that is touched together lives together.** Keep per-entity state small and in the components the loop already reads, or in a contiguous array indexed by a stable id that the system owns.
4. **Do the lookup once.** Resolve components at the start of the body; do not call `GetComponent` repeatedly for the same entity.
5. **Budget and spread.** For generation or pathfinding that cannot finish in a frame, process a fixed number of items per frame or run it as a job and commit the result on the main thread.
6. **Main thread owns the scene.** Workers compute; the main thread applies.

## Working with the C# side

Native and C# scripts do not call each other. Split by data:

- **Parameters:** Inspector fields on the native script or system (`funke-native-fields`). C# can change shared state by writing to components the native code reads.
- **Marking entities:** add a built-in or marker component, or parent the entities under a known root, so the native loop can find its set.
- **Results:** the native code writes into engine components (transforms, sprite colour, enabled state). C# reads those through its normal wrappers, or reacts to physics and trigger callbacks.
- **One-off requests** from C# (spawn a wave, reset the simulation): set a field or enable an entity that the native system checks at the start of its update.

Keep the interface narrow. If C# needs many values from the native side every frame, more of that feature belongs in C++.

## Measure

1. Build the scenario at its maximum intended size before optimizing anything.
2. Read frame time and counts from the Profiler panel or the stats overlay, on the target device for phone and web games.
3. Compare the same scene and settings before and after. On a busy machine prefer work counts and best-of-several runs to a single FPS reading.
4. Record the numbers with device, resolution and entity count. A speedup is stated only with a measurement.

## When C# is still right for many entities

If the work is light and the target is desktop only, a C# `SceneSystem` with `QueryRef` or an `IJobQuery` may be enough and is quicker to iterate on (`funke-script-queries-and-jobs`). Treat that as the exception that needs a measurement, not the default for hot code.

Reference: `Funke-Engine/src/Scripting/EntityForEach.hpp`, `Funke-Engine/src/Jobs/`, `Github-Docs/Documentation/Engine-Core/Job-System.md`, `Engine-Core/ECS.md`, `Scripting/Mono-Interpreter-Measurements-2026-12.md`.
