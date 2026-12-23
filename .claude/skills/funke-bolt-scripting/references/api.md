# Funke API from Bolt

Reference for `funke-bolt-scripting`. Names come from `Funke-BoltScriptCore/Source/Funke/` and from the declarations the editor writes to `<project>/.funke/Bolt/`. When a member is in doubt, search those declarations: they are the exact surface the compiler accepts. Names that begin with `Fk` are internal; never call them.

## Imports

| Import | Gives |
|---|---|
| `import Funke` | `EntityScript`, `SceneSystem`, `GlobalSystem`, `Component`, `DataAsset`, `Entity`, `Scene`, `SceneManager`, transforms, built-in components, `Input`, `Time`, `Log`, `Application`, `Engine`, `Window`, `AssetManager`, `PlayerPrefs`, `SaveData`, `Localization`, `DevConsole`, math types, attributes |
| `import Funke.UI` | `Button`, `Slider`, `Toggle`, `Dropdown`, `InputField`, `ScrollRect`, `Scrollbar`, `Image`, `RectTransform`, layout groups, `WidgetEvent<T>` |
| `import Funke.Coroutines` | `WaitForSeconds`, `WaitForFrames`, `WaitForNextFrame`, `WaitForFixedUpdate`, `WaitUntil` as awaitable structs |
| `import System.Threading.Tasks` | `Task<void>`, `Task<T>` for coroutines |
| `import Funke.Components` | `IComponent` for native structs |
| `import Funke.Jobs` | `IJob`, `IJobQuery`, `Job`, `JobHandle`, `JobContext`, `ParallelReducer<T>`, atomics, `[WithAll]`, `[WithoutAll]`, `[EnabledFilter]` |
| `import Funke.Native` | `NativeTransform2D`, `NativeSpriteRenderer` |
| `import Funke.Collections.Native` | native containers such as `NativeArray<T>`, `NativeList<T>` |
| `import Funke.Physics` | `Physics2D`, `Physics3D`, `RaycastHit2D`, `RaycastHit3D` |
| `import Funke.Graphics` | `Renderer2D`, `Gizmo`, `Png` |
| `import Funke.Editor` | `EditorWindow`, `EditorGUI`, `[EditorWindow]` |

A file can hold several types and free functions. A namespace is declared as `namespace Gameplay;` and used from another file with `import Gameplay`.

## Members of the script bases

`EntityScript` derives from `Component`.

| Member | Notes |
|---|---|
| `Entity`, `Transform2D`, `Transform3D` | the own entity and its transforms. Check `HasComponent<Transform2D>()` when the transform may be absent |
| `GetComponent<T>()`, `AddComponent<T>()` | return `T?` |
| `TryGetComponent<T>(T?& component)`, `HasComponent<T>()`, `RemoveComponent<T>()` | return `bool` |
| `GetScript(string name)`, `GetComponent(string name)` | dynamic lookup: `EntityScriptRef?` and `NamedComponentRef?` (`As<T>()`) |
| `GetRefOrThrow<T>()`, `GetNativeComponentReadOnly<T>()` | native struct storage: `T&`, and a handle with `HasValue` and `Value` |
| `Create()`, `Create(name)`, `Create(name, parent)`, `Create2D(...)`, `Create3D(...)` | new entity |
| `Instantiate(source, parent)`, `Instantiate(source, position, rotation, parent)`, `Instantiate2D(...)`, `Instantiate3D(...)` | clone an entity or prefab reference |
| `Destroy(entity)`, `FindEntityByName(name)`, `Print(text)` | `FindEntityByName` returns `Entity?` |
| `RunCoroutine(method)`, `WaitForNextFrame()`, `WaitForFrames(n)`, `WaitForSeconds(s)`, `WaitForFixedUpdate()`, `WaitUntil(predicate)`, `DestroyToken` | coroutines; each wait accepts a `System.Threading.CancellationToken` |

`SceneSystem` and `GlobalSystem` have the same create, instantiate, destroy, print and coroutine members, and no entity. `SceneSystem` adds `Scene`, `Query<T>()`, `Query<A, B, ...>()` and `Enabled`.

## Entity

| Member | Notes |
|---|---|
| `ID`, `Name`, `IsValid`, `IsEnabled`, `IsEnabledInHierarchy`, `IsStatic`, `Layer` | `Layer` is a `PhysicsLayer` |
| `Parent`, `Child`, `GetChildAt(i)`, `GetChildren()`, `ChildCount`, `SetParent(parent, worldPositionStays = true)` | `Parent` is `Entity?` |
| `Transform2D`, `Transform3D`, component calls as on the script base | |
| `Destroy()`, `Destroy(float delay)` | |
| `AddNativeComponent<T>()`, `HasNativeComponent<T>()`, `RemoveNativeComponent<T>()`, `GetRefOrThrow<T>()` | native structs |
| static `Create(...)`, `Create2D(...)`, `Create3D(...)`, `Instantiate(...)`, `FindByName(name)`, `FromID(id)`, `FromPrefabGUID(guid)`, `DestroyAll(System.Span<ulong> ids)`, `CreateWith<T...>()`, `CreateWithNative<T...>()` | write `Funke.Entity.` inside a script |

