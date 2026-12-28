# Funke.AI.BehaviorNode<T>
>+ One immutable node of a behavior tree.

`T` is your blackboard class: the data the tree reads and writes for one agent.

Build a tree from the static factories: [[BehaviorNode.Action]] and [[BehaviorNode.Condition]] are leaves, [[BehaviorNode.Sequence]], [[BehaviorNode.Selector]] and [[BehaviorNode.Invert]] combine them. Nodes hold no per-agent state, so one root can be shared by many [[BehaviorTree]] instances. Every name must be non-empty.

```csharp Chase the player when close, otherwise idle
using Funke;
using Funke.AI;

public class Brain
{
    public float Distance;
    public string State = "Idle";
}

public class Guard : EntityScript
{
    public Entity? Player;
    private BehaviorTree<Brain>? m_Tree;
    private readonly Brain m_Brain = new();

    public override void OnAwake()
    {
        var root = BehaviorNode<Brain>.Selector("Root",
            BehaviorNode<Brain>.Sequence("Chase",
                BehaviorNode<Brain>.Condition("Player near", b => b.Distance < 5f),
                BehaviorNode<Brain>.Action("Run at player", b => { b.State = "Chase"; return BehaviorResult.Success; })),
            BehaviorNode<Brain>.Action("Idle", b => { b.State = "Idle"; return BehaviorResult.Success; }));
        m_Tree = new BehaviorTree<Brain>(root, m_Brain);
    }

    public override void OnUpdate()
    {
        if (Player?.Transform2D is not { } target || Transform2D == null) return;
        m_Brain.Distance = (target.WorldPosition - Transform2D.WorldPosition).Length();
        BehaviorResult result = m_Tree!.Tick(32);
        if (result != BehaviorResult.Running) m_Tree.Reset();
    }
}
```

## Members
- `Name`: Label of the node, reported by [[BehaviorTree.LastTransition]] and [[BehaviorTree.ActiveNodeName]].
- `Action`: Leaf that runs `tick` and returns its result. `onAbort` runs if the tree is reset or aborted while this action is `Running`.
- `Condition`: Leaf that returns `Success` when `test` is true and `Failure` otherwise.
- `Sequence`: Runs children in order. Fails at the first failing child; succeeds when all succeed.
- `Selector`: Runs children in order. Succeeds at the first succeeding child; fails when all fail.
- `Invert`: Turns the child's `Success` into `Failure` and `Failure` into `Success`.

# Funke.AI.BehaviorResult
> The outcome of a behavior tree node: still working, done, or failed.

## Members

# Funke.AI.BehaviorTree<T>
>+ Runs one [[BehaviorNode]] tree for one agent.

Call [[BehaviorTree.Tick]] from your update with a budget of work steps; a tree that needs more steps continues on the next tick.

An action that returns `Running` ends the tick, and the next tick resumes at that action without re-checking the earlier conditions. Once the tree has finished with `Success` or `Failure`, `Tick` keeps returning that value until you call [[BehaviorTree.Reset]]. The optional `canRun` check in the constructor is evaluated on every tick: when it returns false the running action is aborted and the result becomes `Failure`, which also stays until `Reset`. If an action or condition throws, the tree is cleared and the exception reaches the caller. Use it on the main thread only.

## Members
- `Blackboard`: The data object passed to every action and condition of this tree.
- `Result`: Result of the last tick, or null before the first tick and after a reset.
- `LastTransition`: Name and result of the last node that finished or reported `Running`. Useful for debugging.
- `ActiveDepth`: Number of nodes on the path currently being executed; 0 when the tree is idle or finished.
- `ActiveNodeName`: Returns the name of the node at `depth` on the active path; 0 is the root. Throws when out of range.
- `Tick`: Advances the tree by at most `budget` node steps and returns its result. `budget` must be positive; ticking from inside a callback throws.

# Funke.ClampValueAttribute
>+ Keeps a number field between a minimum and a maximum in the Inspector.

## Members
- `Min`: Smallest value the Inspector accepts.
- `Max`: Largest value the Inspector accepts.

# Funke.Component
> Base class for everything that can be attached to an [[Entity]]: engine components, scripts and your own data classes.

A `Component` object is a handle to data on one entity. Its `Entity` tells you where it is attached. Declare your own subclass for data without callbacks, edit it in the Inspector and reach it with [[Entity.GetComponent]]. For behavior, derive from [[EntityScript]] instead. A component that was removed, or whose entity was destroyed, is no longer usable: engine component properties then throw `InvalidOperationException`.

