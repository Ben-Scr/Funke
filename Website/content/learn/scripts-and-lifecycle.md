---
title: How scripts work
group: Scripting
order: 10
summary: The three kinds of script, when each callback runs, and what happens on Play, Stop and hot reload.
---
A script is a C# class in your project's `Assets` folder. Save it and the open editor compiles it. There are three base classes, and most of a game needs only the first.

| Class | Lives on | Use it for |
|---|---|---|
| `EntityScript` | one entity | a player, a door, a button |
| `SceneSystem` | a scene | rules and logic over many entities |
| `GlobalSystem` | the whole game | music, settings, scene changes |

## A script on an entity

```csharp Door.cs
using Funke;

public class Door : EntityScript
{
    public float OpenAngle = 90f;
    public float DegreesPerSecond = 180f;
    public bool Open;

    private float closedAngle;

    public override void OnStart()
    {
        if (Transform2D != null)
            closedAngle = Transform2D.LocalRotation;
    }

    public override void OnUpdate()
    {
        if (Transform2D == null) return;

        float target = Open ? closedAngle + OpenAngle : closedAngle;
        Transform2D.LocalRotation = Mathf.MoveTowards(
            Transform2D.LocalRotation, target, DegreesPerSecond * Time.DeltaTime);
    }
}
```

Attach it with **Add Component** in the Inspector. The public fields become settings there. `Entity`, `Transform2D`, `Transform3D`, `GetComponent<T>()` and the spawn functions are inherited, so you can call them directly.

## Callbacks

| Callback | Runs |
|---|---|
| `OnAwake` | once, when the script is created. The Inspector's values are already set |
| `OnEnable`, `OnDisable` | every time the entity is switched on or off |
| `OnStart` | once, before the first `OnUpdate` |
| `OnUpdate` | every frame. Multiply movement by `Time.DeltaTime` |
| `OnFixedUpdate` | every physics step. Move rigidbodies here |
| `OnDestroy` | when the entity goes away. Unsubscribe from events here |

Physics adds `OnCollisionEnter2D`, `OnTriggerEnter2D` and their `Stay`, `Exit` and `3D` versions. For the application there are `OnApplicationPaused`, `OnApplicationQuit` and `OnFocusChanged`.

Two rules help when you connect scripts:

- When a scene loads, every script is created and every saved field is set before the first `OnAwake` runs. A field that points to another entity is therefore always ready in `OnAwake`.
- When you spawn an entity, its `OnAwake` runs right away and `OnStart` runs later. You can set values on the new script directly after `Instantiate2D`.

There is no guaranteed order between the `OnUpdate` of two scripts. If one must run after the other, let the first raise an event.

## A system for the whole scene

A `SceneSystem` has no entity. It has a `Scene` that it can search.

```csharp BoundsSystem.cs
using Funke;

public class BoundsSystem : SceneSystem
{
    public float LowestPoint = -20f;

    public override void OnFixedUpdate()
    {
        foreach (var (entity, body) in Scene.Query<Rigidbody2D>().WithEntity())
        {
            if (entity.Transform2D is { } transform && transform.Position.Y < LowestPoint)
            {
                transform.Position = Vector2.Zero;
                body.LinearVelocity = Vector2.Zero;
            }
        }
    }
}
```

Add it in the Inspector while the scene itself is selected, with **Add System**. More on searching entities is in [queries and jobs](queries-and-jobs.md).

## A system for the whole game

A `GlobalSystem` starts with the game and stays through scene changes. It begins with `OnInitialize` instead of `OnAwake` and `OnStart`. List it under `globalSystems` in `project.json`.

```csharp Session.cs
using Funke;

public class Session : GlobalSystem
{
    public static Session? Instance { get; private set; }

    public int Lives { get; private set; }

    public override void OnInitialize()
    {
        Instance = this;
        Lives = 3;
    }

    public void LoseLife() => Lives--;
}
```

## Play and Stop

Play takes a snapshot of the open scenes and Stop restores it. Spawned entities and changed values are gone afterwards. Keep progress with [SaveData](saving.md).

Static fields are the exception. The assembly stays loaded between two Play sessions, so a static score still has its old value on the second Play. Reset it in `OnAwake`, or mark a static method with `[ResetOnPlay]`.

## Hot reload

When you save a script while the game is playing, the editor stops Play mode and recompiles. If you turn that option off, scripts are recreated while playing: fields go back to their saved values and `OnAwake` and `OnStart` run again. Implement `IHotReloadState` to carry values across.

A compile error never breaks a working project. The previous version stays loaded and the Log panel shows the error. If an edit seems to change nothing, look there first.
