---
name: funke-bolt-scripting
description: "Write Funke game scripts in Bolt, the engine's second script language: when to pick Bolt over C# or native C++, the Funke.Scripting.Bolt module and SDK, EntityScript, SceneSystem and GlobalSystem callbacks, Inspector fields, syntax traps, checking with bolt check, hot reload, and the platforms where Bolt runs or does not export. Use when a project contains .bolt files, when the user asks for Bolt, or when a Bolt script does not compile, run or export."
---

# Bolt scripts

Bolt is a compiled language with C#-like syntax and C++-like value semantics. Scripts are `.bolt` files under `Assets/`. The engine API uses the C# names, with the differences below. API tables and more examples: `references/api.md` next to this file.

## Which language

| Situation | Use |
|---|---|
| Default gameplay, packages with a `csharp` layer, Android, iOS or Web targets | C# (`funke-scripting-guide`) |
| Hot loops over many entities | native C++ (`funke-native-performance`) |
| The user asks for Bolt, a desktop game without the .NET runtime, edits that reload in milliseconds | Bolt |

## Setup

- `project.json` `modules` must contain `Funke.Scripting.Bolt` (on in new projects; `funke package add` or `remove` switches it). With it off, attached Bolt scripts never run, the log says `Bolt scripting is off for this project`, and `funke validate` and exports reject every `.bolt` file.
- The editor and CLI need the Bolt desktop SDK: beside the executable, then `BOLT_SDK_ROOT`, then `%LOCALAPPDATA%/Programs/Bolt-SDK`. Without it the log says `Install the Bolt desktop SDK or set BOLT_SDK_ROOT to its directory`.
- Opening a project writes `bolt.proj` in its root and API declarations to `.funke/Bolt/`. Never edit the declarations. An own `bolt.proj` must list the source roots `Assets` and `.funke/Bolt`.
- Create with **Create > Bolt Script** or write the file. Scenes and prefabs store the script asset GUID, so move the `.meta` with the file. Scene JSON: `"Scripts": [{"className": "<GUID from the .meta>", "type": "Bolt"}]`.

## Entity script

```bolt
import Funke

public class Mover : EntityScript
{
    public float Speed = 4.0f;
    [ShowInEditor("Jumps")] private int jumps = 0;
    public Health? Target;

    public override void OnUpdate()
    {
        if (!HasComponent<Transform2D>()) return;
        Vector2 step = Input.GetAxis() * (Speed * Time.DeltaTime);
        Transform2D.Position = Transform2D.Position + step;
        if (Input.GetKeyDown(KeyCode.Space)) jumps += 1;
        if (Target != null) {
            Health health = Target.Value;
            if (health.Points <= 0) Entity.Destroy();
        }
    }
}
```

`Health` is an own component, one file per type:

```bolt
import Funke

public class Health : Component {
    public int Points = 12;
}
```

## Kinds and callbacks

| Base | Registered | Callbacks |
|---|---|---|
| `EntityScript` | attached to an entity | `OnAwake`, `OnEnable`, `OnStart`, `OnUpdate`, `OnFixedUpdate`, `OnDisable`, `OnDestroy`, `OnApplicationStart/Paused/Quit`, `OnFocusChanged(bool)`, `OnCollisionEnter2D/Stay2D/Exit2D`, `OnTriggerEnter2D/Stay2D/Exit2D` (`Collision2D`), the same six with `3D` (`Collision3D`) |
| `SceneSystem` | scene Inspector | the first seven, `OnApplicationPaused/Quit`, `OnFocusChanged` |
| `GlobalSystem` | Project Settings | `OnEnable`, `OnInitialize`, `OnUpdate`, `OnFixedUpdate`, `OnDisable`, `OnApplicationPaused/Quit`, `OnFocusChanged`. No `OnAwake`, `OnStart`, `OnDestroy` |

A new script file is an `EntityScript`; change the base class to make a system. Attachments of one asset share statics. There is no `OnLateUpdate`. `Component`, native `IComponent` structs, `DataAsset` and `EditorWindow`: `references/api.md`.

## Inspector fields