```csharp A plain data component and a script that uses it
using Funke;

public class Health : Component
{
    public int Current = 10;
}

public class Spikes : EntityScript
{
    public Entity? Victim;

    public override void OnStart()
    {
        if (Victim == null || !Victim.TryGetComponent<Health>(out var health)) return;
        health.Current -= 3;
        if (health.Current <= 0) health.Entity.Destroy();
    }
}
```

## Members
- `Entity`: The entity this component is attached to; [[Entity.Invalid]] once detached.
- `RequireComponent`: Returns the entity's ID after checking that it still has `TComponent`; otherwise throws `InvalidOperationException`.

# Funke.ComponentHandle<T>
>+ A safe way to keep access to a struct component (`IComponent`) across statements.

Get one from [[Entity.GetHandle]] or [[Entity.TryGetHandle]].

Unlike a `ref`, the handle copies the value out and back and checks first that it is still valid. After any structural change (entities or components added or removed) or a component reload it is stale: get a new one. Use it on the main thread.

```csharp Read, change and write back a struct component
using System.Runtime.InteropServices;
using Funke;
using Funke.Components;

[StructLayout(LayoutKind.Sequential)]
public struct Ammo : IComponent
{
    public int Count;
}

public class Weapon : EntityScript
{
    public override void OnStart() => AddNativeComponent<Ammo>();

    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.R)) return;
        if (Entity.TryGetHandle<Ammo>(out var handle) && handle.TryRead(out var ammo))
        {
            ammo.Count = 30;
            handle.TryWrite(ammo);
        }
    }
}
```

## Members
- `TryRead`: Copies the component into `value`. Returns false when the handle is stale.
- `Read`: Returns a copy of the component. Throws `InvalidOperationException` when the handle is stale.
- `TryWrite`: Overwrites the component with `value`. Returns false when the handle is stale.
- `Write`: Overwrites the component with `value`. Throws `InvalidOperationException` when the handle is stale.

# Funke.Coroutines.CoroutineAwaiter
>+ Used by the compiler when a script awaits a wait instruction. You never use it directly.

## Members
- `OnCompleted`: Schedules the continuation according to the wait kind. Called by the compiler for `await`; you do not call it.
- `GetResult`: Throws `OperationCanceledException` if the wait was cancelled, and rethrows an exception from a [[WaitUntil]] predicate.

# Funke.Coroutines.WaitForFixedUpdate
>+ Waits until the next physics step.

Use it in a coroutine started with [[EntityScript.RunCoroutine]] before pushing bodies or reading physics results.

```csharp Apply a kick on the next physics step
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Kick : EntityScript
{
    public override void OnStart() => RunCoroutine(Run);

    private async Task Run()
    {
        await new WaitForFixedUpdate();
        if (TryGetComponent<Rigidbody2D>(out var body))
            body.LinearVelocity = new Vector2(0f, 8f);
    }
}
```

## Members
- `GetAwaiter`: Lets `await` work on this value.

# Funke.Coroutines.WaitForFrames
>+ Waits for a number of game updates.

The wait follows the coroutine's cancellation token, or the one you pass.

```csharp Show a hit flash for a few frames
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Flash : EntityScript
{
    public override void OnStart() => RunCoroutine(Run);

    private async Task Run()
    {
        if (!TryGetComponent<SpriteRenderer>(out var sprite)) return;
        sprite.Color = Color.Red;
        await new WaitForFrames(6);
        sprite.Color = Color.White;
    }
}
```

## Members
- `GetAwaiter`: Lets `await` work on this value.

# Funke.Coroutines.WaitForNextFrame
>+ Waits until the next game update.

Use it to spread work over several frames.

```csharp Spawn one object per frame
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Builder : EntityScript
{
    public Entity? Tile;

    public override void OnStart() => RunCoroutine(Run);

    private async Task Run()
    {
        for (int i = 0; i < 100 && Tile != null; i++)
        {
            Instantiate2D(Tile, new Vector2(i, 0f));
            await new WaitForNextFrame();
        }
    }
}
```

## Members
- `GetAwaiter`: Lets `await` work on this value.

# Funke.Coroutines.WaitForSeconds
>+ Waits for a number of seconds of game time.

It follows [[Time.TimeScale]], so it never completes while the time scale is 0.

```csharp Spawn an enemy every two seconds
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Spawner : EntityScript
{
    public Entity? Enemy;

    public override void OnStart() => RunCoroutine(Run);

    private async Task Run()
    {
        while (Enemy != null)
        {
            Instantiate2D(Enemy, Transform2D!.WorldPosition);
            await new WaitForSeconds(2f);
        }
    }
}
```

