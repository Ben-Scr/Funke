---
title: Finding mistakes
group: Scripting
order: 15
summary: Logs, analyzer warnings, drawn lines, console commands, and a table of common symptoms.
---
## Read the log first

An exception in a callback is caught, written to the **Log** panel with its stack trace, and the game goes on. A script that seems to do nothing has often failed in `OnStart`. Read the log before you change code.

```csharp Probe.cs
using Funke;

public class Probe : EntityScript
{
    public Entity? Target;

    public override void OnStart()
    {
        Print("started");
        if (Target == null) Log.Warn($"{Entity.Name} has no target");
    }
}
```

Log files are in `%LOCALAPPDATA%\Funke\Logs` on Windows.

## Take the warnings seriously

Every compile runs a script analyzer that knows Funke. Its warnings start with `FNK`, and most of them are real mistakes.

| Warning | You probably |
|---|---|
| `FNK1001` | wrote `Update()` instead of `override void OnUpdate()` |
| `FNK2001` | call `GetComponent` or `FindByName` every frame |
| `FNK2002` | read `GetKeyDown` in `OnFixedUpdate` |
| `FNK2003` | moved something without `Time.DeltaTime` |
| `FNK2004` | subscribed to a static event and never unsubscribe |
| `FNK3001` | create or destroy entities inside a query loop |
| `FNK5001` | made a public field of a type the Inspector cannot save |

The [script analyzer page](../../../Github-Docs/Documentation/Scripting/Script-Analyzer.md) lists all of them.

## See what the code sees

```csharp GroundCheck.cs
using Funke;
using Funke.Graphics;
using Funke.Physics;

public class GroundCheck : EntityScript
{
    public float Distance = 0.6f;

    public override void OnUpdate()
    {
        if (Transform2D == null) return;
        Vector2 from = Transform2D.Position;
        bool grounded = Physics2D.RaycastCheck(from, Vector2.Down, Distance);

        Gizmo.Color = grounded ? Color.Green : Color.Red;
        Gizmo.DrawLine(from, from + Vector2.Down * Distance);
    }
}
```

A gizmo lasts one frame, so draw it every frame. **F8** in a running game shows all physics shapes.

## Commands of your own

A static method marked with `[DevCommand]` can be called from the game's console, from tests and from the command line.

```csharp Cheats.cs
using Funke;

public static class Cheats
{
    [DevCommand("player.teleport", Description = "Moves the player to x,y")]
    public static string Teleport(Vector2 position)
    {
        Entity? player = Entity.FindByName("Player");
        if (player?.Transform2D == null) return "no player in this scene";
        player.Transform2D.Position = position;
        return $"player is at {position}";
    }
}
```

With the editor open, `funke editor exec "player.teleport 3,4"` runs it from a terminal.

## Common symptoms

| What you see | Usual reason |
|---|---|
| A public field is null | It is not set in the Inspector, or the field was renamed after it was saved |
| `GetComponent<Rigidbody2D>()` returns null | The physics module is off, or the component is on another entity |
| `Transform2D` is null | The entity is 3D or a UI entity |
| A callback never runs | `override` is missing, the entity is disabled, or a system is not listed in the scene |
| 2D collisions are not reported | **Contact Events** is off on both colliders. A trigger needs `OnTriggerEnter2D` |
| It works once and breaks on the second Play | A static field or a static event still holds something from the last run |
| An edit changes nothing | The code does not compile, so the old version is still loaded |
| Changing `post.Bloom.Intensity` does nothing | Effect settings are copies. Read them into a variable, change it, assign it back |

## Tests

`funke test` plays a scenario with fixed time steps and checks conditions you write down. The [testing manual](../../../Github-Docs/Documentation/Editor/Testing.md) explains it.
