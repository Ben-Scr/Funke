---
name: funke-script-debugging
description: "Find and fix problems in Funke game scripts: logging, compiler errors and how to trigger a compile, DevCommand test hooks and the developer console, gizmos, runtime statistics, reading the log, and the usual causes of null fields and silent failures. Use when a script does not compile, throws, does nothing, or when adding test hooks to a game."
---

# Debugging scripts

## Compile first

| Situation | Command |
|---|---|
| An editor is open on the project | `funke editor recompile --project <root>` prints C# and C++ compiler errors and the C# warnings (FNK analyzer included) |
| No editor | `dotnet build <Project>.csproj -c Release` in the project folder |
| Check the whole project (scenes, references, shaders) | `funke validate --project <root>` |

In a project opened or created before 2026-12-16, a bare `dotnet build` fails on `bolt.proj` (MSB4025): name the `.csproj`, or open the project once so Funke writes its `Directory.Build.rsp`.

A compile error keeps the previous assembly loaded, so the game may still run with old code. Do not test until the compile is clean. Stale engine API after an engine rebuild shows as "reload refused": run `funke package refresh`.

## Analyzer warnings (FNK)

Every compile also runs the Funke script analyzer. Its findings are warnings, so the build succeeds, but each one is a bug in a Funke game. Read and fix them before testing:

- With an editor open: `funke editor recompile --project <root>` prints them after the compile result.
- Without one: the `dotnet build <Project>.csproj` output, `path(line,col): warning FNKxxxx: ...`.

| Id | Means | Fix |
|---|---|---|
| FNK1001 | Unity callback name (`Update`, `Start`, `OnCollisionEnter`) or a Funke callback without `override` | `public override void OnUpdate()` and so on; the warning names it |
| FNK1002 | name from another engine (`transform`, `velocity`, `Debug.Log`) next to a compile error | use the name in the warning, check with `funke api` |
| FNK2001 | `GetComponent`/`FindByName`/`AssetManager.Load` every frame | look it up in `OnStart` into a field, or `m_X ??= GetComponent<T>()` |
| FNK2002 | `GetKeyDown`/`Up` in `OnFixedUpdate` | read it in `OnUpdate`, keep a flag |
| FNK2003 | `Position +=` without delta time in `OnUpdate`/`OnFixedUpdate` | multiply by `Time.DeltaTime` (heuristic: silence a deliberate step with `#pragma`) |
| FNK2004 | static event `+=` without `-=` | unsubscribe in `OnDestroy`/`OnDisable` |
| FNK3001 | `Destroy`/`AddComponent`/`Create` inside a query `foreach` | record in an `EntityCommandBuffer`, play back after the loop |
| FNK4001 | `async void` | return `Task`, or use a coroutine |
| FNK4002 | `.Result`, `.Wait()`, `Thread.Sleep` on the main thread | `await`, a coroutine, or check `IsCompleted` first |
| FNK4003 | engine API inside `Task.Run`/`Parallel`/job lambdas | copy values into locals first, apply results on the main thread |
| FNK5001 | field type the Inspector cannot save | change the type (`funke-script-fields`) or `[HideFromEditor]` |
| FNK5002 | `[DevCommand]` not static, generic, or with unsupported parameters | static method; string, bool, int, long, float, double, Vector2/3, enum or one `string[]` |

Turn a rule off only when the code is deliberate: `#pragma warning disable FNKxxxx` around the line, or `dotnet_diagnostic.FNKxxxx.severity = none` in `.editorconfig`. Docs: `Github-Docs/Documentation/Scripting/Script-Analyzer.md`.

## Logging

```csharp
using Funke;

public class Probe : EntityScript
{
    public override void OnStart()
    {
        Print("started");                       // same as Log.Info, with file and line
        Log.Warn("low health");
        Log.Error($"missing prefab on {Entity.Name}");
    }
}
```

`Log.Trace`, `Info`, `Warn`, `Error` accept a string or any object. An interpolated string passed straight to `Log.*` or `Print` formats numbers with the invariant culture (`t=0.2`, never `t=0,2`), so log lines that tests grep or parse look the same on every system language; `ToString()` and `string.Format` keep the current culture. Output goes to the editor's Log panel and to the log file: `%LOCALAPPDATA%\Funke\Logs\<exe>.log` (`Funke-UIEditor.log`, `Funke-Runtime.log`). From an open editor: `funke editor logs --level warning --tail 50`.