## Members
- `GetAwaiter`: Lets `await` work on this value.

# Funke.Coroutines.WaitUntil
>+ Waits until a condition becomes true.

An exception thrown by the condition is rethrown at the `await`.

```csharp Continue when the player presses Enter
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Intro : EntityScript
{
    public override void OnStart() => RunCoroutine(Run);

    private async Task Run()
    {
        Print("Press Enter");
        await new WaitUntil(() => Input.GetKeyDown(KeyCode.Enter));
        Print("Let's go");
    }
}
```

## Members
- `GetAwaiter`: Lets `await` work on this value.

# Funke.CreateDataAssetAttribute
>+ Adds a [[DataAsset]] class to the Project panel's Create menu.

```csharp A data asset that shows in the create menu
using Funke;

[CreateDataAsset("Gameplay/Item Data")]
public class ItemData : DataAsset
{
    public string Title = "Item";
    public int Price = 10;
}
```

## Members
- `MenuPath`: Position in the "Create > Data Asset" menu, with `/` separating submenus.

# Funke.DataAsset
>+ Shared game data saved as a `.dataasset` file: items, enemy stats, loot tables.

Create instances in the editor and reference them from script fields. All references to the same file use the same object, so changing a value at runtime is seen by every user of the asset.

```csharp Enemy stats shared by many enemies
using Funke;

[CreateDataAsset("Gameplay/Enemy Stats")]
public class EnemyStats : DataAsset
{
    public int MaxHealth = 30;
    public float Speed = 2f;

    public override void OnValidate()
    {
        MaxHealth = Mathf.Max(1, MaxHealth);
    }
}

public class Enemy : EntityScript
{
    public EnemyStats? Stats;
    private int m_Health;

    public override void OnAwake() => m_Health = Stats?.MaxHealth ?? 10;
    public void Hit(int damage)
    {
        m_Health -= damage;
        if (m_Health <= 0) Destroy(Entity);
    }
}
```

## Members

# Funke.DevCommandAttribute
>+ Turns a static method into a command for the developer console, the command line and tests.

```csharp A console command that sets the score
using Funke;

public static class Cheats
{
    public static int Score;

    [DevCommand("score", Description = "Sets the score")]
    private static string SetScore(int value)
    {
        Score = value;
        return "score = " + value;
    }
}
```

## Members

# Funke.EnabledIfAttribute
>+ Makes a field editable in the Inspector only while another field has a certain value.

```csharp Show a value only when a checkbox is on
using Funke;

public class Lamp : EntityScript
{
    public bool Blinking;
    [EnabledIf(nameof(Blinking), true)] public float Interval = 0.5f;
}
```

## Members
- `FieldName`: Name of the field that controls the row.
- `ExpectedValue`: Value that field must have; null means any truthy value.

# Funke.Entity
> A handle to one object in a scene, or to a prefab asset. Components give it data and behavior.

An entity has no behavior of its own. Add components such as [[SpriteRenderer]] or [[Rigidbody2D]] and scripts derived from [[EntityScript]]. It normally has exactly one transform: [[Transform2D]] or [[Transform3D]] (UI entities use a rect transform). `Entity` is a small wrapper around an ID, so compare with `==`; it converts to `false` when it is invalid or destroyed. Do not keep using an entity after destroying it.

An `Entity` field on a script can also hold a prefab asset. Such a value only serves as a source for spawning: most properties are empty on it and most operations do nothing. Spawn with [[Entity.Instantiate2D]] or [[Entity.Instantiate3D]], which take parent-local values (equal to world values without a parent) and return once the new scripts have run `OnAwake` and `OnEnable`. The older `Create` and `Instantiate` overloads taking a `Vector3` are 2D only. Rotation units differ: `Instantiate` overloads use degrees, the old `Create(name, position, rotation)` overloads use radians.

```csharp Find, change and reparent entities
using Funke;

public class Pickup : EntityScript
{
    public Entity? Holder;

    public override void OnStart()
    {
        Entity.Name = "Coin";
        Entity? spawn = Entity.FindByName("SpawnPoint");
        if (spawn?.Transform2D is { } point)
            Transform2D!.WorldPosition = point.WorldPosition;

        if (TryGetComponent<SpriteRenderer>(out var sprite))
            sprite.Color = Color.FromHex("#FFD700");

        if (Holder != null) Entity.SetParent(Holder, worldPositionStays: true);
        foreach (Entity child in Entity.GetChildren())
            child.IsEnabled = false;
    }
}
```

