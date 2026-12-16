# Script analyzer

Every Funke C# project runs the **Funke script analyzer** when it compiles. It reports code that compiles but does not do what you expect in Funke: names from other engines, per-frame lookups, missing delta time, blocking waits and fields the Inspector cannot save. The findings are ordinary compiler warnings with the ids `FNK1001`–`FNK5002`. They never stop a build or a hot reload.

## Where the warnings show up

| Where | How |
|-|-|
| Editor hot reload | The Console lists them with file and line after each compile. The compile analyzes only the scripts that changed and keeps the earlier results for the rest. `funke editor logs --level warning` shows them from the command line. |
| `dotnet build <Name>.csproj` | Normal MSBuild warnings, `path(line,col): warning FNK2001: ...`. Name the `.csproj`: a project folder also holds `bolt.proj`, so a bare `dotnet build` fails. |
| Visual Studio, Rider, VS Code | Squiggles and the Error List while you type. |

The analyzer is `Packages/Funke-ScriptCore/Funke-ScriptCore.Analyzers.dll`. The project's `.csproj` imports `Packages/Funke-ScriptCore/Funke-ScriptCore.props`, which adds it. New projects get that import from `funke create`; the editor adds it to an existing project when it refreshes ScriptCore. The analyzer does nothing in projects that do not reference Funke-ScriptCore.

## Turning rules off

Change one rule in an `.editorconfig` next to the `.csproj`:

```ini
[*.cs]
dotnet_diagnostic.FNK2003.severity = none        # or suggestion, warning, error
```

Suppress a single finding in code:

```csharp
#pragma warning disable FNK4002 // the task is finished here
var value = m_Task.Result;
#pragma warning restore FNK4002
```

Turn the analyzer off for a whole project in the `.csproj`:

```xml
<PropertyGroup>
  <FunkeScriptAnalyzer>false</FunkeScriptAnalyzer>
</PropertyGroup>
```

## Rules

### FNK1001

**A method has a Unity callback name, or a Funke callback name without `override`.** Funke never calls `Update`, `Start`, `Awake`, `FixedUpdate`, `OnCollisionEnter` and so on. The warning names the Funke callback to override instead, for example `OnUpdate`, `OnStart`, `OnAwake`, `OnFixedUpdate` or `OnCollisionEnter2D(Collision2D collision)`. A method named like a Funke callback but missing `override` (`void OnUpdate()`) is also never called. Methods whose parameter list does not match the callback, such as `Start(bool restart)`, are not reported.

### FNK1002

**A name from another engine does not exist in Funke.** Reported next to the compiler error for an unknown name such as `transform`, `gameObject`, `Debug.Log`, `StartCoroutine`, `velocity`, `AddForce` or `SetActive`, with the Funke name to use instead. A member that exists with different capitalisation gets the correct spelling. This rule only adds hints to code that does not compile.

### FNK2001

**A component or asset is looked up every frame.** `GetComponent`, `TryGetComponent`, `GetScript`, `HasComponent` and `FindEntityByName` on the script's own entity, as well as `Entity.FindByName`, `AssetManager.Load*` and `FindAll`, inside `OnUpdate` or `OnFixedUpdate`. Look it up once in `OnStart` and keep it in a field. Lazy caching is not reported: `m_Body ??= GetComponent<Rigidbody2D>()`, an assignment to a field, or a call inside `if (m_Field == null)`.

### FNK2002

**A one-frame input edge is read in `OnFixedUpdate`.** `Input.GetKeyDown`/`Up`, `GetMouseButtonDown`/`Up` and `GetGamepadButtonDown`/`Up` are true for one rendered frame. Fixed steps can run zero or several times per frame, so the press can be missed or seen twice. Read it in `OnUpdate` and keep a flag for the next fixed step.

### FNK2003

**A position or rotation moves by a fixed amount per frame.** `+=` or `-=` on `Position`, `LocalPosition`, `Rotation` and related transform members inside `OnUpdate` or `OnFixedUpdate`, without `Time.DeltaTime`, `Time.FixedDeltaTime` or a variable named like `dt`, `delta`, `step` or `elapsed` in the expression. Movement then depends on the frame rate. This rule is a heuristic: a deliberate per-frame step can be silenced with `#pragma`.

### FNK2004

**A static event is subscribed but never unsubscribed.** `SomeType.Event += Handler` with no matching `-=` in the same class. The handler keeps the destroyed script alive and keeps running after a scene change or hot reload. Unsubscribe in `OnDestroy` or `OnDisable`. `GlobalSystem` classes are not reported, because they live as long as the app.

### FNK3001

**Entities are created or destroyed while a query is being iterated.** `Destroy`, `AddComponent`, `RemoveComponent` (and their native-component versions), `Entity.Create*` or `Instantiate*` inside a `foreach` over a scene query (`QueryRef`, `Query`, `EntityQueryResult`). This changes the storage the loop is reading. Record the changes in an `EntityCommandBuffer` and play it back after the loop.

### FNK4001

**`async void` in a script.** An exception in an `async void` method cannot be caught by the caller and ends up as an unobserved error. Return `Task`, or use a coroutine.

### FNK4002

**A script blocks the main thread on a task.** `Task.Result`, `.Wait()`, `GetAwaiter().GetResult()` or `Thread.Sleep` freezes the game until the task finishes, and deadlocks if the task needs the main thread. Use `await` or a coroutine instead. A task the code has checked before, with `IsCompleted`, `IsCompletedSuccessfully`, `IsFaulted`, `IsCanceled`, `Status` or an earlier `await` (for example `await Task.WhenAll(a, b)`), is not reported.

### FNK4003

**Engine API is used on a worker thread.** Code inside `Task.Run`, `Task.Factory.StartNew`, `ThreadPool`, `Parallel` or `Funke.Jobs` lambdas that touches `Input`, `Time`, `SceneManager`, `AssetManager`, `Physics2D`/`Physics3D`, `PlayerPrefs`, `SaveData` and other main-thread services, or members of entities, components and scripts. These are not thread-safe. Copy the values you need into locals before starting the work and apply the results on the main thread.

### FNK5001

**The Inspector cannot show or save a field.** A public field (or a `[ShowInEditor]` field or property) of a script, Data Asset or component has a type Funke does not serialize: delegates, `HashSet`, dictionaries whose keys are not strings, nullable value types, `Font`, and other classes without a public parameterless constructor. The value keeps its default at runtime even when a scene sets it. Change the type, or mark the field `[HideFromEditor]` if it is runtime-only. Supported: numbers, `bool`, `string`, enums, vectors, `Quaternion`, `Color`, `Entity`, assets, components, Data Assets, arrays and lists of these, `Dictionary<string, T>` with number, `bool`, `string` or enum values, and plain classes or structs with supported fields. Public properties without `[ShowInEditor]` are not reported. See [Exposing fields to the Inspector](Scripting.md#exposing-fields-to-the-inspector).

### FNK5002

**A `[DevCommand]` method cannot be called from the console.** Dev commands must be `static` and not generic. Their parameters may be `string`, `bool`, `int`, `long`, `float`, `double`, `Vector2`, `Vector3`, an enum, or a single `string[]` that receives all arguments.