`Transform2D`: `Position`, `LocalPosition`, `Scale`, `LocalScale`, `Rotation` and `LocalRotation` in degrees, `Up`, `Right`. `Transform3D`: `Position`, `LocalPosition`, `Rotation` (Euler degrees, `Vector3`), `LocalRotation` and `WorldRotation` (`Quaternion`), `Scale`, `Forward`, `Right`, `Up`, `Translate`, `Rotate`, `TransformPoint`, `InverseTransformPoint`.

## Statics

| Class | Members |
|---|---|
| `Time` | `DeltaTime`, `UnscaledDeltaTime`, `FixedDeltaTime`, `ElapsedTime`, `RealtimeSinceStartup`, `TimeScale`, `FrameCount` |
| `Input` | `GetKey`, `GetKeyDown`, `GetKeyUp`, `ConsumeKey` (`KeyCode`; the UI ignores this press), `ConsumeGamepadButton`, `GetMouseButton`, `GetMouseButtonDown`, `GetMouseButtonUp` (`MouseButton`), `MousePosition`, `GetMouseDelta()`, `GetScrollWheelDelta()`, `GetAxis()`, `GetAxisRaw()`, `TouchCount`, `GetTouch(i)`, `IsGamepadConnected`, `GetGamepadButton`, `GetLeftStick`, `GetRightStick`, `Acceleration`, `Gyroscope`; events `KeyDown`, `KeyUp`, `MouseDown`, `MouseUp`, `MouseScroll`, `MouseMove`, `CharEntered` |
| `Log` | `Trace`, `Info`, `Warn`, `Error`, `Print`; event `LogMessage` |
| `Application` | `Quit()`, `Platform`, `IsEditor`, `IsAutomatedRun`, `TargetFrameRate`, `ScreenWidth`, `ScreenHeight`, `SafeArea`, `ClipboardString`, `RequestPermission`, `GetPermissionState`, `PersistentDataPath`, `Version`; events `Started`, `Paused`, `Quitting`, `PlayModeExited` |
| `Engine` | `Version`, `Platform`, `BuildConfiguration`, `GraphicsApi`, `GpuRenderer` |
| `Window` | `Width`, `Height`, `Title`, `IsFullScreen`, `Minimize()`, `Maximize()`; events `Resized`, `FocusChanged` |
| `SceneManager` | `GetActiveScene()`, `LoadScene(name or guid, LoadSceneMode)`, `LoadSceneAsync`, `PreloadSceneAsync`, `UnloadScene`, `ReloadScene`, `SetActiveScene`, `IsSceneLoaded`, `GetLoadedScenes()`, `EnableGlobalSystem<T>()`, `DisableGlobalSystem<T>()`; events `SceneLoaded`, `SceneUnloaded` |
| `AssetManager` | `Load<T>(path)`, `LoadByGUID<T>(ulong)`, `LoadAsync<T>`, `FindAll<T>(prefix)`, `GetGUID(path)`; `T` is `Texture`, `Audio`, `Font`, `Material`, `Mesh`, `AnimationClip`, `AnimatorController` |
| `PlayerPrefs` | `SetInt`, `SetLong`, `GetLong`, `SetFloat`, `SetString`, `SetBool`, `GetInt`, `GetFloat`, `GetString`, `GetBool`, `HasKey`, `DeleteKey`, `Save()` |
| `SaveData` | `Save<T>(slot, value)`, `TryLoad<T>(slot, T?& value)`, `Load<T>(slot, fallback)`, `SaveVersioned`, `TryLoadVersioned`, `Exists`, `Delete`, `GetSlots()` |
| `Localization` | `Get(key)`, `Format(key, args)`, `SetLanguage(code)`, `CurrentLanguage`; event `LanguageChanged` |
| `Physics2D` | `Raycast`, `RaycastCheck`, `OverlapCircle`, `OverlapCircleAll`, `OverlapBox`, `OverlapBoxAll`, `ContainsPoint`, `Gravity` |
| `Physics3D` | `Raycast(origin, direction, RaycastHit3D& hit, maxDistance)`, `RaycastFromScreen`, `CheckSphere`, `Gravity` |
| `DevConsole` | `Register(name, handler, description)`, `Unregister(name)`, `Execute(line)`; attribute `[DevCommand("name", "description")]` on a static method |
| `AndroidBridge` | `IsAvailable`, `Call(javaClass, method, argument)`, `Subscribe(channel, handler)` |