```csharp Shoot a bullet prefab and remove it later
using Funke;

public class Gun : EntityScript
{
    public Entity? BulletPrefab;
    public float Speed = 12f;
    public float Lifetime = 2f;

    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.Space) || BulletPrefab == null || Transform2D == null) return;

        Entity bullet = Entity.Instantiate2D(BulletPrefab, Transform2D.WorldPosition, Transform2D.Rotation);
        if (bullet.TryGetComponent<Rigidbody2D>(out var body))
            body.LinearVelocity = Transform2D.Right * Speed;
        bullet.Destroy(Lifetime);
    }
}
```

## Members
- `Invalid`: The entity that refers to nothing; returned when an operation fails.
- `ID`: Identifier of the entity in the running game; 0 for [[Entity.Invalid]] and prefab assets.
- `RuntimeID`: Identifier assigned when the entity was created at runtime; it changes when the scene is reloaded. 0 for prefab assets.
- `SceneGUID`: Persistent identifier of the entity in its scene file; use it, not `RuntimeID`, for references that must survive reloads.
- `PrefabGUID`: Asset GUID of the prefab this entity came from, or of the asset itself; 0 if none.
- `Origin`: Whether the entity was loaded with the scene, comes from a prefab or was created at runtime.
- `IsSceneEntity`: Whether the entity was placed in the scene file.
- `IsPrefabInstance`: Whether the origin is a prefab; also true for prefab assets.
- `IsRuntime`: Whether the entity was created while the game runs.
- `IsStatic`: Marks the entity as not moving, so the 2D renderer can cache its sprite.
- `IsEnabled`: The entity's own on/off switch. A disabled entity and its children receive no script updates.
- `IsEnabledInHierarchy`: Whether the entity and all its parents are enabled.
- `Name`: Display name; empty when unnamed. Setting an empty string removes the name component.
- `Child`: First child, or null.
- `Parent`: Parent entity, or null at the scene root. Change it with [[Entity.SetParent]].
- `ChildCount`: Number of direct children.
- `GetHandle`: Returns a [[ComponentHandle]] for a struct component; throws `InvalidOperationException` when it is missing.
- `GetChildren`: Returns a new array of the direct children; empty when there are none.
- `GetChildAt`: Returns the child at `index`, or null when out of range.
- `AddComponent`: Adds a component or script and returns it, or null on failure or for a prefab asset. Returns the existing script if already attached.
- `AddNativeComponent`: Adds a struct component. Returns false on failure.
- `HasComponent`: Whether the entity has the component or script `T`.
- `HasNativeComponent`: Whether the entity has the struct component `T`.
- `RemoveComponent`: Removes the component or script. Returns false if it was not there.
- `RemoveNativeComponent`: Removes a struct component. Returns false if it was not there.
- `GetComponent`: Returns the component or script, or null. The string overload takes a component or script class name and returns `object`.
- `TryGetComponent`: Like `GetComponent`, returning whether something was found.
- `HasComponents`: Whether the entity has all of the listed components.
- `GetScript`: Returns the script with this class name, or null.
- `FindByName`: Returns the first entity with this name in the active scene, or null. It searches all named entities, so keep the result.
- `Create`: Creates an entity, or clones `source`. With only a name it gets the project's default transform. Prefer [[Entity.Create2D]] or [[Entity.Create3D]].
- `Instantiate`: Clones an entity or prefab, including its children. Keeps the source's transform unless a position, rotation or parent is given.
- `CreateWith`: Creates an entity and adds the listed components or scripts.
- `CreateWithNative`: Creates an entity and adds the listed struct components.
- `Destroy`: Removes the entity and all its children; `delay` is in seconds. Does nothing for prefab assets or invalid entities.

# Funke.EntityOrigin
> Where an entity came from.

## Members
- `Scene`: Placed in a scene file.
- `Prefab`: An instance of a prefab, or the prefab asset itself.
- `Runtime`: Created by code while the game runs.

# Funke.EntityPicker
>+ Finds the 2D entity under a world-space point using bounding boxes, like clicking in the editor.

UI entities win over world objects; ties go to the higher sorting layer and order. For physics shapes use the queries of [[Physics2D]] instead.

```csharp Click to delete whatever is under the mouse
using Funke;

public class Deleter : EntityScript
{
    public override void OnUpdate()
    {
        if (!Input.GetMouseButtonDown(MouseButton.Left) || Camera2D.Main == null) return;
        Vector2 point = Camera2D.Main.ScreenToWorld(Input.MousePosition);
        if (EntityPicker.TryPickEntity(point, out Entity? hit) && hit != null && hit != Entity)
            hit.Destroy();
    }
}
```