Public scalar, string, vector and color fields appear, and optional references: `Funke.Entity?`, `Health?`, a data asset type, or a C# class derived from `Component` (import its namespace). `[ShowInEditor("Name")]` exposes a private field, `[EditorReadOnly]` locks it, `[EditorIgnore]` hides it. Values are applied before `OnAwake`.

## Syntax traps (each confirmed with `bolt check`)

- `import Funke`, not `using`, and no semicolon after it.
- Members are private unless marked. A callback is `public override void OnUpdate()`; a bare `void OnUpdate()` fails with `override cannot reduce public access`. Interface methods need `public` too.
- `GetComponent<T>()`, `AddComponent<T>()`, `FindEntityByName`, `Camera2D.Main` return `T?`. Test `!= null`, then copy `.Value` into a local.
- A setter on a temporary fails (BLT2252): `GetComponent<SpriteRenderer>().Value.FlipX = true` and `Transform2D.Position.X = 3.0f` do not compile. Use a local, and assign value types such as `Vector2` back.
- Inside a script `Entity` is the own entity, so static calls need the namespace: `Funke.Entity.Create("x")`, `Funke.Entity.FindByName("x")`.
- Collection loops are `for (var row : Query<Transform2D, Health>())`. There is no `foreach`.
- No `new` for values and exceptions: `Vector2(1.0f, 2.0f)`, `throw System.InvalidOperationException("text")`. Arrays use it: `new ulong[6]`. A struct local needs no initializer: `Advance job;`.

## Check, compile, reload

- `bolt check <project dir>` (the SDK's `bin/bolt.exe`) type-checks every script against `.funke/Bolt` without the editor. It prints `file:line:col: error BLTnnnn [stage]: text` and exits 1, or `OK: N source file(s) checked`. `--diagnostics json` is for tools. The Bolt SDK documents it, Funke does not. Run it after every edit.
- With automatic recompilation on, the editor polls loaded `.bolt` files once per second. An error shows its source location in the Log panel and the previous module keeps running.
- A successful edit creates fresh instances and reapplies Inspector values. Other fields restart, unless carried by `IHotReloadState` (`references/api.md`).
- `funke editor recompile` is documented for C# and C++ only. The manual rebuild also retries loaded Bolt files, but nothing says the command prints Bolt errors: read `funke editor logs` (`funke-cli-editor-bridge`).
- A runtime failure logs `<file> on entity <id> returned <code>: <text>`, tag `Bolt`.

## Where Bolt runs

| Target | State |
|---|---|
| Editor Play mode, Debug and Development desktop players | Fast-JIT: quick to reload, slower per frame than a Release export; the compiler adds about 80 MB of memory |
| Windows x64 Release export | Verified. Ahead-of-time compiled to `BoltModules/<GUID>.dll` plus `BoltRuntime.dll`. The build machine needs the Bolt SDK, LLVM and the MSVC libraries |
| Linux, macOS Release export | LLVM JIT in the player, library under `llvm/lib` |
| Android arm64 | Needs a platform package with `boltAot = "1"`, `BOLT_ANDROID_SDK`, API 29 or later. A procedural script passed (December 3, 2026). An `EntityScript` app passed (December 9, 2026) only with a compiler build that no SDK release contains; the released SDK fails on the generated C++ |
| Web | A procedural script passed in Chrome (Development). The `EntityScript` export failed and was not rebuilt since |
| iOS, visionOS | iOS export failed during code generation, no device run. visionOS has no Bolt backend |

Treat Bolt as desktop-only unless the user accepts that state.

## Limits

- Bolt cannot call C# methods or reach arbitrary C# objects. It reads and writes public fields and properties of C# `Component` classes and shares `IComponent` structs of matching layout. Nothing documents C# reading Bolt classes.
- Native `IComponent` structs hold plain values, also nested. Owning references and types with destructors are not allowed.
- Editor callbacks run under an instruction budget; the engine's benchmark splits its work into batches of 10,000 entities there.
- Editor Bridge transactional edits reject Bolt struct components.

Reference: `Github-Docs/Documentation/Scripting/Bolt.md`, `Engine-Core/Engine-Modules.md`, fixtures in `Tests/Fixtures/BoltScripts/`.