Subscribe and unsubscribe static events with a method group: `Window.Resized += OnResize;` and `-=` in `OnDestroy`. The host raises each `Application` event once per loaded script module.

`Collision2D`: `Self`, `Other`, `EntityA`, `EntityB`, `ContactPoint`, `IsTrigger`. `Collision3D`: `Self`, `Other`, `ContactPoint`, `Normal`, `RelativeVelocity` (`Other` minus `Self`, before the impact), `IsTrigger`.

Casts to text are explicit or by concatenation: `(string)value`, `"n=" + count`. `Color(vector4)` converts a `Vector4`; `SpriteRenderer.Color` is a `Vector4`.

## Field attributes

`[ShowInEditor("Display name", readOnly)]`, `[EditorReadOnly]`, `[EditorIgnore]`, `[HideFromEditor]`, `[Header("Text")]`, `[Space(8.0f)]`, `[ToolTip("Text")]`, `[ClampValue(min, max)]`, `[EnabledIf("Field")]` or `[EnabledIf("Field", value)]`. On static methods: `[ResetOnPlay]`, `[DevCommand]`. Stored field types are primitive values, strings, vectors, colors and entity or component references. Data assets also store enum fields.

## Scene system and queries

```bolt
import Funke

public class Regen : SceneSystem {
    public int PerSecond = 1;
    private float timer;

    public override void OnUpdate() {
        timer += Time.DeltaTime;
        if (timer < 1.0f) return;
        timer = 0.0f;
        for (Health health : Query<Health>()) health.Points += PerSecond;
        for (var row : Query<Transform2D, Health>()) {
            if (row.Get<Health>().Points > 100) row.Entity.Destroy();
        }
    }
}
```

- A single-type query yields the component. A multi-type query yields rows with `row.Get<T>()` and `row.Entity`.
- Builder calls: `With<T, ...>()`, `Without<T, ...>()`, `EnabledOnly()`, `DisabledOnly()`, `IncludeDisabled()`, `WithCondition((Health h) => h.Points > 0)`, `WithEntity()` (indexable result with `Length`).
- `Scene.GetSingleton<T>()` returns the first match as `T?`.
- Toggle systems with `Scene.EnableSystem<T>()`, `DisableSystem<T>()`, `IsSystemEnabled<T>()`.

## Global system and static state

```bolt
import Funke

public class Session : GlobalSystem {
    private static int score;
    [ResetOnPlay] private static void ResetScore() { score = 0; }

    public override void OnInitialize() { Log.Info("Session ready"); }
    public override void OnUpdate() {
        if (Input.GetKeyDown(KeyCode.Escape)) Application.Quit();
    }
}
```

## Coroutines and hot reload state

```bolt
import Funke
import Funke.Coroutines
import System.Threading.Tasks

public class Blinker : EntityScript, IHotReloadState
{
    private int blinks = 0;

    public override void OnStart() { RunCoroutine(Blink); }

    private async Task<void> Blink()
    {
        SpriteRenderer? sprite = GetComponent<SpriteRenderer>();
        if (sprite == null) return;
        SpriteRenderer renderer = sprite.Value;
        for (int i = 0; i < 3; i++) {
            renderer.FlipX = !renderer.FlipX;
            blinks += 1;
            await WaitForSeconds(0.5f);
        }
    }

    public void CaptureReloadState(ReloadState state) { state.Set<int>("blinks", blinks); }
    public void RestoreReloadState(ReloadState state)
    {
        int saved;
        if (state.TryGet<int>("blinks", saved)) blinks = saved;
    }
}
```

- The method is `async Task<void>` and is passed to `RunCoroutine` as a method group or as a lambda: `RunCoroutine(() => Observe(target))`.
- Both forms work: `await WaitForSeconds(0.5f)` and `await new WaitForSeconds(0.5f)`.
- Give locals that live across an `await` an explicit type.
- Destroying the owner cancels pending waits and runs `finally` blocks.
- `ReloadState.Set<T>` and `TryGet<T>` accept `bool`, `int`, `uint`, `long`, `ulong`, `float`, `double` and `string`. `RestoreReloadState` runs after the startup callbacks and before the next update.

## UI events

```bolt
import Funke
import Funke.UI

public class Menu : EntityScript {
    public Funke.Entity? StartButton;
    private Button? button;

    private void OnClick(Button source) { SceneManager.LoadScene("Level1"); }

    public override void OnStart() {
        if (StartButton == null) return;
        Funke.Entity owner = StartButton.Value;
        button = owner.GetComponent<Button>();
        if (button != null) button.Value.Clicked.Subscribe(OnClick);
    }
    public override void OnUpdate() {
        if (button != null && button.Value.WasClicked) Log.Info("clicked this frame");
    }
    public override void OnDestroy() {
        if (button != null) button.Value.Clicked.Unsubscribe(OnClick);
    }
}
```