## Members
- `TryPickEntity`: Returns true and the topmost entity at `worldPoint`, or false and null.
- `PickEntity`: Returns the topmost entity at `worldPoint`, or null.

# Funke.EntityRef
>+ A small value naming either a live entity or an entity that an [[EntityCommandBuffer]] has not created yet.

You get one from [[Entity.ToCommandBufferRef]] or from a command buffer.

## Members
- `ID`: Scene entity ID; 0 for a command buffer entity.
- `Index`: Position inside the command buffer; 0 for a scene entity.
- `Entity`: The live entity, or [[Entity.Invalid]] for a command buffer entity.
- `IsSceneEntity`: Whether it refers to a live entity.
- `IsCommandBufferEntity`: Whether it refers to an entity still pending in a command buffer.

# Funke.EntityScript
>+ Base class for scripts that live on an entity. Most of your game logic goes here.

Base class for your game logic. Derive from it, put the file in your project's scripts, and attach the class to an entity. Public fields of supported types appear in the Inspector and are saved with the scene. The inherited `Entity`, `Transform2D`, `Transform3D` and component methods work on the entity the script is attached to.

Callbacks run in this order, only in Play mode: `OnAwake` (saved fields are already set), `OnEnable`, `OnStart` (once, before the first `OnUpdate`), then `OnUpdate` every frame and `OnFixedUpdate` every physics step. When the script or entity goes away: `OnDisable` (if it was enabled), then `OnDestroy`. `OnEnable` and `OnDisable` repeat each time the entity is switched on or off. When a scene loads, all scripts are created and their fields filled before any `OnAwake`. A script on a disabled entity gets nothing until the entity is enabled. There is no late update and no guaranteed order between scripts.

A spawned entity has run `OnAwake` and `OnEnable` by the time `Instantiate` returns, so you can configure it on the next line; `OnStart` follows before its first update. Do not do game work in constructors or field initializers. For logic over many entities use a [[SceneSystem]]; for state that outlives scenes use a [[GlobalSystem]]. Collision and trigger callbacks need the matching physics module.

```csharp Move with the arrow keys
using Funke;

public class Mover : EntityScript
{
    public float Speed = 4f;

    public override void OnUpdate()
    {
        if (Transform2D == null) return;
        float x = 0f;
        if (Input.GetKey(KeyCode.Right)) x += 1f;
        if (Input.GetKey(KeyCode.Left)) x -= 1f;
        Transform2D.WorldPosition += new Vector2(x * Speed * Time.DeltaTime, 0f);
    }
}
```

```csharp React to a trigger and use a coroutine
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Coin : EntityScript
{
    public static int Collected;
    private bool m_Taken;

    public override void OnTriggerEnter2D(Collision2D other)
    {
        if (m_Taken || other.Other.Name != "Player") return;
        m_Taken = true;
        Collected++;
        Print($"Coins: {Collected}");
        RunCoroutine(Vanish);
    }

    private async Task Vanish()
    {
        if (TryGetComponent<SpriteRenderer>(out var sprite)) sprite.Color = Color.Yellow;
        await new WaitForSeconds(0.2f);
        Destroy(Entity);
    }
}
```

## Members
- `FindEntityByName`: Same as [[Entity.FindByName]]. Returns null when nothing matches.
- `GetComponent`: Returns a component or script on this entity, or null.
- `GetScript`: Returns the script of this class name on this entity, or null.
- `AddComponent`: Adds a component or script to this entity and returns it, or null on failure.
- `RemoveComponent`: Removes a component from this entity. Returns false if it was not there.
- `AddNativeComponent`: Adds a struct component to this entity. Returns false on failure.
- `Create`: Creates an entity with the default transform, or clones `source`.
- `Instantiate`: Clones an entity or prefab. See [[Entity.Instantiate]].
- `Destroy`: Destroys an entity and its children. Use `entity.Destroy(delay)` to delay it.
- `Print`: Writes to the log with the calling file and line.
- `OnAwake`: Runs once when the script is created, after saved fields are applied. Set up references here.
- `OnStart`: Runs once before the first `OnUpdate`, after the other scripts of the scene have run `OnAwake`.
- `OnUpdate`: Runs every frame while enabled. Multiply movement by [[Time.DeltaTime]].
- `OnFixedUpdate`: Runs every physics step while enabled. Put forces and body changes here.
- `OnDestroy`: Runs when the script or its entity is destroyed. Unsubscribe from events here.
- `OnApplicationStart`: Runs when the engine reports that the application has started.
- `OnApplicationPaused`: Runs when the app goes to the background or pauses. Save progress here; a phone may not send a quit event.
- `OnApplicationQuit`: Runs before the application closes.
- `OnFocusChanged`: Runs when the window gains (`true`) or loses focus.
- `OnEnable`: Runs each time the script becomes active.
- `OnDisable`: Runs each time the script stops being active, including before destruction.
- `OnCollisionExit3D`: Called when this body stops touching another one.
- `OnTriggerStay3D`: Called every physics step while a trigger overlap lasts.
- `OnTriggerExit3D`: Called when a trigger overlap ends.