An exception inside a callback is caught by the engine, logged with its stack trace, and the game continues. A script that "does nothing" has often thrown in `OnStart`: read the log before changing code. Do not log every frame; it floods the file and costs frame time.

## Dev commands

A `[DevCommand]` is a static method callable from the in-game console, from `--exec`, from input scripts and from `funke editor exec`. Add them while writing the feature; they are how tests reach a state.

```csharp
using Funke;

public static class GameCommands
{
    [DevCommand("coins.add", Description = "Adds coins to the player")]
    public static string AddCoins(int amount)
    {
        Wallet.Coins += amount;
        return $"coins = {Wallet.Coins}";       // the return value is printed
    }

    [DevCommand("player.teleport")]
    public static void Teleport(Vector2 position)
    {
        Entity? player = Entity.FindByName("Player");
        if (player?.Transform2D != null) player.Transform2D.WorldPosition = position;
    }

    [DevCommand("game.state")]
    public static string State() => $"coins={Wallet.Coins} scene={SceneManager.GetActiveScene()?.Name}";
}

public static class Wallet { public static int Coins; }
```

- The method must be **static** and non-generic. Without a name the method name is used, lower-cased.
- Parameter types: `string`, `bool` (`on`/`off`, `true`/`false`), `int`, `long`, `float`, `double`, `Vector2` (`x,y`), `Vector3` (`x,y,z`), or a single `string[]` for free arguments. A trailing `string` takes the rest of the line.
- Call it: `funke editor exec "coins.add 50"`, `funke run --exec "coins.add 50; game.state"`, or an input-script step `{ "frame": 120, "command": "player.teleport 3,4" }`.
- Commands also work in Release builds when the console is enabled for the profile; do not ship ones that break the game for players.
- Runtime registration without an attribute: `DevConsole.Register("name", args => "result", "description")`, with `DevConsole.Unregister` on teardown.

Use a state-dump command (`game.state`) for assertions in tests, and drive the game with real input wherever the path to the outcome matters.

## Drawing and numbers

- `Gizmo` (namespace `Funke.Graphics`): `Gizmo.Color`, `DrawLine`, `DrawRay`, `DrawWireCircle`, `DrawWireSquare`, `DrawBox`, `DrawSphere`, `DrawArrow`, `DrawText`. Call every frame you want it visible.
- F8 in a running game shows physics shapes. The stats overlay shows frame time and counts in Development builds.
- `DebugStats.TryGetSnapshot(out var s)` gives frame time, entity count, live particles, loaded assets and memory, for a custom readout or a logged probe.
- `PerformanceTimer.StartNew()` (namespace `Funke.Collections`) measures a block: `timer.ElapsedSeconds`.

## When something is null or silent

| Symptom | Usual cause |
|---|---|
| A public field is null at runtime | not assigned in the Inspector; unsupported type (`Font`, interface, `FNK5001`); the field or class was renamed after saving; the referenced entity was deleted |
| `GetComponent<Rigidbody2D>()` is null | physics module not installed, or the component is on another entity |
| `Transform2D` is null | the entity is 3D, a UI entity (`RectTransform`), or has no transform |
| Callback never runs | misspelled name without `override`; entity disabled; `SceneSystem` not listed in the scene; `GlobalSystem` not in `project.json` |
| Collision callback never runs | neither collider has contact events on (`ContactEvents` in C#, `registerContacts` in JSON), collider layer 0, or it is a trigger and needs `OnTrigger…` |
| Works once, then breaks on second Play | static state or static event subscriptions left from the last session |
| Sprite is magenta or invisible | texture GUID does not match an asset; wrong sorting order; alpha 0 |
| Handler throws after a scene change | still subscribed to a static or UI event from a destroyed script |
| Nothing changes after editing a script | compile error, so the old assembly is still loaded |
| Edits to `post.Bloom.Intensity` have no effect | value struct: copy, change, assign back |

## Inspecting a running game

`funke editor status`, `funke editor entities --name Player --json`, `funke editor inspect --scene-id <id> --entity-id <id> --component "script:type:Player" --json` read live state from an open editor without touching the window (`funke-cli-editor-bridge`). A debugger can attach to the editor or runtime process; Debug builds (`funke build --debug`) include symbols.

## Proving it works

A script is done when a run shows it: `funke test` for an asserted scenario, or `funke run --input-script … --screenshot-at …` plus the log (`funke-cli-testing`). State what was run and what was not checked.

Reference: `Github-Docs/Documentation/Editor/Testing.md` (Developer console, Your own commands), `funke-debug` and `ai-debug-logs` for crashes and engine-side logs.