Widget events: `Button.Clicked`, `ClickDown`, `ClickUp`, `Pressed`; `Slider.ValueChanged` (`float`); `Toggle.ValueChanged` (`bool`); `InputField.ValueChanged` (`string`), `Select`, `Deselect`. The second form is `slider.Events.ValueChanged += OnSlider;` with `-=` to remove. Polling works too: `Button.WasClicked`, `Toggle.ValueChangedThisFrame`, `InputField.SubmittedThisFrame`.

## Native structs and jobs

```bolt
import Funke
import Funke.Components
import Funke.Jobs

public struct Distance : IComponent {
    public float Value;
}

public struct Advance : IJobQuery {
    public float Step;
    public void Execute(Distance& item) { item.Value += Step; }
}

public class Driver : EntityScript {
    public override void OnStart() { Entity.AddNativeComponent<Distance>(); }
    public override void OnUpdate() {
        Scene scene = SceneManager.GetActiveScene().Value;
        Advance job;
        job.Step = Time.DeltaTime;
        scene.ScheduleParallel<Advance>(job, 64).Complete();
        Distance& mine = GetRefOrThrow<Distance>();
        if (mine.Value > 10.0f) mine.Value = 0.0f;
    }
}
```

- `scene.ScheduleParallel<T>(job, batchSize)` and `scene.Schedule<T>(job)` return a `JobHandle`. Call `Complete()` before conflicting changes; it rethrows job failures.
- A query job's `Execute` may take a leading `int row`, then component references. Filters are attributes on the struct: `[WithAll(typeof(T))]`, `[WithoutAll(typeof(T))]`, `[EnabledFilter(EnableMode.EnabledOnly)]`.
- `Job.Schedule(() => {})`, `Job.ScheduleParallelFor(length, body, batchSize)`, `Job.ParallelFor(length, body)`, `Job.CombineDependencies(...)` run on the engine's worker pool.
- `scene.QueryRef<T>()` gives writable native columns; `ForEachChunk<Visitor>(visitor)` calls `void Execute(System.Span<T> chunk)` on the visitor struct. Use the span only inside that call.
- Structural changes from jobs go through an `EntityCommandBuffer`: `Create()`, `Instantiate(prefab)`, `Destroy(entity)`, `AddComponent<T>(entity, data)`, `SetEnabled`, `AsParallelWriter()`, `Playback()`, `Dispose()`. Bulk spawn: `CreateEntitiesWith<T>(System.Span<T>(values))` and `PlaybackInto(System.Span<ulong>(ids))`.
- References and rows are borrowed. Reacquire them after any structural change. A query enumerator's borrow ends on disposal or when the callback returns.
- `RuntimePoints2D` (`Create`, `Translate`, `ReadPositions`, `Destroy`, `CountAlive` on a `ulong[]` of ids) handles transient 2D points without full entities. Such points have no `Transform2D` and are not saved.

## Data assets and editor windows

```bolt
import Funke

[CreateDataAsset("Items/Definition")]
public class ItemDefinition : DataAsset {
    public int Count = 4;
    public string Label = "initial";
    public override void OnValidate() { if (Count > 8) Count = 8; }
}
```

A script references it with a field `public ItemDefinition? Config;` and reads `Config.Value` after a null test.

```bolt
import Funke.Editor

[EditorWindow("Probe", "Tools/Probe", 360, 240)]
public class ProbeWindow : EditorWindow {
private:
    int draws;
public:
    override void OnOpen() { draws = 0; }
    override void OnGUI() { draws++; }
    override void OnClose() { }
}
```

## C# components from Bolt

Declare a field with the C# type name and import its namespace: `public Vitals? Target;`. Bolt reaches public numeric, Boolean, string, vector and color fields and properties, entity and component references, and `Task`, `Task<T>` (results `int`, `uint`, `long`, `ulong`, `float`, `double`, `bool`, `string`) and `CancellationToken` members, which can be awaited. C# methods are not callable.

## Legacy procedural scripts

A file with `public static class Program { public int Main() { ... } }` runs once per enabled attachment per update, with fresh globals and locals each call. It can `import Funke` for the static APIs or declare the low-level host functions (`extern "C" ulong FunkeEntity(ulong a, ulong b);` and the others in the table of `Github-Docs/Documentation/Scripting/Bolt.md`, section Procedural entry points). This is the only script form verified on Web so far. Write new gameplay as `EntityScript` unless a Web or Android export with a released SDK is required.