# Funke.GlobalSystem
> A script that exists once for the whole game and survives scene changes.

Use it for music, settings, save data or a scene transition. It is listed in `project.json` under `globalSystems`, created at startup and starts with `OnInitialize`; there is no `OnAwake`, `OnStart` or `OnDestroy`, and no collision callbacks. Switch it with [[SceneManager.EnableGlobalSystem]] and [[SceneManager.DisableGlobalSystem]].

```csharp Load scenes without being destroyed by them
using System.Threading.Tasks;
using Funke;

public class Transitions : GlobalSystem
{
    public static Transitions? Instance { get; private set; }
    private bool m_Loading;

    public override void OnInitialize() => Instance = this;

    public void Go(string scene)
    {
        if (m_Loading) return;
        m_Loading = true;
        RunCoroutine(() => Run(scene));
    }

    private async Task Run(string scene)
    {
        if (await SceneManager.LoadSceneAsync(scene) == null)
            Log.Error($"Could not load {scene}");
        m_Loading = false;
    }
}
```

## Members
- `Print`: Writes to the log with the calling file and line.
- `Create`: Creates an entity with the default transform, or clones `source`.
- `Instantiate`: Clones an entity or prefab. See [[Entity.Instantiate]].
- `Destroy`: Destroys an entity and its children.
- `OnInitialize`: Runs once when the system is created. Set up state here.
- `OnUpdate`: Runs every frame while enabled.
- `OnFixedUpdate`: Runs every physics step while enabled.
- `OnEnable`: Runs when the system is enabled.
- `OnDisable`: Runs when the system is disabled.
- `OnApplicationPaused`: Runs when the app goes to the background or pauses.
- `OnApplicationQuit`: Runs before the application closes.
- `OnFocusChanged`: Runs when the window gains or loses focus.

# Funke.HeaderAttribute
> Draws a heading above a field in the Inspector.

```csharp Group fields under headings
using Funke;

public class Car : EntityScript
{
    [Header("Engine")]
    public float Power = 100f;

    [Space(12f)]
    [ToolTip("How fast the car turns, in degrees per second")]
    public float Steering = 90f;
}
```

## Members
- `Content`: Text of the heading.
- `Size`: Heading size, clamped to 1 to 100; default 5.

# Funke.IHotReloadState
>+ Lets a script keep values when it is recompiled while the game plays.

Implement it on an [[EntityScript]] to keep selected values when a script recompile reloads your game code during Play. Without it, fields return to their saved values.

```csharp Keep health across a hot reload
using Funke;

public class Health : EntityScript, IHotReloadState
{
    private int m_Current = 100;

    public void CaptureReloadState(ReloadState state) => state.Set("current", m_Current);

    public void RestoreReloadState(ReloadState state)
    {
        if (state.TryGet<int>("current", out var value)) m_Current = value;
    }
}
```

## Members
- `CaptureReloadState`: Runs before the reload. Store the values to keep in `state`.

# Funke.LoadSceneMode
> How a loaded scene relates to the ones already loaded.

## Members
- `Single`: Replaces the loaded scenes; persistent scenes stay.
- `Additive`: Loads alongside the loaded scenes, without changing the active one if there is one.

# Funke.NameComponent
> Holds the display name of an entity.

Usually you use [[Entity.Name]] instead, which adds and removes this component for you.

## Members
- `Name`: The entity's name.

# Funke.PreloadedScene
>+ A scene whose files and assets are ready but which has no entities yet.

Get one from [[SceneManager.PreloadSceneAsync]] during a level, activate it at the exit, or dispose it.

```csharp Preload the next level and switch on demand
using System.Threading.Tasks;
using Funke;
using Funke.Coroutines;

public class Exit : GlobalSystem
{
    public override void OnInitialize() => RunCoroutine(Run);

    private async Task Run()
    {
        using PreloadedScene? next = await SceneManager.PreloadSceneAsync("Level2", DestroyToken);
        if (next == null) return;
        await new WaitUntil(() => Input.GetKeyDown(KeyCode.Enter));
        await next.ActivateAsync();
    }
}
```

## Members
- `ActivateAsync`: Creates the entities and returns the scene, or null on failure. Can be called once; later calls throw.

# Funke.ReloadState
>+ The store that [[IHotReloadState]] uses to pass values across a reload.

It only accepts `bool`, `int`, `uint`, `long`, `ulong`, `float`, `double` and `string`. Keep IDs, not objects.

## Members

# Funke.ResetOnPlayAttribute
>+ Marks a static method that resets static state before a new Play session in the editor.

It needs the editor preference "Reset registered game state before Play".

```csharp Reset a static score
using Funke;

public class Session : EntityScript
{
    public static int Score;

    [ResetOnPlay]
    private static void Reset() => Score = 0;
}
```

## Members

# Funke.SceneLoadPhase
> The stage an asynchronous scene load is in.

## Members
- `Queued`: Waiting to start.
- `ReadingFiles`: Reading scene files.
- `LoadingAssets`: Loading the assets the scene uses.
- `Ready`: Prepared and waiting for activation.
- `CreatingEntities`: Building the entities.
- `Activating`: Running start callbacks.
- `Completed`: Done.

# Funke.SceneLoadProgress
> A report of how far an asynchronous scene load has come.

```csharp Drive a loading bar
using System;
using System.Threading.Tasks;
using Funke;

public class Loader : GlobalSystem
{
    public float Bar;

    public override void OnInitialize() => RunCoroutine(Run);

    private async Task Run()
    {
        var progress = new Progress<SceneLoadProgress>(p => Bar = p.Progress);
        await SceneManager.LoadSceneAsync("Level1", LoadSceneMode.Single, DestroyToken, progress);
    }
}
```

## Members
- `Phase`: Current stage of the load.
- `Progress`: Fraction done, from 0 to 1.

# Funke.SceneManager
> Loads, unloads, reloads and looks up scenes.

Several scenes can be loaded at once, with at most one active. Scenes are found by name or asset GUID (`ulong`). A `Single` load destroys the old entities, including the script that asked for it, so do nothing important afterwards. Keep lasting state in a [[GlobalSystem]]. Calls made from `OnFixedUpdate` or a collision callback for a single load, unload or reload run at the end of that step; an additive load runs at once. Call these on the main thread.

```csharp Restart the level with R, load the next with N
using Funke;

public class LevelFlow : EntityScript
{
    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.R) && SceneManager.GetActiveScene() is { } scene)
            SceneManager.LoadScene(scene.Name);
        else if (Input.GetKeyDown(KeyCode.N) && SceneManager.DoesSceneExist("Level2"))
            SceneManager.LoadScene("Level2");
    }
}
```

```csharp Add a HUD scene and watch loads
using Funke;

public class HudLoader : GlobalSystem
{
    public override void OnInitialize()
    {
        SceneManager.SceneLoaded += scene =>
        {
            if (scene.Name != "Hud" && !SceneManager.IsSceneLoaded("Hud"))
                SceneManager.LoadScene("Hud", LoadSceneMode.Additive);
        };
    }
}
```

## Members
- `LoadScene`: Loads a scene and returns it, or null if it could not be loaded. `Single` also restarts an already loaded scene from its file.
- `PreloadSceneAsync`: Prepares a scene by name or GUID for later activation; returns null on failure. See [[PreloadedScene]].
- `UnloadScene`: Unloads a scene. Persistent scenes are not unloaded.
- `SetActiveScene`: Makes a loaded scene active. Returns false if it is not loaded.
- `IsSceneLoaded`: Whether the scene is currently loaded.
- `DoesSceneExist`: Whether the project knows a scene with this name or GUID.
- `EnableGlobalSystem`: Turns a [[GlobalSystem]] on.
- `DisableGlobalSystem`: Turns a [[GlobalSystem]] off.
- `ReloadScene`: Reloads a scene and restores the current entity state. Use `LoadScene` to restart from the file. Returns false on failure.
- `SceneLoaded`: Raised after a scene has loaded. Static event: unsubscribe in `OnDestroy`.
- `BeforeSceneLoaded`: Raised before a scene loads.
- `BeforeSceneUnloaded`: Raised while the scene's entities still exist.
- `SceneUnloaded`: Raised after a scene is gone.

# Funke.SceneSystem
> One instance per scene, for logic that works on many entities.

A system has no entity and no collision callbacks. It runs `OnAwake`, `OnEnable`, `OnStart`, `OnUpdate`, `OnFixedUpdate`, `OnDisable` and `OnDestroy`. Add it by class name to the scene's system list, or toggle it with [[Scene.EnableSystem]]. Use [[SceneSystem.Query]] to visit every entity that has the components you name.

```csharp Move every sprite that has a Drift component
using Funke;

public class Drift : Component
{
    public float Speed = 1f;
}

public class DriftSystem : SceneSystem
{
    public override void OnUpdate()
    {
        foreach (var (entity, drift) in Query<Drift>().WithEntity())
        {
            if (entity.Transform2D is { } transform)
                transform.WorldPosition += new Vector2(drift.Speed * Time.DeltaTime, 0f);
        }
    }
}
```

## Members
- `Scene`: The scene this system belongs to.
- `Enabled`: Whether the system runs; setting it takes effect for this scene.
- `Create`: Creates an entity with the default transform, or clones `source`.
- `Instantiate`: Clones an entity or prefab. See [[Entity.Instantiate]].
- `Destroy`: Destroys an entity and its children.
- `Print`: Writes to the log with the calling file and line.
- `Query`: Returns a query over the entities of this scene that have all listed components. Narrow it with `With`, `Without` or `EnabledOnly`, then `foreach`.
- `OnAwake`: Runs once when the system is created.
- `OnStart`: Runs once before the first `OnUpdate`.
- `OnUpdate`: Runs every frame while enabled.
- `OnFixedUpdate`: Runs every physics step while enabled.
- `OnDestroy`: Runs when the scene unloads or the system is removed.
- `OnEnable`: Runs when the system is enabled.
- `OnDisable`: Runs when the system is disabled.
- `OnApplicationPaused`: Runs when the app goes to the background or pauses.
- `OnApplicationQuit`: Runs before the application closes.
- `OnFocusChanged`: Runs when the window gains or loses focus.

# Funke.ShowInEditorAttribute
>+ Shows a private field in the Inspector and saves it, or renames a public one.

## Members
- `DisplayName`: Label in the Inspector; empty uses the field name.
- `ReadOnly`: Whether the field is shown but cannot be edited.

# Funke.SpaceAttribute
> Adds vertical space above a field in the Inspector.

## Members
- `Height`: Space in pixels; default 8.

# Funke.ToolTipAttribute
> Shows a help text when the pointer hovers over a field in the Inspector.

## Members
- `Text`: The help text.

# Funke.WorldOrigin
>+ Keeps positions precise in large 3D worlds by moving the zero point along with the player.

Call [[WorldOrigin.Follow]] each frame in large 3D worlds. It needs the 3D module and only moves in Play mode. 2D content does not move. Positions you stored as `Vector3` must be corrected in [[WorldOrigin.Shifted]] with [[WorldOriginShift.Apply]].

```csharp Keep the origin near the player
using Funke;

public class OriginKeeper : EntityScript
{
    private Vector3 m_Checkpoint;

    public override void OnAwake() => WorldOrigin.Shifted += OnShifted;
    public override void OnDestroy() => WorldOrigin.Shifted -= OnShifted;

    public override void OnUpdate()
    {
        if (Transform3D != null) WorldOrigin.Follow(Transform3D.Position);
    }

    private void OnShifted(WorldOriginShift shift) => m_Checkpoint = shift.Apply(m_Checkpoint);
}
```

## Members

# Funke.WorldOriginShift
>+ How far the world was moved by one shift of the [[WorldOrigin]].

## Members
- `OldOrigin`: World position of the local zero point before the shift.
- `NewOrigin`: World position of the local zero point after it.

# Funke.WorldPosition
>+ A place in a large world in double precision, for save files and network messages.

Use it for save files and network messages in large worlds, and convert with [[WorldOrigin.ToGlobal]] and [[WorldOrigin.ToLocal]]. `+` and `-` work component by component.

```csharp Remember a place independent of the origin
using Funke;

public class Home : EntityScript
{
    private WorldPosition m_Home;

    public override void OnStart()
    {
        if (Transform3D != null) m_Home = WorldOrigin.ToGlobal(Transform3D.Position);
    }

    public override void OnUpdate()
    {
        if (Input.GetKeyDown(KeyCode.H) && Transform3D != null)
            Transform3D.SetWorldPosition(WorldOrigin.ToLocal(m_Home));
    }
}
```

## Members
- `X`: World X in units.
- `Y`: World Y in units.
- `Z`: World Z in units.

