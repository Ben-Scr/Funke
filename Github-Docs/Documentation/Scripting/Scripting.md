# Scripting

For Development-only frame timings, geometry, memory, scene counters and loaded assets, see [Debug statistics](../Engine-Core/Debug-Statistics.md).

Funke supports **C#, native C++ and Bolt** gameplay scripts in the same desktop project. New Bolt assets derive from `EntityScript` and attach to an entity by asset GUID. See [Bolt setup, scripting API and benchmarks](Bolt.md). Write scripts to move the player, spawn enemies, handle UI and manage game state in the language that fits your project. The native engine's C++20 implementation does not restrict game development to C++.

A project chooses its script languages with the [engine modules](../Engine-Core/Engine-Modules.md#script-languages) `Funke.Scripting.CSharp` and `Funke.Scripting.Bolt`; both are on in a new project. A language that is off never starts its runtime and stays out of exports, which removes the .NET runtime from a game without C#. Native C++ scripts need neither.

The first sections cover C# with `EntityScript`, `SceneSystem` and `GlobalSystem` (.NET 10 on desktop). For C++ gameplay in the editor, jump to [Native C++ scripts](#native-c-scripts), which covers `NativeScript`, Inspector fields and native compilation/reload. C++ is a supported gameplay workflow, not limited to performance optimizations. For a C++ application using the SDK directly, see the [native application guide](../../../Funke-Engine/README.md). Platform runtime differences are documented in [Known Limitations](../Known-Limitations.md).

Visual Studio IntelliSense for Funke game projects requires Visual Studio 2026 (18.0+) because Visual Studio 2022 cannot evaluate `net10.0` projects. VS Code or Rider can use the installed .NET 10 SDK instead.

**Script editor:** Editor Preferences › Scripting › External Script Editor lists every detected Visual Studio, VS Code, JetBrains Rider and IntelliJ IDEA installation (standalone installer, JetBrains Toolbox 1.x and 2.x), each version on its own. Double-clicking a script or a console error opens the file at that line; Rider opens the project's `.sln`, IntelliJ IDEA the project folder. IntelliJ IDEA has no C# language support, so you get editing without code completion; use Rider for that.

If you just want the short version: make a class that inherits from `EntityScript`, override `OnUpdate`, attach it to an entity in the editor, and press Play.

---

## The three kinds of script

Funke's C# API has three script base classes, each with a different **scope**:

|Base class|Scope|Use it for|
|-|-|-|
|**EntityScript**|One entity|Behavior for a specific object — a player, an enemy, a pickup.|
|**SceneSystem**|One scene|Logic over a whole scene — spawning waves, scoring, scene-wide rules.|
|**GlobalSystem**|The whole app|State that survives scene changes — a game manager, audio settings, save data.|

Pick the smallest scope that fits. Most gameplay is `EntityScript`; reach for `SceneSystem` when you need to work with *many* entities at once, and `GlobalSystem` for things that must persist between scenes.

---

## Your first script

In the Project panel, choose **Create > C# Scripting > EntityScript**. This example moves an entity with a Transform 2D using WASD.

```csharp
using Funke;

public class PlayerController : EntityScript
{
    private float speed = 5.0f;

    public override void OnStart()
    {
        Print("PlayerController attached to: " + Entity.Name);
    }

    public override void OnUpdate()
    {
        var velocity = Vector2.Zero;

        if (Input.GetKey(KeyCode.W)) velocity.Y += 1.0f;
        if (Input.GetKey(KeyCode.S)) velocity.Y -= 1.0f;
        if (Input.GetKey(KeyCode.A)) velocity.X -= 1.0f;
        if (Input.GetKey(KeyCode.D)) velocity.X += 1.0f;

        if (velocity == Vector2.Zero) return;

        var transform = Entity.Transform2D;
        if (transform == null) return;
        transform.Position += velocity.Normalized() * speed * Time.DeltaTime;
    }
}
```

Notice three things:

* It inherits from `EntityScript`.
* `Entity` refers to the object this script is attached to.
* `Input`, `Time`, and `Transform` are part of the scripting API (covered below).

### Attaching a script to an entity

A script doesn't run until it's attached. In the editor, select an entity, open **Add Component**, and choose your script class, or drag its source file onto the Inspector. The engine stores the attachment in a `ScriptComponent`, creates an instance, and calls its lifecycle methods when the game plays.

---

## Lifecycle methods

The engine calls these methods at the right moments — you override the ones you need. The exact set varies slightly by script type.

**EntityScript** (per entity):

```csharp
public override void OnAwake() { }          // created, before OnStart
public override void OnStart() { }           // first frame, after everything is loaded
public override void OnUpdate() { }          // every frame
public override void OnFixedUpdate() { }     // every fixed (physics) step
public override void OnDestroy() { }         // entity/script destroyed
public override void OnEnable() { }          // enabled
public override void OnDisable() { }         // disabled

// Physics collisions (need a Rigidbody2D + collider):
public override void OnCollisionEnter2D(Collision2D c) { }
public override void OnCollisionStay2D(Collision2D c) { }
public override void OnCollisionExit2D(Collision2D c) { }

// Trigger overlaps (one collider has "Sensor" enabled; sensors don't block movement):
public override void OnTriggerEnter2D(Collision2D other) { }
public override void OnTriggerStay2D(Collision2D other) { }
public override void OnTriggerExit2D(Collision2D other) { }
```

Triggers fire on both entities involved, so a pickup can react in its own script (`other.Other` is the entity that touched it). At least one of the two needs a Rigidbody2D, as with collisions.

An entity that starts disabled has no script instances yet. When it is enabled during play (`entity.IsEnabled = true`, or its parent turns on), its scripts are created on the spot: scene field values first, then `OnAwake` and `OnEnable`; `OnStart` follows before its first `OnUpdate`. So code that enables an entity can use `GetComponent<MyScript>()` right away, and values it sets there are not overwritten by the scene.

The same holds for spawning: when `Entity.Instantiate(prefab, position, ...)` returns, the new entity and its children already have their script instances with the prefab's field values, and `OnAwake` and `OnEnable` have run after the clone was placed and parented (so `OnAwake` sees the spawn position). The spawner can configure the copy at once, and `OnStart` still runs before the copy's first `OnUpdate`, so it sees those values:

```csharp
Entity enemy = Entity.Instantiate(EnemyPrefab, spawnPoint, 0f);
enemy.GetComponent<EnemyAI>()!.Target = player;   // not null, also in the same frame
```

`IsEnabled` is the entity's own switch (the Inspector checkbox, Unity's `activeSelf`); `IsEnabledInHierarchy` tells whether it is actually active, i.e. it and all its parents are enabled (`activeInHierarchy`). Enabling a child while its parent is still off keeps the child off until the parent is enabled, so a panel's parts can be switched on before or after the panel itself.

`OnEnable` and `OnDisable` run after the whole hierarchy has switched: inside `OnEnable` both `IsEnabled` and `IsEnabledInHierarchy` read `true`, and in a parent's `OnDisable` its children already read `IsEnabledInHierarchy == false`. A script may switch its own entity off again in `OnEnable` (for example a list row with nothing to show): `Entity.IsEnabled = false` there takes effect, `OnDisable` follows, and children that were switched on in the same step are switched off again before their own `OnEnable` runs.

**SceneSystem** (per scene) has the same `OnAwake` / `OnStart` / `OnUpdate` / `OnFixedUpdate` / `OnDestroy` / `OnEnable` / `OnDisable`, plus a `Scene` property for querying entities — but no collision callbacks.

**GlobalSystem** (whole app) starts with `OnInitialize()` instead of Awake/Start, then `OnUpdate` / `OnFixedUpdate`. It is created at startup and persists across scene loads.

All three also receive application events like `OnApplicationPaused`, `OnApplicationQuit`, and `OnFocusChanged(bool focused)`.

In C# scripts, `await new WaitForNextFrame()` resumes on the next gameplay update. `WaitForFrames(n)` counts subsequent updates, even when the wait starts inside a callback posted to the main thread. If the predicate in `WaitUntil` throws, the exception reaches the `await` site. Catch it there or let the task fail. Other waits continue normally.

Static fields and static classes keep their values across Play sessions in the editor, because scripts are not reloaded when Play stops. Code that keeps state there (a service, a package) resets it in `Application.PlayModeExited`, which the editor raises after it has restored the scenes.

> The split between `OnUpdate` and `OnFixedUpdate` matters: put **rendering/input-rate** logic in `OnUpdate`, and **physics** logic in `OnFixedUpdate` (which runs at a steady rate regardless of frame rate). See [Startup Processes](../Engine-Core/Startup-Processes.md#stage-3--the-main-loop).

---

## Exposing fields to the Inspector

Public fields of supported types appear in the Inspector automatically. Use `[ShowInEditor]` to expose a supported private field or set a custom label. Other attributes group fields or constrain input.

```csharp
using Funke;

public class Enemy : EntityScript
{
    [Header("Stats")]
    [ShowInEditor("Move Speed")] public float Speed = 3.0f;
    [ClampValue(0f, 100f)]       public float Health = 100f;

    [Space(8f)]
    [ToolTip("Seconds between attacks")]
    public float AttackCooldown = 1.5f;

    [EnabledIf("UseCustomColor", true)] public Color Tint = Color.White;
    public bool UseCustomColor = false;

    [HideFromEditor] public int internalCounter;  // public but hidden
}
```

The main attributes:

|Attribute|Effect|
|-|-|
|`[ShowInEditor("Label")]`|Show the field (optionally with a custom label, and read-only if you want).|
|`[ClampValue(min, max)]`|Limit a numeric field to a range.|
|`[Header("Text")]`|A bold section header above the field.|
|`[ToolTip("Text")]`|Hover text explaining the field.|
|`[Space(pixels)]`|Vertical gap for grouping.|
|`[EnabledIf("Field", value)]`|Only enable this field when another field has a given value.|
|`[EditorReadOnly]`|Visible but not editable.|
|`[HideFromEditor]`|Hide a public field.|
|`[EditorIgnore]`|Hide all fields of a whole type.|

You can also expose **asset slots** (a texture, audio clip, etc.) using reference types — drag an asset onto the slot in the Inspector. See [Assets](../Assets/Assets.md#referencing-assets-from-c-scripts).

A field can also point at a component or another script on some entity: `public TextRenderer? Label;`, `public PlayerController? Player;`. The Inspector shows a picker listing every entity that has it. When a scene loads, all its scripts are created first, then every saved field is applied, then `OnAwake` runs, so such a field is already set in `OnAwake` no matter which entity comes first. Scene files store it as `"<entity id>:<type>"`, for C# scripts with the identity `type:<Namespace.Class>`.

---

## What scripts can do (the API)

The `Funke` namespace gives you a broad API. The main categories:

**Entities & components**

```csharp
if (Entity.FindByName("Boss") is { } boss && !boss.HasComponent<Rigidbody2D>())
    boss.AddComponent<Rigidbody2D>();
```

**Transform** — position, rotation, scale:

```csharp
if (Entity.Transform2D is { } transform)
    transform.WorldPosition += Vector2.Up * Time.DeltaTime;
```

**Hierarchy** — parenting lives on the entity, not the transform:

```csharp
Entity.SetParent(other);          // 'other' is an Entity — keeps world position, rotation and scale (default; 2D and 3D)
Entity.SetParent(other, false);   // adopt the parent's frame instead (local transform kept)
Entity.SetParent(null);           // detach to the scene root
```

**Input** — keyboard, mouse, axes:

The examples below use the core's direct input API. Named actions, control maps and saved keyboard/mouse/gamepad rebinding are available through the optional [Funke.Input](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Input) package. Install it through the Package Manager and follow its README for the API and version-specific authoring tools. Its namespace is `Funke.InputActions`, distinct from the core `Funke.Input` class.

```csharp
Input.GetKey(KeyCode.Space);        // held
Input.GetKeyDown(KeyCode.Space);    // pressed this frame
Input.ConsumeKey(KeyCode.Space);    // the focused UI control ignores this press; scripts still see it
Input.GetAxis();                    // WASD/arrows, else first gamepad's stick/D-pad, -1..1
var pointer = Input.MousePosition;

// Mouse look: hide the cursor and read the motion. A locked or hidden cursor stays at the centre of the game view,
// so UI under the crosshair receives hover and clicks.
Cursor.Mode = CursorMode.Locked;   // or Cursor.Visible = false
Vector2 look = Input.GetMouseDelta();
```

In the editor the game holds the mouse only while the focused Game View plays (Play focuses it). **Escape** or switching apps gives the editor its normal OS cursor back and stops mouse-look; `Cursor.Mode` and `Cursor.Visible` keep returning what the game set. Clicking into the Game View (or focusing it) applies the game's cursor mode and custom cursor again, as does a new lock from the game, e.g. when it closes its pause menu.

`Input.MousePosition` and touch positions are pixels of the game's screen, origin top-left. `Application.ScreenWidth` and `ScreenHeight` are that screen's size: in the editor the Game View, not the editor window. To map the pointer onto UI, prefer a RectTransform's resolved `Position` (its centre on that screen) and `Scale` (reference points to pixels) over rebuilding the UI scaling yourself; they include the safe area and the scale mode. `RectTransformUtility` does that mapping for you (screen or world point to a rect's local space or `AnchoredPosition`), and the cameras convert between world, screen and viewport points; see [Camera conversions and world-to-UI](../Engine-Core/3D.md#c-camera-conversions-and-world-to-ui).

```csharp
// Gamepads (Xbox layout; other pads are mapped automatically). Index 0-3, default 0.
Input.IsGamepadConnected();
Input.GetGamepadButtonDown(GamepadButton.A);
Vector2 move = Input.GetLeftStick();              // deadzone applied (Input.GamepadDeadzone)
float throttle = Input.GetGamepadTrigger(GamepadAxis.RightTrigger); // 0..1

// Which controller sits in a slot. A slot keeps its controller until it is unplugged; the next one takes the
// first free slot, so a slot index alone does not follow a controller across replugs.
GamepadDevice? pad = Input.GetGamepadDevice(0);  // InstanceId, Slot, Name, Guid, Serial, Path, VendorId, ProductId
Input.GamepadConnected += device => Log.Info($"{device.Name} in slot {device.Slot}");
Input.GamepadDisconnected += device => Log.Info($"slot {device.Slot} free");
```

Controller identity: `InstanceId` is unique for the whole run and never reused, but a replugged controller gets a new one. `Guid` names the model (bus, vendor, product, version, name), so two identical controllers share it. `Serial` survives replugs and restarts but is empty for most drivers (XInput, many Bluetooth pads); `Path` is driver-specific and can change with the port. Nothing else identifies one physical unit across restarts. Controllers present at startup can connect before scripts load, so read `GetGamepadDevice` for the current state instead of relying on the events alone. For local multiplayer (join on press, unplug/replug back to the same player), use `PlayerInputManager` from the Funke.Input package.

```csharp

// Touchscreens: every finger (the mouse only follows the first one). Track fingers by Id, not by index.
for (int i = 0; i < Input.TouchCount; i++)
{
    Touch touch = Input.GetTouch(i);   // Id, Position, StartPosition (viewport pixels), Phase
    if (touch.Phase == TouchPhase.Began && IsOverJumpButton(touch.Position)) Jump(); // your own hit test
}

// Phone/tablet motion sensors. Axes follow the rotated screen: +X right, +Y up, +Z out of the screen.
Vector3 tilt = Input.Acceleration;   // in g, toward gravity: (0, -1, 0) upright, (0, 0, -1) lying face up
Vector3 spin = Input.Gyroscope;      // rad/s, counter-clockwise positive
if (Input.IsAccelerometerAvailable) steer = tilt.X; // right edge down → positive
```

UI does not need any of this: Buttons, Toggles and other Interactables respond to every finger, so two on-screen buttons can be held at the same time. Sliders, scrollbars, scroll views, input fields and dropdowns follow the first finger.

The sensors are switched on by the first read (so the first frame can still be zero) and report zero on desktop and Web without such a sensor; Android and iOS need no permission.

**Time**:

```csharp
float frameSeconds = Time.DeltaTime;       // seconds since last frame (scaled)
float stepSeconds = Time.FixedDeltaTime;   // physics step length
Time.TimeScale = 0.5f; // slow motion (or 0 to pause game time); clamped to [0, 100]
```

**Window & frame rate**:

`Window.Resized` fires as the native window changes size, including while dragging its border on Windows. Handlers run on the main thread with `Window.Size` already refreshed. Repeated refreshes at the same size do not fire another event; minimized zero-size notifications are skipped. Live resize uses refresh renders rather than advancing the normal simulation loop.

```csharp
Window.IsFullScreen = true;            // also Window.Position, Window.Title, Minimize/Maximize/Restore()
Window.TitlebarColor = new Color(0.12f, 0.18f, 0.28f, 1f);
Color titlebar = Window.TitlebarColor; // configured native title-bar base color
Application.VsyncEnabled = false;      // present without waiting for the monitor refresh
Application.TargetFrameRate = 240;     // frame cap while VSync is off (0 = uncapped)
float fps = Application.Fps;           // read-only current FPS, independent of Time.TimeScale
```

Window changes only apply in the built game: in the editor the game view lives inside the editor's own window, so these calls are ignored there (the Log panel says so once per call type). With VSync off on Direct3D 12 the game may tear; that is what lets it run above the monitor's refresh rate.

`Window.TitlebarColor` currently affects the native Windows title bar. Alpha `0` restores the OS default; focus-specific native title-bar colors can override the base color. With no window, the getter returns transparent black and the setter does nothing. `Application.Fps` is the reciprocal of the last unscaled frame duration, returns `0` until a positive duration exists, and measures the editor loop when running inside the editor.

**Physics 2D** - raycasts and overlap checks:

```csharp
RaycastHit2D hit = Physics2D.Raycast(origin, direction, maxDistance);
Entity? hitEntity = Physics2D.OverlapCircle(center, radius);

// Only hit colliders on layers 0 and 3:
RaycastHit2D ground = Physics2D.Raycast(origin, Vector2.Down, 2f, PhysicsLayers.Mask(0, 3));
```

`RaycastHit2D.Entity` is the body that was hit and `RaycastHit2D.Collider` the entity whose collider was hit. They differ only for child colliders of a body with `Rigidbody2D.CompoundChildren`; `Collision2D.Collider`/`OtherCollider` do the same for contacts ([Compound bodies](../Engine-Core/Physics-2D.md#compound-bodies)).

Each collider has a **Layer** (what it is) and **Collides With** (what it touches), both set in the Inspector or from code via `GetComponent<BoxCollider2D>().Layer` / `.CollisionMask`. Two colliders interact only when each one's Collides With includes the other's Layer. `IsSensor`, `Friction`, `Bounciness` and `Density` are available on every collider the same way. `Physics2D.Gravity` sets the world gravity; joints (`RevoluteJoint2D`, `PrismaticJoint2D`, `WeldJoint2D`, `DistanceJoint2D`, `WheelJoint2D`) and multi-path polygon colliders are described in [Physics 2D](../Engine-Core/Physics-2D.md).

**Physics 3D** - ray and shape casts, overlaps and a character controller:

```csharp
using Funke.Physics;

readonly RaycastHit3D[] m_Hits = new RaycastHit3D[16];          // reused buffer, no allocation per query
var self = new QueryFilter3D(PhysicsLayer.All, ignore: Entity);  // skip this entity's own body

bool ahead = Physics3D.SphereCast(origin, 0.4f, forward, out RaycastHit3D hit, 10f, self);
QueryResult3D all = Physics3D.RaycastAll(origin, forward, m_Hits, 50f, self);   // nearest first
if (all.Overflowed) Log.Warn($"{all.TotalHits} hits, {all.Count} kept");

var controller = GetComponent<CharacterController3D>()!;
controller.Move(direction * 4f);                    // walking velocity in m/s, persists until changed
if (Input.GetKeyDown(KeyCode.Space)) controller.Jump(5f);
```

`CapsuleCast`, `BoxCast`, their `...All` forms and `OverlapSphere`/`OverlapCapsule`/`OverlapBox` follow the same filter, ordering and overflow rules. [Physics 3D](../Engine-Core/Physics-3D.md#shape-casts-and-overlaps) defines them (triggers, starting overlaps, compound children). The Character Controller 3D's grounded state, slopes, steps, platforms and limits are described under [Character Controller 3D](../Engine-Core/Physics-3D.md#character-controller-3d).

**Sprite animation** — add an **Animator** next to a Sprite Renderer, slice the texture in the Sprite Editor, and record the slices as discrete keys on the clip's **Sprite Renderer > Texture** track. Assign the looping clip to the Animator's **Clip** field. Scripts can change its playback speed:

```csharp
var anim = GetComponent<Animator>();
anim.Speed = 1.5f;
```

Use an Animator Controller to switch between idle, run and other clips; see [Animation](../Engine-Core/Animation.md).

**Tweens** — the **Funke.Tween** package (Package Manager) animates positions, rotations, scales, colors, alpha and any value with a getter and setter over time, DOTween-style: Penner easing, sequences, loops (restart, yoyo, incremental), callbacks, unscaled time for pause menus, shakes and punches. Tweens update themselves and die with their entity:

```csharp
using Funke.Tween;
transform.MoveTo(new Vector2(3f, 0f), 0.5f).SetEase(Ease.OutBack);
panel.ScaleTo(1f, 0.25f).From(0.8f).SetEase(Ease.OutBack).SetUnscaledTime();   // UI pop-in, also while paused
Tween.Sequence().Append(toast.MoveTo(shown, 0.3f)).AppendInterval(2f).Append(background.FadeTo(0f, 0.4f));
Camera2D.Main!.Shake(0.4f, 0.3f);
```

The full API is in the package's [README](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Tween).

**Multiplayer** — the **Funke.Networking** package (Package Manager) hosts and joins games on every platform: desktop, Android and iOS over UDP, browsers over WebSocket, all on the same server. Messages are structs implementing `INetMessage`; prefabs spawned by the server appear on every client, and a **NetworkTransform2D** / **NetworkTransform3D** script on them keeps their movement smooth on the other screens. `NetworkSceneManager.LoadScene` switches every player to the same scene, late joiners included:

```csharp
using Funke.Networking;
NetworkManager.StartHost();                                    // or StartServer(), StartClient("192.168.0.5")
NetworkServer.ClientConnected += client => NetworkServer.Spawn(PlayerPrefab, Vector3.Zero, 0f, ownerId: client.Id);
NetworkServer.RegisterHandler<Chat>((from, chat) => NetworkServer.SendToAll(chat));
NetworkClient.Send(new Chat { Text = "hi" });
if (NetworkObject.Of(Entity) is { IsOwner: true }) Move();     // scripts run everywhere; only the owner moves
```

Scripts that ship in a package are in **Add Component › Packages**; scenes and prefabs store them by their full class name (`"className": "Funke.Networking.NetworkObject"`). The full API, browser hosting (`wss://`) and internet play are in the package's [README](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Networking).

**LAN discovery on Android** — Android drops UDP multicast and broadcast packets on Wi-Fi unless the app holds a multicast lock. Your own socket code (or a package) can ask for it while a lobby listens; add `CHANGE_WIFI_MULTICAST_STATE` to the Android build profile's **permissions**. The lock costs battery, so release it when the lobby closes. On other platforms the call does nothing and returns true:

```csharp
Network.SetMulticastReception(true);   // lobby opened; false when Android refused (reason in logcat)
Network.SetMulticastReception(false);  // lobby closed
```

**Post-processing** — add **Post Processing** to the entity with the main **Camera 2D** or **Camera 3D**, and keep that camera's *Post Processing* toggle on. The shared `PostProcessing2D` component exposes each effect as a value struct: read it, change fields, assign it back.

```csharp
var pp = GetComponent<PostProcessing2D>();

var bloom = pp.Bloom;                 // copy
bloom.Enabled = true;
bloom.Intensity = 3f;
pp.Bloom = bloom;                     // write back — editing pp.Bloom.Intensity directly changes only a copy

var vignette = PostProcessing2D.VignetteSettings.Default;   // Inspector defaults
vignette.Enabled = true;
vignette.Color = new Color(0.4f, 0f, 0f, 1f);
pp.Vignette = vignette;
```

Effects: `ColorGrading`, `Vignette`, `ChromaticAberration`, `Grain`, `Bloom`, `LensDistortion`, `Pixelated`, `GaussianBlur`. Values outside the Inspector ranges are clamped (for example `Bloom.Taps` to 7..500, `ColorGrading.Saturation` to 0..4); the ranges are in each field's XML doc.

**Saving data** — per game, stored under `Application.PersistentDataPath` (`%LOCALAPPDATA%/<Company>/<Name>`, from Project Settings):

On desktop, an explicit absolute `FUNKE_USER_DATA_ROOT` also redirects managed `Application.PersistentDataPath`, `PlayerPrefs` and `SaveData`, matching the native engine's data root. Company, product and optional `Profiles/<prefs-profile>` remain appended. Set it before launching for portable or isolated tests; relative or whitespace-only overrides fail rather than silently writing to the default folder. Leaving it unset preserves the OS default.

```csharp
PlayerPrefs.SetInt("HighScore", 1200);          // small settings and progress values
int best = PlayerPrefs.GetInt("HighScore");     // saved automatically on quit / when Play stops; PlayerPrefs.Save() to force
PlayerPrefs.SetLong("PlayTimeMs", 9_000_000_000); // 64-bit values: SetLong/GetLong (GetInt clamps to the int range)

SaveData.Save("slot1", myInventory);            // any class or struct, written as JSON
if (SaveData.TryLoad("slot1", out Inventory? inv)) { ... }
```

Writes are atomic: a crash while saving leaves the previous file intact. Each write uses its own uniquely named sibling temporary file. A handled publication failure attempts to remove only that private file; another writer's staging file is never reused or deleted. An abrupt process termination can still leave a private temporary file. Concurrent successful writes have last-publication-wins semantics; this is not a compare-and-swap transaction.

If another process blocks the first read of `prefs.json`, release the lock and retry. The managed fallback can return the caller's default for a read. Native access and attempts to change an unreadable store report an I/O error. Neither store caches the failed read as empty. A malformed file starts a fresh store only after the original has been moved to a separate `.corrupt-*` backup.

Both the native and managed PlayerPrefs stores accept version 1 and older files with a `values` object and no version. An unsupported version raises `InvalidDataException` in C# and leaves the original `prefs.json` intact. Use a compatible build or migrate the file before writing.

If a constructor, property setter or converter rejects a saved value, `SaveData.TryLoad` returns `false` and the default value for the requested type. `Load` returns the supplied fallback. The slot stays unchanged. Invalid slot names are still argument errors.

For an opt-in game-specific schema, use `SaveData.SaveVersioned("slot1", inventory, schemaVersion: 2)` and `TryLoadVersioned`. Existing `Save` / `TryLoad` slots stay plain JSON and are never automatically upgraded. The envelope has `$funkeSave: 1`, `schemaVersion`, and `payload`; the application schema version is independent of the engine version.

```csharp
bool loaded = SaveData.TryLoadVersioned<Inventory>("slot1", 2, out var inventory, out var error,
    migrate: (fromVersion, data) =>
    {
        if (fromVersion != 1) throw new InvalidOperationException("Missing migration");
        data["Gold"] = data["Coins"]?.GetValue<int>() ?? 0;
        return data;
    },
    validate: value => value.Gold >= 0,
    persistMigration: true);
```

The callback advances exactly one version at a time and receives detached JSON. An unversioned slot requires an explicit `unversionedVersion`; otherwise it is rejected. Missing migration steps, malformed or future versions, deserialization errors, callback exceptions and failed validation return `false` with `error`, without publishing a value or replacing the original slot. A successful load leaves disk unchanged unless `persistMigration: true` is supplied. When enabled, the migrated JSON (including unknown fields) is saved atomically only after deserialization and validation succeed. Keep callbacks free of unrelated external side effects: those cannot be rolled back by SaveData. Pass migration delegates per load instead of retaining script types in a global registry across hot reload.

**Audio**:

```csharp
Audio sfx = Audio.FromAssetUUID(clipGuid);
sfx.PlayOneShot();
Audio.MasterVolume = 0.8f;   // 0..1, everything the game plays (a settings menu's master slider)

AudioOneShot alarm = sfx.StartOneShot(1f);   // like PlayOneShot, but you keep the playing sound
alarm.SetVolume(0.3f);                       // replaces its volume while it plays
alarm.Stop();                                // IsActive is false once it finished or was stopped
```

`StartOneShot` and `StartOneShotAt` return an `AudioOneShot` handle. It stays valid while the sound is queued or playing. After it finishes, `SetVolume`, `Stop` and `IsActive` return false. This also holds after the engine reuses its voice for another sound, so an old handle never changes a newer sound.

**Mixing buses** — `AudioBus` is a bus of the native audio engine. Sounds play into a bus, a bus into its parent, and each applies its volume and an optional low-pass filter to everything it carries, child buses included:

```csharp
AudioBus music = AudioBus.Create(volume: 0.8f);
AudioBus effects = AudioBus.Create();
source.Bus = music;                                      // AudioSource and AudioStream, also while playing
sfx.StartOneShot(1f, effects);                           // from the first sample on; StartOneShotAt has a bus argument too
music.Configure(AudioBus.Output, 0.8f, lowPassHz: 600f); // muffled, e.g. under water; 0 turns it off
```

Changes glide over about 10 ms instead of clicking. The low-pass falls by 12 dB per octave above its cutoff. Up to 64 buses exist at once; they are runtime objects, are not saved with a scene and end with Play mode. `Destroy` hands children and playing sounds to the parent. A `VideoPlayer`'s sound always plays to the output. Reverb, compression, sidechain and other effects are not built in. The package `Funke.AudioMixer` builds named groups with fades, saved volumes and settings widgets on these buses. Bolt has no bus API.

Automated runs (`--input-script`, `--screenshot-at`, `--quit-at`, `--exec`, `--fixed-step`, `--background`, `--headless` or `--prefs-profile=<name>`, see [Testing](../Editor/Testing.md)) are muted by the engine whatever `MasterVolume` says; `--sound` keeps them audible. `Application.IsAutomatedRun` tells a game it runs under such a test, e.g. to skip an intro or an ad.

**3D sound** — sounds that come from a place in the world. Turn on **Spatial** in an Audio Source's **3D Sound** section: the source then plays from its entity's position (Transform 3D, or Transform 2D at z 0), gets quieter with the distance to the listener and moves to the side it is on. The listener is the main Camera 3D (in 2D games the main Camera 2D), so a sound left of the view is heard on the left. Audio Sources are 2D by default, so existing scenes sound as before.

Enable `AudioSource.Hrtf` for headphone rendering with direction-dependent filters. Distance attenuation and Doppler still apply; stereo panning remains available when HRTF is off. See [Spatial Audio](../Engine-Core/Spatial-Audio.md) for listener selection, one-shots and limitations.

| Field | Does |
|---|---|
| **Min Distance** | Full volume up to this distance |
| **Max Distance** | **Linear**: silent from here on. **Logarithmic**: the fade stops here |
| **Rolloff** | **Logarithmic** (default): `min / distance` like real sound, half as loud at twice the distance. **Linear**: evenly from full at Min Distance to silent at Max Distance |
| **Panning** | 0 = no left/right, 1 = a sound straight to the side is silent on the other ear (default 0.8) |
| **Doppler Level** | Pitch shift when the source or the listener moves (0 = off, the default) |

```csharp
blast.PlayOneShotAt(center, volume: 1f, minDistance: 8f, maxDistance: 64f);       // a one-shot from a point, Logarithmic
creak.PlayOneShotAt(door, 0.7f, minDistance: 2f, maxDistance: 16f, rolloff: AudioRolloff.Linear);
Audio.PlayOneShotAt(clip, position);                                               // does nothing for a null clip
source.Spatial = true;                                                             // MinDistance, MaxDistance, Rolloff, Panning, DopplerLevel
```

A one-shot that would be silent (Linear, beyond Max Distance) isn't started. To check sounds without listening, for example in muted test runs, the console command `audio.spatial` lists the listener and every playing 3D sound with its distance, gain, pan and left/right volume, and `audio.spatial x y z [min] [max] [log|linear] [panning]` tells how a sound at that point would be heard, without playing it.

**Music and files outside the project** — `AudioStream` plays an MP3, WAV or FLAC file from any path (a music folder, a download) and streams it from disk instead of loading it whole:

```csharp
AudioStream? song = AudioStream.Open(path);      // null if the file is missing or not audio
song?.Play();
if (song != null) song.Time = 42f;                                 // seek; Length, IsPlaying, IsAtEnd, Volume, Loop, Pause(), Stop()
song?.Dispose();                                  // e.g. in OnDestroy; leaving Play mode closes every stream
```

**Native Video Player component** — [Configure playback in either Inspector](../Editor/UI-Editor.md#playing-a-video) with a video asset and a render target. In C++, use the scene’s `VideoPlayerSystem` to control a `VideoPlayerComponent` during Play mode. The system owns the decoder and applies changes to the component’s loop, volume and speed settings each frame.

```cpp
if (auto* videos = scene.GetSystem<Funke::VideoPlayerSystem>()) {
    if (const auto id = videos->Prepare(scene, owner.GetHandle())) {
        Funke::VideoPlayers::Play(id);
    }
}
```

The borrowed ID also works with `Pause`, `Stop`, `Seek` and `GetTexture`. Call `Prepare` again after changing the video or re-enabling the entity. The scene closes the player automatically. The C# `VideoPlayer` API below opens its own independent player.

**Video files** — `VideoPlayer` plays a video from any path into a texture that an `Image` or `SpriteRenderer` shows, with its sound in sync (the sound is the clock; without it the picture runs on its own). MP4 with H.264/AAC plays everywhere video is supported; other formats depend on the platform decoder: Media Foundation on Windows, MediaCodec on Android, AVFoundation on iOS and visionOS (MP4, MOV, M4V with H.264 or HEVC; sound at the file's rate, more than two channels mixed down to stereo), the browser's `<video>` element on the Web. On the Web a video must be an MP4 or MOV file (audio-only files can be any format the browser plays), and its sound goes straight to the browser's audio output, following the engine's master volume and mute; the first `Play` with sound needs a tap or key press on the page first, otherwise it starts muted and unmutes on the next one. Linux and macOS have no decoder yet, so `Open` returns null there. Audio-only files (M4A, MP3) play without a texture:

```csharp
VideoPlayer? video = VideoPlayer.Open(path);     // null if missing or no decoder for the format
if (video != null)
{
    image.Texture = video.Texture;               // updates in place; null for audio-only files
    video.Play();                                // Pause(), Stop(), Time (seek), Length, Volume, Loop
}
// Width/Height/AspectRatio size the image; HasFrame turns true once a frame is in the texture (also after a seek)
video?.Dispose();                                // e.g. in OnDestroy; leaving Play mode closes every player
```

<a id="video-seeking"></a>

**Seeking while paused.** Setting `Time` or calling `Stop()` clears `HasFrame` immediately. Wait for it to turn true before showing the new picture. The texture can still contain the previous picture until the upload succeeds. A paused player needs no extra `Play()` call. Native background updates retain a pending picture until rendering resumes. A later seek replaces that request. The browser waits for the video element to finish seeking before copying the frame.

`VideoPlayer.OpenAudio(path)` opens only the sound of a file, for example to listen to a downloaded video like a podcast: no picture is decoded and `Texture` is null. With `Audio.PlayInBackground = true` (and the Android build option `backgroundAudio`) players keep playing with the screen off and still report `IsAtEnd`, so a queue can move on to the next file; pair it with `MediaSession` for the notification and lock-screen controls.

Decoding runs on a worker thread per player and keeps a few frames ahead; a seek lands on the key frame before the target and decodes up to it, so the picture follows within a few frames. Android decodes in hardware and converts to RGBA on the CPU, which is fine up to 1080p.

**Music / SFX volume settings** — the **Funke.AudioMixer** package (Package Manager) adds volume groups (`Master` → `Music`, `SFX`, plus your own) with mute, fades, snapshots, saved settings and one-line slider binding:

```csharp
using Funke.AudioMixer;
AudioMixer.Attach(musicSource, AudioMixer.Music);        // AudioSource or AudioStream follows the group
AudioMixer.PlayOneShot(clip, AudioMixer.Sfx);            // follows SFX volume, mute and fades while it plays
AudioMixer.BindSlider(musicSlider, AudioMixer.Music);    // settings screen; saved to PlayerPrefs
AudioMixer.TransitionTo("Paused", 0.4f);                 // after DefineSnapshot("Paused", (AudioMixer.Music, 0.3f))
```

The full API is in the package's [README](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.AudioMixer).

**Media controls** — for music and podcast apps on Android: a "now playing" notification with cover, previous / play-pause / next and a seek bar, also on the lock screen and for headset buttons. It belongs to the background-audio service, so keep `Audio.PlayInBackground` on while a track is loaded (also when paused) and enable `backgroundAudio` in the Android build profile:

```csharp
MediaSession.SetNowPlaying(track.Title, track.Artist, track.Album, stream.Length, coverRgba, w, h); // on track change
MediaSession.SetPlaybackState(isPlaying, stream.Time);                                            // on play / pause / seek
while (MediaSession.TryGetCommand(out MediaCommand cmd, out float seek)) { /* Play, Pause, Next, Previous, Seek */ }
```

**Local notifications** — reminders that appear at a set time even while the app is closed — "evening check-in at 21:00", "weekly review on Sunday". Android only: turn on the Android build profile option `notifications`, and ask the user once (Android 13+). Elsewhere every call does nothing and returns `false`.

```csharp
Notifications.ChannelName = "Reminders";                                 // shown in the system's notification settings
if (Notifications.PermissionState == PermissionState.Unknown) Notifications.RequestPermission();
Notifications.Schedule(1, "Evening check-in", "One minute: how was your day?",
    DateTime.Today.AddHours(21), NotificationRepeat.Daily);               // 21:00 has passed? then tomorrow 21:00
Notifications.Cancel(1);                                                  // or CancelAll()
if (Notifications.TryTakeOpened(out int id)) { /* the user tapped notification `id`: open its page */ }
```

- Scheduling an id again replaces it; scheduled notifications survive app restarts, reboots and updates. `Notifications.Scheduled` lists the ids.
- `Daily` and `Weekly` keep their wall-clock time across daylight saving changes. A one-shot time in the past is refused (logged, returns `false`).
- Times are inexact by a few minutes: the alarms are doze-safe but don't use Android's exact-alarm permission, which the user has to grant by hand.
- A tap opens the app. Poll `TryTakeOpened` (for example twice a second) rather than reading it in `OnStart`, because pages may not be ready yet. While the app runs, Java also sends `fired:<id>` and `opened:<id>` on the `AndroidBridge` channel `funke.notifications`.
- Without the permission, Android drops the notifications silently. Check `Notifications.PermissionState` and point the user to the system settings when it is `Denied`.

**Haptic feedback** — a short vibration that confirms a touch. It uses the phone's own haptic effects, so it follows the user's "touch feedback" setting. No permission or build option is needed. On Android 11+ `Confirm` and `Reject` use dedicated effects, and on Android 14+ so do `ToggleOn` and `ToggleOff`; older versions fall back to similar ones. Elsewhere it does nothing.

```csharp
Haptics.Play(HapticFeedback.ToggleOn);   // Tap, ToggleOn, ToggleOff, Confirm, Reject, Tick, LongPress
Haptics.Enabled = settings.Vibration;    // an app-level switch, on by default
```

**Opening links** — `Application.OpenUrl(url)` hands a URL to the app the system picks: a web page to the browser, `mailto:` to the mail app, `tel:` to the dialer, another app's link to that app. It works on every platform (on Web it opens a new tab). It returns `false` for an empty URL, when the system refuses it, and in automated runs (`Application.IsAutomatedRun`), which only log the URL so tests never open a browser.

```csharp
Application.OpenUrl("https://example.com/help");
Application.OpenUrl("mailto:support@example.com?subject=Feedback");
```

**Deep links** — links that open your app at a specific place, such as `kompass://checkin` from a home-screen shortcut, a calendar entry or a message. Android only: list the links in the Android build profile option `deepLinks`. A tap starts the app or brings it to the front, and `DeepLinks.TryTakeOpened` returns the link once.

```csharp
// In OnUpdate (not OnStart: pages may not be ready yet). Links can also arrive while the app runs.
if (DeepLinks.TryTakeOpened(out string url) && DeepLinks.TryParse(url, out DeepLink link))
{
    // kompass://checkin?day=2026-12-10 -> Scheme "kompass", Host "checkin", GetQuery("day") "2026-12-10"
    if (link.Host == "checkin") OpenCheckIn(link.GetQuery("day"));
}
DeepLinks.Simulate("kompass://checkin");   // test the handling in the editor or on desktop
```

- `deepLinks: "kompass"` claims every `kompass://` link; `kompass://checkin` only that host. Pick a scheme unlikely to clash with other apps. With several apps claiming one, Android asks the user which to use.
- `https://example.com/app` makes web links open the app (Android App Links). Android only verifies them when the site serves `/.well-known/assetlinks.json` with the app id and the signing certificate's SHA-256 fingerprint. Unverified links open in the browser.
- `DeepLink` splits a link into `Scheme` (lowercase), `Host`, `Path`, `Segments`, `Query` and `Fragment`. The parts are percent-decoded, and a `+` in the query becomes a space.
- Treat links as user input: anyone can send one. Check the values before acting on them, and never delete or pay from a link without asking the user.
- While the app runs, Java also sends each link on the `AndroidBridge` channel `funke.deeplinks`.
- To try it on a phone: `adb shell am start -a android.intent.action.VIEW -d "kompass://checkin"`.

**Open and save dialogs** — `FileDialog` shows the system's file dialogs without stopping the game: the callback runs on the main thread a frame or more later, and every method has a `Task` variant.

```csharp
var images = new[] { new FileFilter("Images", "png", "jpg"), FileFilter.All };

FileDialog.Open(files => { foreach (PickedFile f in files) Import(f.Path); }, images, multiple: true);   // empty list = canceled
FileDialog.SaveFile(Encoding.UTF8.GetBytes(json), "level.json", path => Log.Info($"saved to {path}"),
    new[] { new FileFilter("Levels", "json") });                     // writes the bytes; null = canceled
FileDialog.Save("screenshot.png", path => { if (path != null) File.WriteAllBytes(path, png); });   // desktop, iOS: you write
FileDialog.PickFolder(folder => { if (folder != null) exportFolder = folder; });                  // desktop, iOS: a path

IReadOnlyList<PickedFile> picked = await FileDialog.OpenAsync(images);
```

Android documents have content URIs instead of paths, so `Save` and `PickFolder` cannot exist there. `SaveDocument` and `PickFolderAccess` hand out objects that work the same on desktop, iOS and Android instead:

```csharp
SavedDocument? doc = await FileDialog.SaveDocumentAsync("journey.json", new[] { new FileFilter("Saves", "json") });
doc?.WriteAllText(json);                  // write now and again later (autosave); ReadAllText, OpenWrite stream
PlayerPrefs.SetString("journey", doc?.Id ?? "");
SavedDocument? again = SavedDocument.Restore(PlayerPrefs.GetString("journey"));   // next session; null when gone

PickedFolder? folder = await FileDialog.PickFolderAccessAsync();
folder?.WriteAllBytes("shot-01.png", png);                // ListFiles, Exists, ReadAllBytes/Text, Delete
PickedFolder? sameFolder = PickedFolder.Restore(folder?.Id ?? "");
```

| | Windows, macOS, Linux | iOS, visionOS | Android | Web |
|---|---|---|---|---|
| `Open` | the native dialog; `PickedFile.Path` is the original file | the document picker; files are copied into the app's tmp folder | the system document picker; files are copied into the app's cache (deleted after a day) | the browser's file chooser; files are copied into the virtual file system under `/tmp/funke-picked` |
| `SaveFile` | the save dialog, then the bytes are written | the document picker creates the file where the user chose, then the bytes are written | the system's save screen writes a new document; the callback gets its name | a download; the callback gets the file name at once |
| `Save` (a path you write) | yes | yes: the picker creates the empty file under the suggested name and gives its path | no (`CanSavePath` is false) | no |
| `SaveDocument` | yes (a path) | yes (a path) | yes: a document without a path; writes are copied in from the app's cache | no |
| `PickFolder` (a path) | yes | yes | no | no |
| `PickFolderAccess` | yes (a path) | yes (a path) | yes: the system folder picker, read and write through `PickedFolder` | no |
| Access next session | always | reopened at launch while the file or folder stays where it was | kept (persisted permission) until the user revokes it | — |

- `CanOpen`, `CanSaveFile`, `CanSavePath`, `CanSaveDocument`, `CanPickFolder` and `CanPickFolderAccess` say what the running platform offers; a method that cannot open returns `false` and never calls back.
- `PickedFolder` reaches the files directly in the folder (plain names, no subfolders). On Android every call copies through the app's cache and waits for the system's document provider, so keep its files small or use it from a loading screen; cloud providers can take noticeably longer. `SavedDocument.OpenWrite` on Android writes a cache file that is copied into the document when the stream is disposed.
- iOS: `Save` creates the file (empty) as soon as the user confirms; write it in the callback. Files and folders outside the app stay writable for the session and are reopened at every launch; once one is moved or deleted, `Restore` returns null, so check for it.
- Filters take extensions without dots; `FileFilter.All` (no extensions) offers every file. On Android the extensions become MIME types, on iOS content types. When the user types a name without an extension, `Save` and `SaveFile` add the first filter's first one; on iOS it is added to the suggested name before the picker opens.
- Browsers open a file chooser only shortly after a click or key press, so call `Open` from a button.
- Automated runs: the environment variable `FUNKE_FILE_DIALOG_RESPONSE` answers every desktop, iOS and web dialog without showing it, with `cancel` or with paths separated by `|` (a save or folder dialog takes the first). On Android, push the same text as `funke-file-dialog-response.txt` into the app's external files folder (`adb push answer.txt /sdcard/Android/data/<app id>/files/funke-file-dialog-response.txt`); plain files and folders then stand in for documents. The log records each answered dialog.

**Dropped files** — files dragged from Explorer, Finder or the browser page onto the game window. Funke.UI widgets with the `AcceptFiles` option receive the drops under them ([Funke.UI](../Packages/Funke-UI.md#files-drop-zones-and-dialogs)); `FileDrop` sees every drop, for games without widgets:

```csharp
FileDrop.Dropped += drop =>
{
    if (drop.TakenByUI || !drop.OnGameSurface) return;      // a drop zone already took it, or it missed the Game View
    foreach (string path in drop.Paths) SpawnImage(path, drop.Position);
};
if (FileDrop.IsHovering) ShowDropHint(FileDrop.HoverPosition);
```

`Dropped` fires on the main thread one frame after the drop. Positions use the space of `Input.MousePosition`. On Web the browser's files are copied into the virtual file system (`/tmp/filedrop/...`) before the drop arrives. Phones have no file drag. Windows reports the hover position only where SDL could set up its OLE drop target; otherwise drops arrive without hovering first. In the editor, a drop on the Game View during Play goes to the game and is not imported into the project. Input scripts simulate drops with a `drop` step ([Testing](../Editor/Testing.md#input-scripts)).

**Phone features** — the system's own share sheet, pickers, camera, location, fingerprint prompt, speech and web view. Android only for now: elsewhere `IsSupported` is `false`, requests return `false` and never call back (`WebView.Open` falls back to the browser). Calls that wait for the user take a callback, which runs on the main thread; a `false` return means nothing opened and the reason is in the log.

```csharp
Share.Text("Meine Woche: 5 von 7 Tagen", subject: "Wochenrückblick");      // share sheet
Share.File(csvPath, "text/csv");                                              // sends a copy of the file

FilePicker.Pick(files => Import(files), new[] { "application/pdf" });        // document picker
FilePicker.PickImages(files => SetAvatar(files[0].Path));                    // photo picker; empty list = canceled
DeviceCamera.TakePhoto(photo => { if (photo != null) Attach(photo.Path); }, maxSize: 1600);

GeoLocation.RequestPermission(access => { /* None, Approximate or Precise */ });
GeoLocation.GetCurrent(r => { if (r.Succeeded) ShowNear(r.Position); else Log.Warn(r.Failure.ToString()); });

if (Biometrics.Status == BiometricStatus.Available)
    Biometrics.Authenticate("Tagebuch entsperren", result => { if (result == BiometricResult.Succeeded) Unlock(); });

TextToSpeech.Speak("Guten Morgen", "de-DE", onDone: result => NextStep());
WebView.Open("https://example.com/datenschutz", "Datenschutz", onClosed: () => Log.Info("closed"));
```

| Feature | Build option | Notes |
|---|---|---|
| `Share.Text` / `Share.File` | none | The receiving app gets a copy of the file. On desktop, put the text on `Application.ClipboardString` instead. |
| `FilePicker.Pick` / `PickImages` | none | The user grants access to exactly the picked files; no storage permission. Picked files are copied into the app's cache and deleted after a day, so move what you keep into `Application.PersistentDataPath`. `PickImages` uses the system photo picker on Android 13+. |
| `DeviceCamera.TakePhoto` | none | The phone's camera app takes the picture. You get an upright JPEG scaled to `maxSize` (0 = full size) in the cache. If you declare `CAMERA` yourself, the user has to grant it first. |
| `GeoLocation` | `location`: `precise` or `approximate` | Gives one position at a time from the platform location service; no Google Play services and no background tracking. After the timeout the last known position is used (`IsStale`). `GeoPosition.DistanceTo` and `GeoLocation.Distance` return metres. |
| `Biometrics` | `biometrics: true` | Fingerprint or face on Android 9+, with the device PIN, pattern or password as a fallback on Android 10+ (`allowDeviceCredential`). The app only learns whether the check passed. |
| `TextToSpeech` | none | Uses the phone's voices; `LanguageMissing` means no voice is installed for that language. |
| `WebView.Open` | `permissions: "INTERNET"` | Shows http and https pages only. Links to other apps (`mailto:`, `tel:`, store pages) open those apps. Back goes through the page's history and then closes the view. |

These features open separate system screens (picker, camera, web view), so the game is paused until the user comes back.

**Images from bytes** — decode a PNG/JPEG you read yourself (a download, cover art embedded in an MP3) into a texture. Decoding is safe on a worker thread; create the texture on the main thread:

```csharp
byte[]? pixels = Texture.DecodeImage(bytes, maxSize: 256, out int w, out int h);
Texture? cover = pixels != null ? Texture.Create(w, h, pixels) : null;   // Dispose() it when done
```

**Background audio** — keep playing when the player switches apps or locks the phone:

```csharp
Audio.PlayInBackground = true;    // while music plays; set false when the user pauses
```

While it's on, sounds keep playing and scripts keep updating (about ten times a second, nothing is rendered) when the game is minimized or in the background. On Android a "playing" notification keeps the app alive; turn on the Android build profile option `backgroundAudio`, and ask for `android.permission.POST_NOTIFICATIONS` on Android 13+ so the notification is visible.

**Permissions on Android** — reading the phone's music or other shared files needs a runtime permission. Ask for it, then poll until the user has answered:

```csharp
Application.RequestPermission("android.permission.READ_MEDIA_AUDIO");
if (Application.GetPermissionState("android.permission.READ_MEDIA_AUDIO") == PermissionState.Granted) { ... }
```

The permission must also be declared in the APK with the Android build profile's `permissions` option ([Platform Packages](../Editor/Platform-Packages.md#android)). Every other platform reports `Granted` right away.

**Logging** — prints to the editor's Log panel:

```csharp
Log.Info("Hello");
Log.Warn("Careful");
Log.Error("Something broke");
Log.Info($"t={Time.ElapsedTime:0.00} x={pos.X}");   // "t=1.25 x=0.5" on every machine
```

Interpolated strings passed directly to `Log.*` or `Print` are formatted with the invariant culture, so numbers always use a dot and test tools can parse the log on any system language. Everything else keeps the player's culture: `ToString()`, `string.Format`, `$"..."` stored in a variable first, and `Localization.Format` for player-facing text.

**Scene queries** — process many entities at once (great in a `SceneSystem`):

```csharp
foreach (ref var t in Scene.QueryRef<NativeTransform2D>())
    t.LocalRotation += Time.DeltaTime;      // spin everything
```

**Math** — `Vector2/3/4`, `Quaternion`, `Color`, `Mathf` (sin, cos, clamp, lerp, `ToRadians`/`ToDegrees`…), `Graph` (an Inspector-editable curve: `Evaluate(t01)`; a new one is a 0 → 1 ramp, `Graph.Constant(1f)` a flat line), and `Random`. `Vector3` includes `MoveTowards`, `ClampMagnitude` and `SmoothDamp(current, target, ref velocity, smoothTime, deltaTime, maxSpeed)`. See [3D movement and coordinate utilities](../Engine-Core/3D.md#c-movement-and-coordinate-utilities) for current-world transforms, local/world movement and [mouse picking](../Engine-Core/3D.md#c-mouse-picking). Palette colors go in as written: `Color.FromHex("#3A7BD5")` (also `#RRGGBBAA`, `#RGB`, `#RGBA`; `TryFromHex` doesn't throw, `ToHex()` writes one back).

A serialized C# `Graph` needs at least two keys with strictly increasing X positions. Each key stores six finite numbers for the position and both tangent offsets. `funke validate` reports the zero-based index of an invalid key. Loading a malformed curve uses the default ramp for the entire field.

`Ray.TryIntersectSphere` in C# and Bolt counts a tangent as a hit. It returns the distance to the contact point in world units, independent of the length of the direction passed to the ray constructor.

`Graph.Evaluate(t01)` and the native `Curve::Evaluate(t01)` return the stored value exactly when `t01` matches a key’s X coordinate, even with a vertical tangent. Between keys they interpolate along the Bézier curve. Outside the key range they return the nearest endpoint value.

`Vector2`, `Vector3` and `Vector4` compute lengths with double-precision intermediates. `Vector2` and `Vector3` use that precision for both `Normalize()` and `Normalized()`. `Vector2.Angle` returns the unsigned angle in degrees independent of vector scale, or zero if either vector is zero.

`Vector2Int`, `Vector3Int` and `Vector4Int` compute `Length()` with double-precision intermediates. The two- and three-dimensional `Distance` methods also widen before subtracting. The result is a float. Use `Length()` directly for large coordinates because `LengthSquared()` still returns a 32-bit integer.

`Mathf.Lerp`, `SmoothStep`, vector and color interpolation return the exact endpoints at 0 and 1. `LerpUnclamped` also extrapolates. `InverseLerp` returns 0 for equal endpoints and handles the full finite float range in either direction.

**Seeded random sequences.** Bounded byte and integer draws reject the incomplete group before reducing to the requested range. This changes sequences from earlier versions, including callers such as `NextString`. Use the same engine version and draw order for reproducible replays. `Random`, `RandomHandler`, `ParallelRandom` and their generic overloads use an inclusive minimum and exclusive maximum. Floating-point bounds must be finite and strictly increasing. Invalid bounds throw `ArgumentOutOfRangeException`. Adjacent representable bounds always produce the lower value. The same floating-point rules apply to `JobRandom.NextFloat`. Job integer draws also use rejection sampling and retain their existing empty-range result.

**UI text:** labels use `Funke.TextRenderer` (`using Funke;`), the same component used for world text. Import `using Funke.UI;` for widgets such as `Button` and `InputField`.

**Whole-text style** — the TextRenderer inspector has independent **Bold**, **Italic**, and **Rich Text** switches. Bold and Italic style the entire text and work with Rich Text off. In C#:

```csharp
label.Bold = true;
label.Italic = true;
label.RichText = false;
```

With Rich Text off (the default), the renderer skips tag parsing, size-tag scanning and rich-style runs; it uses the plain-text layout even with Bold or Italic enabled. With Rich Text on, tags inherit the component style, and closing a tag restores it. The scene/prefab keys `bold`, `italic`, and `richText` default to false. InputField labels support whole-text styles while retaining literal markup and matching caret/selection metrics.

**Rich text** — enable **Rich Text** in the TextRenderer inspector, or set `RichText = true` in C#. It is off by default, including when loading older scenes. The scene/prefab key is `richText`.

```csharp
var label = GetComponent<TextRenderer>()!;
label.RichText = true;
label.Text = "<b>Warning:</b> <i>Only</i> <color=#FFCC00><size=48>3</size> lives</color> left";
```

| Tag | Effect |
| --- | --- |
| `<b>text</b>` | Synthetic bold using the selected font |
| `<i>text</i>` | Synthetic italic using the selected font |
| `<color=#RRGGBB>text</color>` | RGB color override |
| `<color=#RRGGBBAA>text</color>` | Color and opacity; alpha multiplies the component's alpha |
| `<size=48>text</size>` | Absolute size in the same text pixels as `FontSize`; finite values from 1 through 1024 |

Tags are case-sensitive and can nest; close them in reverse order to restore the enclosing style. Color also accepts `red`, `green`, `blue`, `white`, `black`, and `yellow`. Values may be quoted, such as `<color="red">`. Use `&lt;`, `&gt;`, and `&amp;` for literal angle brackets and ampersands. Unknown or invalid tags and unmatched closing tags remain visible. An unclosed valid opening tag applies to the rest of the text. Nesting is limited to 64 levels.

UI word/character wrapping, alignment and automatic sizing use the visible styled text, including changing sizes. Outline and shadow retain their effect colors and follow glyph shapes and inline opacity. The font atlas resolution accounts for the largest inline size, within the renderer's existing 192-pixel bake limit; bold/italic do not switch to separate font faces. Rich text works for UI and world text, but InputField text remains literal even if its label has Rich Text enabled, preserving caret and selection behavior.

**Text outline and shadow** — a Text Renderer's **Effects** draw an outline and a drop shadow under the glyphs, for world and UI text, sized in text pixels (Font Size units):

```csharp
var label = GetComponent<TextRenderer>()!;
label.OutlineWidth = 3f;                         // 0 = none
label.OutlineColor = Color.FromHex("#1A1026");
label.ShadowOffset = new Vector2(2f, -2f);       // +Y up: down-right; (0, 0) = none
label.ShadowColor = new Color(0f, 0f, 0f, 0.5f);
```

In scene files the keys are `outlineWidth`, `outlineR/G/B/A`, `shadowX`, `shadowY`, `shadowR/G/B/A`. Both effects fade with the text color's alpha.

For heavy parallel work over many entities, combine queries with the [Job System](../Engine-Core/Job-System.md).

---

## Your own components

Data that several scripts share belongs in a component of its own. Both kinds below are added with **Add Component** (or from code) and saved with the scene. The editor discovers types from the active compiled assembly; filenames do not determine component identity. See [script identities](#script-identities-and-inspector-limits) for source navigation and multiple types per file.

**Class components** derive from `Component`: Inspector-editable data with strings, references and lists, but no lifecycle (pair them with an `EntityScript` or `SceneSystem` that reads them).

```csharp
using Funke;

public class Health : Component
{
    public int Max = 10;
    public int Current = 10;
}
```

Access the component inside an `EntityScript` callback.

```csharp
var health = Entity.GetComponent<Health>() ?? Entity.AddComponent<Health>();
```

**Struct components** implement `IComponent`: blittable data in the engine's own component storage, the fastest option for many entities and usable in `Scene.QueryRef<T>()` and jobs. Allowed fields: `bool`, the integer types, `float`, `double`, enums and structs built from those (`Vector2`, `Vector3`).

```csharp
using System.Runtime.InteropServices;
using Funke;
using Funke.Components;

[StructLayout(LayoutKind.Sequential)]
public struct Velocity : IComponent { public Vector2 Value; public float Drag; }
```

From a script callback, add the component to its entity or iterate the scene’s existing components.

```csharp
Entity.AddNativeComponent<Velocity>();
ref var v = ref Entity.GetNativeComponent<Velocity>();     // writes go straight to the component
foreach (ref var vel in Scene.QueryRef<Velocity>()) vel.Value *= 0.99f;
```

The Inspector edits struct fields in place, also during Play. Struct data is saved as raw bytes, so only **append** fields to a struct that existing scenes already use; reordering or inserting fields shifts saved values.

---

## A scene-wide script

When you need to operate on lots of entities, a `SceneSystem` with a query is the natural tool:

```csharp
using Funke;
using Funke.Native;

public class SpinSystem : SceneSystem
{
    [ShowInEditor("Spin Speed")] public float SpinSpeed = 1.0f;

    public override void OnUpdate()
    {
        float dt = Time.DeltaTime;
        foreach (ref var t in Scene.QueryRef<NativeTransform2D>())
            t.LocalRotation += SpinSpeed * dt;
    }
}
```

`QueryRef<T>` gives you a direct reference to each entity's component, so you can read and write it with no copying — ideal for hot loops.

### Native component structs

The `Funke.Native` structs are views of built-in component storage. Use them with `Scene.QueryRef`, `IJobQuery` jobs (`Scene.ScheduleParallel`), entity command buffers and `entity.GetRefOrThrow<T>()`. Reads and writes go straight to the engine's memory, without a call per property, so they are the fast path for logic over thousands of entities.

| Struct | Component | Notes |
|---|---|---|
| `NativeTransform2D` | Transform 2D | `Position`, `Rotation` (degrees), `Scale` are world values, `Local*` are relative to the parent, as on `Transform2D`. A write keeps the parent relation that the row's world and local values describe (the last transform update plus writes through the view); a write right after another API changed only the local values, or while the parent moved this frame, uses the parent pose of the last update. With a local scale axis of 0 the parent's scale on that axis counts as 1. Roots write both fields unchanged. Same in Bolt. |
| `NativeSpriteRenderer` | Sprite Renderer | Sprite slice name stays on `SpriteRenderer`. |
| `NativeMeshRenderer2D` | Mesh Renderer 2D | All settings. `Mesh` is a `Mesh2D.ID`, `Texture` an asset GUID. See [Mesh Renderer 2D](../Engine-Core/Mesh-Renderer-2D.md). |
| `NativeTransform3D` | Transform 3D | `Position`, `Rotation` (Euler degrees), `Scale` are local. `WorldPosition`, `Right`/`Up`/`Forward`, `LossyScale`, `TransformPoint`, `TransformDirection` and `GetWorldMatrix` read the last transform update. `entity.Transform3DRef` / `Transform3DRefReadOnly` for one entity. |
| `NativeMeshRenderer` | Mesh Renderer | `Mesh`, `CustomMesh`, `Material`. Color, Lit and Cast Shadows stay on `MeshRenderer`. |
| `NativeSkinnedMeshRenderer` | Skinned Mesh Renderer | `Model`, `Material`. Playback stays on `SkinnedMeshRenderer`. |
| `NativeCamera3D` | Camera 3D | All settings. |
| `NativeDirectionalLight`, `NativePointLight`, `NativeSpotLight` | Lights | All settings. |
| `NativeCharacterController3D` | Character Controller 3D | Set `MoveVelocity` every frame, `Jump(speed)`. `IsGrounded`, `Velocity`, `GroundNormal` are read-only. |
| `NativeAnimator` | Animator | Controller, clip, speed, update and culling settings. Parameters stay on `Animator`. |
| `NativePhysicsLayer` | Physics Layer | `Mask`. |
| `NativeRectTransform` | Rect Transform 2D | Layout input. World rotation, scale and the resolved rectangle are read-only. |
| `NativeImage` | Image | Color, sorting, slicing, material. The texture is read-only: set it on `Image`. |

```csharp
using Funke;
using Funke.Jobs;
using Funke.Native;

public struct Swarm : Funke.Components.IComponent { public Vector3 Velocity; }

public class SwarmSystem : SceneSystem
{
    struct Move : IJobQuery
    {
        public float Dt;
        public void Execute(ref NativeTransform3D t, ref Swarm s)
        {
            t.Position += s.Velocity * Dt;
            if (t.Position.Y < 0f) s.Velocity = new Vector3(s.Velocity.X, -s.Velocity.Y, s.Velocity.Z);
        }
    }

    public override void OnUpdate()
        => Scene.ScheduleParallel(new Move { Dt = Time.DeltaTime }, batchSize: 512).Complete();
}
```

- Writes are not clamped, unlike the wrapper setters. Keep values in the Inspector's ranges, such as non-negative light ranges or spot angles up to 89.9°.
- Writes skip some wrapper side effects: `CustomMesh` and `Model` keep the per-slot material overrides, which the wrapper setters clear. Use the wrapper when you need that.
- Changing a Character Controller 3D's `Radius`, `Height`, `Center` or `SkinWidth` rebuilds its shape. Avoid doing that every frame.
- 3D transform writes need no dirty flag; the transform pass compares the fields. World values follow at the next update.
- The structs' `default` skips their constructors: `default(NativeTransform3D)` has scale 0. Write `new NativeTransform3D()` or use the `From…` helpers.
- No struct exists for components whose state lives outside the component. Rigidbody 2D velocity and the 2D collider shapes live in Box2D, and audio playback lives in the audio engine, so writing a copy would change nothing. Rigidbody 3D and 3D collider settings would rebuild the Jolt body on every write. Use the wrappers for those: `Rigidbody2D.LinearVelocity`, `Rigidbody3D.LinearVelocity`, `AudioSource`. For many bodies at once use the [rigidbody batches](#many-rigidbodies-at-once). Text, Particle Systems, Terrain Renderer 2D and Camera 2D also stay wrapper-only.
- Each struct's field layout is checked against the engine at startup. A mismatch stops script loading with a layout error and the rebuild steps.

### Many rigidbodies at once

Rigidbody state lives in Box2D and Jolt, not in component memory, so there is no `Funke.Native` struct for it. To read or drive thousands of bodies per frame, use the batch methods on `Physics2D` and `Physics3D`. Each makes one call into the engine for the whole list instead of one per body:

| `Physics2D` (`Vector2`) | `Physics3D` (`Vector3`) |
|---|---|
| `GetPositions`, `GetLinearVelocities`, `GetPositionsAndVelocities` | `GetPositions`, `GetLinearVelocities`, `GetAngularVelocities`, `GetPositionsAndVelocities` |
| `SetLinearVelocities` | `SetLinearVelocities`, `SetAngularVelocities` |
| `ApplyImpulses(bodies, impulses, wake = true)`, `ApplyForces(...)` | `AddForces(bodies, forces, mode = ForceMode3D.Force)`, `ApplyImpulses` |

The bodies are a `ReadOnlySpan<Entity>` or, without the copy of their IDs, a `ReadOnlySpan<ulong>` of `Entity.ID`s. The value span is index-aligned with the bodies and at least as long, or the method throws `ArgumentException`. Each method returns how many entities had a live body. Entities without one (null, destroyed, disabled, a missing Rigidbody, outside Play) read zero and are skipped on write. Positions are the body's origin as of the last physics step, not the interpolated pose that is drawn. Looking a body up costs more than reading it, so read everything you need in one call: `GetPositionsAndVelocities` fills both spans (in 3D optionally also angular velocities) for about the price of one read.

The batch methods run on the main thread, as all other physics calls do. Let a parallel job compute the values into an array, then apply them:

```csharp
using Funke;
using Funke.Physics;

public class Flock : SceneSystem
{
    private ulong[] m_Bodies = System.Array.Empty<ulong>();   // filled with entity.ID when the boids spawn
    private Vector2[] m_Positions = System.Array.Empty<Vector2>();
    private Vector2[] m_Velocities = System.Array.Empty<Vector2>();

    public override void OnUpdate()
    {
        Physics2D.GetPositionsAndVelocities(m_Bodies, m_Positions, m_Velocities);
        Steer(m_Positions, m_Velocities);                     // plain loop or a parallel job over the arrays
        Physics2D.SetLinearVelocities(m_Bodies, m_Velocities);
    }

    private static void Steer(Vector2[] positions, Vector2[] velocities)
    {
        for (int i = 0; i < positions.Length; ++i)
            velocities[i] = velocities[i] * 0.9f + new Vector2(-positions[i].Y, positions[i].X) * 0.02f;
    }
}
```

The writes behave like the wrappers: `SetLinearVelocities` wakes a sleeping 2D body with a non-zero velocity, static 3D bodies ignore velocity writes and only dynamic 3D bodies react to forces.

With 2,000 dynamic bodies, reading positions and velocities and writing velocities took about 0.17 ms of main-thread CPU per frame in 2D (0.48 ms with a loop over cached `Rigidbody2D` wrappers) and 0.47 ms in 3D (1.2 ms with `Transform3D` + `Rigidbody3D` wrappers), Release build, December 2026.

---

## Native C++ scripts

On Windows, opening a C++ source or header in Visual Studio uses `NativeScripts/build/<target>-NativeScripts.sln`, separately from the C# solution. If the first native rebuild is still generating that solution, the editor waits in the background for up to 30 seconds before opening it. It never substitutes the C# solution for a missing native solution. If generation fails or takes longer, check the native compilation errors, rebuild scripts, and open the file again. Closing the editor cancels pending waits.

Create a native script with **Project → Create → C++ Scripting → C++ Script**. The `.cpp` file lives in the selected `Assets/` folder. Double-click it to edit that same file in your configured external editor. Save it, wait for the native compilation indicator to finish, then attach its class with **Add Component** or drag the file onto an entity's Inspector. Press Play to run it. Compiler errors appear in the Log panel.

A native script inherits from `NativeScript` and registers its class with `REGISTER_SCRIPT`. The generated entity script includes the gameplay umbrella and empty lifecycle callbacks. For example, fill in `Update` like this (2D module):

```cpp
#include <Funke/Scripting.hpp>

using namespace Funke;

class MyScript : public NativeScript {
public:
    void Update() override {
        if (Input::GetKeyDown(KeyCode::Space)) Print("Jump");
        if (GetScene() && HasComponent<Transform2DComponent>())
            GetComponent<Transform2DComponent>().SetPosition({1.0f, 2.0f});
    }
};

REGISTER_SCRIPT(MyScript)
```

`Funke/Scripting.hpp` supplies `NativeScript`, field descriptors, `Input`, `KeyCode`, mouse buttons, `Time`, color/vector/math helpers, `Entity`, `Scene`, `SceneManager` and `Funke/ScriptComponents.hpp`. The component umbrella covers all built-in component headers: general metadata/transforms/animation/tags, UI, graphics, audio, 2D/3D physics, and `ScriptComponent`. It reuses `General.hpp` and `UI.hpp`; it does not revive the deprecated `Components/Components.hpp`.

Availability follows the linked engine's `FUNKE_WITH_APPLICATION`, `_RENDER`, `_AUDIO`, `_PHYSICS`, `_SCRIPTING`, `_2D` and `_3D` compile definitions. UI/RectTransform and the shared `PostProcessing2DComponent` remain available without the 2D module, matching the engine's registration rules. Runtime project module activation is a separate setting. Neither umbrella enables modules or registers components. These are the original types and calls, without new wrappers, copies or dispatch.

`using namespace Funke;` belongs in the script `.cpp`, after its includes. Public headers and the optional PCH never import the namespace globally. If a name conflicts with your own `Game::Input`, use `Funke::Input` or specific declarations such as `using Funke::NativeScript;`. Existing scripts need no migration: targeted includes such as `<Scripting/NativeScript.hpp>`, `<Core/Input.hpp>` and `<Components/General/Transform2DComponent.hpp>` with fully qualified types remain supported. Changing an existing script to the umbrella is optional.

Specialized APIs still use explicit headers, for example `<Physics/Physics2D.hpp>`, `<Assets/AssetLoader.hpp>`, `<Audio/AudioManager.hpp>` or `<Jobs/JobSystem.hpp>`. The umbrella does not explicitly include editor UI, renderer backends or component registration code. The existing scene/registry API does bring some engine infrastructure transitively.

Call `Print("Started")` inside a native script to log an Info message to the editor's Log panel and the engine log. `Update()` and `FixedUpdate()` take no arguments. `Time::GetDeltaTime()` and `Time::GetFixedDeltaTime()` are available through the umbrella. Existing overrides with a `float` parameter must be updated and the native scripts recompiled.

`GetEntity()` returns the script's owning, scene-aware `Entity`, for example `GetEntity().GetParent()`. It throws `FunkeException(InvalidHandle)` before host binding or after entity destruction. Like `GetScene()`, a const script can obtain a writable entity handle; const component access uses the const overloads below. Scene interaction belongs in lifecycle callbacks, not metadata-only constructors.

`NativeScript` and `Entity` both support pointer-returning `TryGetComponent<T>()`. It returns null for a missing component or invalid entity; on a const receiver it returns `const T*`. The existing `TryGetComponent(pointer)` overload remains available and clears the output on failure. Empty tags have no component address: use `HasComponent<Tag>()` instead.

```cpp
if (auto* transform = TryGetComponent<Transform2DComponent>()) {
    transform->SetPosition({2.0f, 3.0f});
}
auto& audio = GetOrAddComponent<AudioSourceComponent>();
```

`GetOrAddComponent<T>(args...)` returns the existing ECS component without modifying it or logging a duplicate-add warning; otherwise it uses the normal `AddComponent` path, including mutation guards, construction hooks and conflict validation. It returns a reference for data components and `void` for empty tags. Constructor arguments are forwarded only on insertion, but C++ still evaluates argument expressions before the call. An invalid entity throws for these ECS operations.

For a registered class derived from `NativeScript`, `AddComponent<T>`, `GetComponent<T>`, `HasComponent<T>`, `TryGetComponent<T>`, `GetOrAddComponent<T>` and `RemoveComponent<T>` use the native script host on both APIs. They never store a script object as an EnTT data component. Get/add operations return a nullable script pointer; const get/try operations return `const T*`. Missing registration, an invalid entity or creation failure returns null. `GetOrAddComponent` reuses a live script without calling `Start()` again, or follows the existing attach/start lifecycle when absent. These APIs do not resolve C# script types. Borrowed native script pointers expire on removal or reload.

### Native file and event helpers

`File::ReadObject<T>(path)` returns `std::optional<T>`. Check for a value before dereferencing it. A missing file or short read returns `std::nullopt`, while a complete zero value is valid. `File::WriteObject` returns a success flag. Use these helpers only for trusted, trivially copyable data with the same native representation on both sides. Reading also requires a default-constructible type.

An `Event` callback may call `HasListeners()` on itself or another event, including during nested dispatch. The current thread reuses the protection held by the outer invocation. Calling `Add`, `Remove` or `Clear` on the same event inside its callback throws `std::logic_error`. Removing a listener on another thread waits for active callbacks to finish.

### Keep state across a rebuild

A native rebuild replaces every script instance. In Edit mode the Inspector fields are kept. To keep runtime state in Play mode, override two methods:

```cpp
class Counter : public NativeScript {
public:
    void Update() override { ++m_Frames; }

    uint32_t GetReloadStateVersion() const override { return 1; }
    void CaptureReloadState(NativeReloadState& state) const override { state.Set("frames", m_Frames); }
    void RestoreReloadState(NativeReloadState& state) override { state.TryGet("frames", m_Frames); }

private:
    int m_Frames = 0;
};
```

- `CaptureReloadState` runs on the old instance before `OnDestroy`. `RestoreReloadState` runs on the new one after `OnAwake`, `OnEnable` and `Start`, so it replaces what `Start` set up.
- `Set` and `TryGet` accept numbers, enums, plain structs, strings and vectors of plain values. Everything is copied. Pointers do not compile; do not hide one inside a struct, because the old library is unloaded.
- `TryGet` returns false and leaves the variable alone when the name is missing or its type or size changed. Values nobody read are listed in a warning. Raise `GetReloadStateVersion` when a value changes its meaning: a state of another version is dropped with a warning.
- Scripts without these methods start again from their initial values, as before.
- To rebuild while playing, turn off **Preferences › Exit Play Mode on Recompilation**. The simulation is not paused: physics, C# and Bolt scripts keep running, and native scripts keep running with the old code until the new library is ready. The swap happens between two frames.

Native project setup also creates `.vscode/funke-cpp.code-snippets` if it is absent. Open the game project folder in VS Code and use the prefix through completion or **Insert Snippet**. Existing snippet files are preserved, including user edits. These snippets expand to ordinary C++ and add no runtime machinery:

| Prefix | Expansion |
|---|---|
| `fnkscript` | Script class, lifecycle callbacks and `REGISTER_SCRIPT` |
| `fnklifecycle` | Choice of `Start`, `Update`, `FixedUpdate` or `OnDestroy` override |
| `fnktry` | Null-checked pointer access to a component or native script |
| `fnkensure` | Reference to an existing or newly added ECS component |
| `fnkensurescript` | Null-checked existing or newly attached native script |
| `fnkref` | Retained `ComponentRef<T>` |
| `fnkfields` | `FNK_NATIVE_FIELDS` with an existing member's descriptor |
| `fnkfield` | One descriptor to insert into an existing field list |

Field snippets keep the persistent key as a separate placeholder; retain that key when renaming the C++ member. They use the existing static descriptors, without introducing another reflection or serialization format.

The component convenience methods add no instance fields, virtual slots, automatic caches or per-frame work. Component helpers access the registry directly; only an explicit `GetEntity()` constructs an entity handle with its existing lifetime bookkeeping. Native script lookup retains its existing type/name lookup and cast costs. `python scripts/ci/native_convenience_codegen.py --output <directory>` compares 13 representative helpers with explicit operations using MSVC x64 `/O2 /Ob2`, without whole-program optimization. On the tested Windows build their normalized instruction streams match, and compile-time checks verify unchanged `NativeScript` size/alignment. This is evidence for those optimized paths, not a performance guarantee for every compiler, component type or Debug build. The manual `GetEntity` comparison shares the unbound-error diagnostic and spells out the successful scene lookup.

The generated CMake target already exports a compile database with Ninja/Makefiles (`NativeScripts/build/compile_commands.json`); Visual Studio uses the generated native solution. Both source roots, `Assets/` and `NativeScripts/Source/`, share the target's includes, C++20 standard and module/ABI definitions. Reconfigure after adding files; the editor's native rebuild does this automatically. Point clangd at that build directory or use the IDE's CMake integration. Completion and definition navigation for `Input`, `KeyCode`, `SceneManager` and `Transform2DComponent` were verified with clangd and VS Code's Microsoft C/C++ extension against generated Windows build configurations. The VS Code checks also covered a new source file and switching between Debug and Release compile databases. Other IDE interfaces were not exercised.

Editor builds precompile `Funke/Scripting.hpp`, so rebuilding one edited script takes about 3 s instead of 7 s. This needs about 400 MB in the project's native build folder. Turn it off with `set(FUNKE_NATIVE_USE_PCH OFF)` above the `include` in `NativeScripts/CMakeLists.txt`. Exports do not use it unless you set it to `ON`. Keep the explicit include in each script: only scripts that reach `<Funke/Scripting.hpp>` before any macro definition, conditional block or library header such as `<windows.h>` get the precompiled header, directly or through your own headers. All others compile as written, only slower. Standard headers such as `<vector>` and engine headers may come first. Add per-file exceptions after the generated module include in your custom `CMakeLists.txt`, for example `set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/../Assets/ThirdParty.cpp" PROPERTIES SKIP_PRECOMPILE_HEADERS ON)`. Scripts that get SDK macros from per-source compile definitions in CMake need this exception. No PCH is shared across targets, and the generated build does not enable Unity/Jumbo compilation.

The SDK integration check is `python scripts/ci/native_scripting_test.py --sdk <EngineSDK> --test-exe <Funke-Editor-Tests> --output <fresh-test-directory>`. It compiles actual generator output and every generated snippet, mixes old and new include styles in one library, loads/reloads it, checks fields and component/script mutation, and compiles full/2D/3D/no-module/core headers without PCH. Add `--benchmark` for local baseline/no-PCH/PCH timings (five translation units, initial build, one source edit, public header edit). Use a fresh output directory for initial-build measurements. This does not replace editor Play Mode, Inspector save/reopen or desktop export validation.

See [native scripting verification](Native-Scripting-Verification.md) for the Editor/export procedure, recorded Windows/Linux and IDE results, evidence locations and the measurements behind the optional PCH default.

Native replacement validates the exported `FunkeNativeScriptAbiVersion` and required create/destroy exports before unloading the current library. A mismatch reports the expected and supplied versions (or the missing export), and instructs you to rebuild the project's `NativeScripts` CMake target with the matching SDK and configuration. The same host diagnostic reaches Editor logs and command-line output. A failed replacement keeps the loaded library, its source path and class configuration; rebuilding a compatible library at that path allows the next reload to succeed without restarting the host. Each failed candidate's shadow copy is removed, and successful replacement/unload removes the prior shadow.

`python scripts/ci/native_abi_boundary_test.py --test-exe <Funke-Engine-Tests> --output <fixture-directory>` builds actual shared libraries and tests old/future/missing ABI, each missing required export, retained configuration, recovery and shadow cleanup. This boundary test passed on Windows x64 Release with ABI 10; it does not replace the broader lifecycle, Inspector or export checks above. `FunkeHasScript` and `FunkeInitialize` retain their existing optional compatibility behavior.

### Inspector fields in C++

Generated projects discover supported public data members automatically. CMake gathers candidate names from project sources and headers. The C++ compiler checks their type and accessibility. Private members, functions and static data stay out of the default Inspector. Const fields are read-only. Fields supplied only by macros or external libraries can require explicit descriptors. Recompile existing native projects against **ABI 10** before loading them.

```cpp
struct Movement { float Gain = 2.5f; int Steps = 3; };
struct Slot { int Rank = 1; std::string Label; };

class Mover : public NativeScript {
    int DebugLevel = 0;
public:
    bool Enabled = true;
    Movement Config;
    float Speed = 4;
    std::vector<Slot> Slots;
    std::vector<std::vector<int>> Levels;
    std::map<std::string, float> Weights;
    int Transient = 0;

    FNK_NATIVE_OVERRIDES(
        NativeFields::Make<&Mover::Speed>("Speed", "Movement speed")
            .WithHeader("Movement").WithSpace(6).WithClamp(0, 100)
            .WithTooltip("Units per second").EnabledIf("Enabled"),
        FNK_NATIVE_FIELD(Mover, DebugLevel).AsReadOnly(),
        NativeFields::Hide("Transient"))
};
REGISTER_SCRIPT(Mover)
```

Use `FNK_NATIVE_OVERRIDES` in the public section to add a private member, adjust a field by its key or hide a public member. `FNK_NATIVE_FIELDS(...)` keeps its original behavior and defines the entire field list. With explicit fields, retain the stored key when renaming a member. Set `FUNKE_NATIVE_AUTO_FIELDS=OFF` for desktop projects that use only explicit declarations.

Supported fields include booleans, integers, floats, doubles, strings, enums, GLM float and integer vectors and `Funke::Color`. Nested aggregate fields use dotted paths such as `Config.Gain` and appear in collapsible groups. Use `std::vector<T>` for scalar lists or rows of plain structs with scalar fields. Struct rows use alphabetical column order. Changing the row schema requires migrating saved rows. For nested lists and string-keyed dictionaries, use `std::vector<std::vector<T>>`, `std::map<std::string, T>` or `std::unordered_map<std::string, T>` with scalar values. C++ value containers represent null rows and strings as empty values.

The Editor Bridge accepts JSON arrays for lists, objects for struct rows, arrays of arrays for nested lists and key/value pairs such as `[["blue",1.5],["green",0.125]]` for dictionaries. A malformed row or duplicate dictionary key rejects the edit.

An `Entity Target = Entity::Null;` field shows an entity picker. `ComponentRef<Transform2DComponent> Location;` and `ComponentRef<OtherScript> Other;` filter the picker by component or registered C++ script. Check a reference before accessing it. It resolves the current instance on access, including after scripts have been recreated. For a string-backed component picker use `NativeFields::Component<&Mover::Target>("Target", "cpp:OtherScript")` with a string member named `Target`.

### C++ coroutines and debugging

A coroutine starts immediately and then resumes on the engine's Update or FixedUpdate pump. The owner can call `StopCoroutine(id)` or `StopAllCoroutines()`. Teardown and native reload discard suspended frames before unloading the library.

```cpp
Coroutine SpawnSequence() {
    co_await WaitForNextFrame{};
    co_await WaitForFrames{3};
    co_await WaitForFixedUpdate{};
    co_await WaitForSeconds{0.5f};  // scaled time
    co_await WaitUntil{[this] { return Enabled; }};
    Print("Ready");
}
void Start() override { RunCoroutine(SpawnSequence()); }
```

Use member coroutine functions so their arguments and object lifetime are clear. A coroutine does not extend the lifetime of references to local variables. External async operations and .NET cancellation tokens are separate from this scheduler.

The generated desktop editor target emits debugger symbols by default. Windows stages the PDB alongside each loaded DLL copy. Use Visual Studio's native Attach to Process, or install the VS Code C/C++ extension and select **Funke C++: Attach to Editor** with the correct editor process. Existing `.vscode/launch.json` files are preserved, so projects with custom configurations need their own attach entry. In a Release or Dist editor the scripts are compiled with optimizations, so C++ runs in Play mode as fast as in the exported game; breakpoints and call stacks work, but some locals are optimized away. To step through every line, put `set(FUNKE_NATIVE_OPTIMIZE OFF)` above the `include` in `NativeScripts/CMakeLists.txt` while you debug. `FUNKE_NATIVE_DEBUG_SYMBOLS` set to `OFF` leaves out the symbols. Export profiles retain their own optimization settings.

Saving native source or header changes triggers an incremental CMake build and DLL reload when automatic recompilation is enabled. The Editor Bridge command `funke editor recompile --project <project>` also rebuilds both C# and C++ scripts. A successful reload recreates script instances; `Start()` runs again in Play mode. Registered field values can be restored, but other C++ object state is recreated. A failed build leaves the previous library available and reports the error. Renaming or moving a `.cpp` asset keeps its registered class name, so existing scene attachments remain valid.

Entity scripts receive `OnAwake`, `OnEnable`, `Start`, `Update`, `FixedUpdate`, `OnDisable` and `OnDestroy`. Saved fields are applied before `OnAwake`. Initialization code can use the scene in `OnAwake` or `Start`. The Inspector can construct a temporary instance to read field defaults, so keep constructors free of gameplay side effects. An enabled instance also receives `OnApplicationStart`, `OnApplicationPaused`, `OnApplicationQuit` and `OnApplicationFocus(bool)` when the engine broadcasts those events.

When a callback of an entity script throws a C++ exception, the error is logged, `OnDestroy` runs and the instance is destroyed. The attachment then stays stopped: it is not created again, so `Start` and its side effects do not repeat every frame. The Inspector shows the error with a **Retry** button, and `funke editor status` lists it under `scripts.stoppedNative`. A successful C++ rebuild, a new Play session or Retry starts it again. C# scripts behave differently: they log the exception and keep running, and `OnStart` is not repeated. Crashes that are not C++ exceptions (access violations) are not caught.

For physics, override `OnCollisionEnter2D(const ScriptHostContact& contact)` or `OnTriggerStay3D(const ScriptHostContact& contact)`. Both dimensions support Enter, Stay and Exit for collisions and triggers. The contact carries the script-facing IDs `Self`, `Other`, `A` and `B` (2D also `SelfCollider` and `OtherCollider`, the colliders that touched), point coordinates `X/Y/Z` and available normal components. In 3D, `RelativeVelocityX/Y/Z` is the velocity of `Other` relative to `Self` before the impact. Copy needed values before the callback returns.

### C++ editor templates

| Project panel template | Registration | Where to use it |
|---|---|---|
| C++ Script | `REGISTER_SCRIPT(Player)` | Attach to an entity or prefab |
| Script Component | `REGISTER_SCRIPT(Health)` | An attached script with an editable field and no generated callbacks |
| SceneSystem | `REGISTER_SCENE_SYSTEM(Weather)` | Add to a scene's systems and edit its fields in the Inspector |
| GlobalSystem | `REGISTER_GLOBAL_SYSTEM(Score)` | Enable in Project Settings under Global Systems |
| DataAsset | `REGISTER_DATA_ASSET(EnemyStats)` | Compile, then create an instance from Create → Data Assets |
| EditorWindow | `REGISTER_EDITOR_WINDOW(InspectorTool)` | Open from Tools. Derive from `NativeEditorWindow` and implement `OnGUI(const EditorGuiBackend&)` |
| Empty C++ Script | None | Write a helper or a custom declaration |

Scene systems have a scene and no entity. Global systems and data assets have neither. `LoadNativeDataAsset(guid)` loads the registered instance and returns a borrowed `NativeScript*`. Reacquire it after a reload or unload. An authored data asset or system field is replayed on replacement. Window instances are recreated on the next draw. Use the generated bootstrap or provide `FunkeNativeScriptName(uint32_t)` in a customized export shim to enumerate windows and data asset classes.

Use `FNK_NATIVE_FIELD(Player, Speed)` inside `FNK_NATIVE_FIELDS` for a field whose key matches its member name. A `std::vector<std::string>` appears as a string list. Bind a string to a picker with `NativeFields::Reference<&Player::Target, PropertyType::EntityRef>("Target")`. Supported picker types are `EntityRef`, `PrefabRef`, `TextureRef`, `AudioRef`, `FontRef`, `SceneRef` and `AssetRef`. The string preserves the serialized reference, including prefab or texture-slice qualifiers. Use the same string-backed descriptor with `PropertyType::Graph` for the curve editor. A Script Component uses the native script lifecycle and storage, separate from a custom ECS component registered in engine code.

For component access kept between calls, use `ComponentRef<T>`. Raw pointers and references returned by `GetComponent`, `TryGetComponent` or `AddComponent` can become invalid after structural changes. EnTT owning groups may move components when another component is added, even while the original entity remains alive. A cached transform pointer can then refer to a different entity's transform.

The same borrowing rule applies to `GetOrAddComponent`. ECS storage for user-defined component types compiled into a script DLL can retain that DLL's vtables even when empty. Such storage must be destroyed before unloading the DLL; these convenience methods do not add custom-component migration to native hot reload.

`ComponentRef<T>` stores the entity and resolves its component on every access. This example acquires the handle **before** adding the sprite component and safely uses it afterwards:

```cpp
#include <Scripting/NativeScript.hpp>
#include <Components/Graphics/SpriteRendererComponent.hpp>

class SpawnSprite : public Funke::NativeScript {
public:
    void Start() override {
        auto spawned = GetScene()->CreateRuntimeEntity("Mein Objekt");
        m_Transform = spawned.GetComponentRef<Funke::Transform2DComponent>();
        spawned.AddComponent<Funke::SpriteRendererComponent>();
        m_Transform->SetPosition({2.0f, 2.0f});
    }

    void Update() override {
        if (m_Transform) m_Transform->SetPosition({2.0f, 2.0f});
    }

    void OnDestroy() override {
        auto spawned = m_Transform.GetEntity();
        if (spawned.IsValid()) spawned.Destroy();
        m_Transform.Reset();
    }

private:
    Funke::ComponentRef<Funke::Transform2DComponent> m_Transform;
};

REGISTER_SCRIPT(SpawnSprite)
```

Use handles for nonempty ECS component types; `NativeScript` subclasses and empty tag components are excluded. The handle starts empty. Construct one explicitly from an `Entity`, use `entity.GetComponentRef<T>()`, or call `GetComponentRef<T>()` in a native script for its own entity. `IsValid()` and `operator bool` test whether the entity and component still exist. `TryGet()` returns a nullable pointer; `Get()`, `operator->` and `operator*` throw `FunkeException` with `InvalidHandle` when access is invalid. `GetEntity()` returns the owning entity and `Reset()` clears the handle. Removing the component makes access invalid; adding that type back to the same live entity makes it valid again. Destroying the entity or its scene invalidates access, and recycling an entity slot does not retarget the handle.

Use these handles on the runtime main thread; they do not provide synchronization or keep an entity or scene alive. A pointer borrowed from `TryGet()` or reference from `Get()` still expires on a structural change, so keep the handle between frames. A `const ComponentRef<T>` behaves like a const pointer variable and still permits modifying `T`; use `ComponentRef<const T>` for read-only component access. Calling `GetComponentRef<T>()` on a const entity or const native script returns a read-only handle. There is no implicit conversion to a raw pointer. Handles are runtime state and cannot be registered with `FNK_NATIVE_FIELDS` or saved as Inspector fields. The example destroys its spawned entity in `OnDestroy()` so a script reload does not leave another copy behind.

Script and managed-component class names must be unique on each entity, including across C# and C++. Conflicting attachments are rejected with a warning in the Log panel because their saved field keys would overlap. Use distinct class names or qualified namespaces, such as `REGISTER_SCRIPT(NativeGame::Player)`.

Native builds require CMake, a compatible desktop C++ compiler and matching Funke engine headers/libraries. `FUNKE_DIR` selects the engine root when it cannot be found from the project. On Windows the editor can also find CMake bundled with Visual Studio's C++ tools; `FUNKE_CMAKE_PATH` can override its location. `NativeScripts/Source/` remains available for manually maintained sources, while newly created assets compile directly from `Assets/` without a second editable copy. The native library uses the same build configuration as its engine.

Desktop game builds compile the script library for the host desktop. Android, Web and Apple platform packages advertising `nativeScripts = "1"` compile the project's translation units into the player with the target toolchain. Static exports use the generated engine CMake integration, so custom desktop-only link directives in `NativeScripts/CMakeLists.txt` need equivalent platform integration. Use the Source SDK and current platform packages. The experimental visionOS package requires the iOS package, a Mac with the visionOS SDK, and C# disabled. It has no Bolt AOT backend. See [Building and Shipping](../Editor/Building-and-Shipping.md).

---

## Component access and native references

An `EntityScript` can call `HasComponent<T>()` and `TryGetComponent<T>(out T? component)` directly, alongside its existing Get/Add/Remove helpers. These protected helpers forward to the owning `Entity` and retain the `where T : Component, new()` constraint. `HasNativeComponent<T>()`, `RemoveNativeComponent<T>()` and the ref-returning `GetRefOrThrow<T>()` are also available directly, with `where T : unmanaged, IComponent`. Calls through `Entity` remain valid; the helpers add no separate component store or preliminary native lookup.

`Entity.TryGetComponent`, its `EntityScript` helper, `Scene.TryGetSingleton` and `Scene.TryGetSingletonEntity` annotate their output with `[NotNullWhen(true)]`. With nullable analysis enabled, a successful branch can use the result without `!` or another null check. A false result may still contain null; the annotation does not change runtime behavior.

Native refs borrow engine storage. `GetNativeComponent<T>()` and `GetNativeComponentReadOnly<T>()` return a null ref when the component is absent; check it with `Unsafe.IsNullRef` before dereferencing. `GetRefOrThrow<T>()`, `TransformRef` and `TransformRefReadOnly` instead throw `InvalidOperationException` when the required component is absent. Ordinary assignment, such as `var copy = entity.TransformRef`, copies the struct; `ref var transform = ref entity.TransformRef` writes through to live storage.

A writable transform ref marks transforms for updating; `TransformRefReadOnly` and `GetNativeComponentReadOnly<T>()` avoid that write-side effect. Reacquire borrowed refs each frame and after structural changes. Do not add/remove components or create/destroy entities during a `QueryRef` iteration; record those changes in an `EntityCommandBuffer` and play it back after the borrowed scope. These are caller obligations, not automatic lifetime checks. See [ECS](../Engine-Core/ECS.md#batched-structural-changes-in-c) and the complete [native ref example](../../../Examples/CSharpScripting/NativeRefs.cs).

## Explicit transforms and spawning

`Entity.Transform2D` and `Entity.Transform3D` (also available directly on `EntityScript`) return the requested component or `null`. They never add a transform. Use `LocalPosition` for parent-relative coordinates. `Transform2D.WorldPosition` is writable; `Transform3D.WorldPosition` is read-only; set it with `SetWorldPosition(position)`. World values are composed from the current parents when you read them, so they are right in `OnAwake` and `OnStart` of a freshly spawned child and directly after a parent moved. `Transform2D.Position` is the world position, but `Transform3D.Position` is **relative to the parent**, always, not only in `OnStart`: read `WorldPosition` for a 3D child.

The complete [2D movement](../../../Examples/CSharpScripting/Move2D.cs), [3D movement](../../../Examples/CSharpScripting/Move3D.cs), [spawn](../../../Examples/CSharpScripting/SpawnExamples.cs), [native ref](../../../Examples/CSharpScripting/NativeRefs.cs) and [session state](../../../Examples/CSharpScripting/SessionState.cs) examples compile together with nullable checks and warnings as errors:

```powershell
dotnet build Examples/CSharpScripting/Examples.csproj -c Release
```

`Create2D`, `Create3D`, `Instantiate2D` and `Instantiate3D` accept **local** positions and rotations in **degrees**. 2D uses `Vector2` and a float angle; 3D uses `Vector3` and Euler angles. Parent assignment and local values are complete before spawned scripts receive `OnAwake`/`OnEnable`; `OnStart` remains deferred until normal startup. Without a parent, local coordinates equal world coordinates. Instantiation requires the source's matching transform and does not convert dimensions. An invalid source returns `Entity.Invalid`; an invalid parent or unsuitable transform throws and destroys any partially created clone.

| Existing API | Existing meaning, retained | Recommended explicit API |
|---|---|---|
| `EntityScript.Transform` | Nullable 2D wrapper on the script | `Transform2D` or `Transform3D` |
| `Transform2D.LocalTransform` | Local position | `Transform2D.LocalPosition` |
| `Transform2D.Position` | World position | `Transform2D.WorldPosition` |
| `Transform3D.Position` | Local position | `Transform3D.LocalPosition` |
| `Create(name, Vector3, rotation)` | 2D X/Y; rotation is passed as **radians** | `Create2D(name, Vector2, degrees)` or `Create3D(name, Vector3, EulerDegrees)` |
| Positional `Instantiate` overloads | 2D position; rotation in **degrees**, legacy parenting behavior | `Instantiate2D/3D` with explicit local values and parent |

Empty project templates remain small; examples are opt-in. For borrowed component storage, follow the [native reference contracts](#component-access-and-native-references).

## Script identities and Inspector limits

Inspector script/component headings and script picker labels omit the internal `type:` prefix while keeping the namespace, for example `Benchmark (C# Script)` or `Game.Benchmark (C# Script)`. Saved identities and type resolution still use the canonical name.

Project pickers use actual types from the **active compiled assembly**, including indirect inheritance, namespaces and multiple types per file. Abstract, open generic and nonconstructible classes are excluded. Failed compilation or rejected preflight keeps the active catalog. Project identities are stored as `type:<FullName>`; the prefix distinguishes them from unmarked legacy names, including global classes with no namespace. The same identities apply to generic and string-based Entity APIs, managed components, references and systems. Native built-in names and existing package catalog names keep their contracts.

An unmarked name migrates only when it has one possible type. Attachment names and their prefixed field keys move together during normal scene/prefab editing and saving. Dotted namespaces and nested field paths are preserved; migration does not overwrite conflicting values already stored under the canonical name. Ambiguous legacy names (including both `Funke.Player` and global `Player`) are left unresolved with candidate diagnostics; explicitly canonical `type:Player` remains exact. Renamed or missing types keep their attachments and raw values. Resolve genuine type renames explicitly; a filename resemblance is not a migration rule. No project-wide rewrite runs.

Renaming or moving a C# file leaves class text and attachments unchanged. Source navigation uses portable PDB sequence points; when a partial type has several source files, the first ordinal path is the primary source. Unknown or unavailable sources are not guessed from filenames. Rebuild after moving a file to refresh the catalog's source path; undo restores the file path through the existing asset history.

Inspector scalars, supported one-dimensional arrays and `List<T>` remain editable. Two-level collections and string-key dictionaries follow the contract below. A folded warning lists unsupported visible members by field path, including omitted members such as `Items[].Children`; `[HideFromEditor]` and `[EditorIgnore]` remain silent. Missing types, an unavailable host and a valid type with no visible fields have distinct statuses. Unknown stored field values survive ordinary serialization.

### Nested lists and dictionaries

`List<List<T>>`, `T[][]` and `Dictionary<string, T>` support numeric primitives, booleans, strings and the existing enum representation as leaf values. This includes fields and writable properties inside ordinary nested classes or structs. Mixed array/list shapes, additional collection levels, dictionary values that are collections or objects, reference/resource leaves and collections inside object-list elements remain unsupported and retain their Inspector diagnostics.

Nested lists have independent outer and inner add/remove controls and the usual list drag handles for reordering. The **Null** controls distinguish a null collection, an empty outer collection, a null inner collection and an empty inner collection. String values also distinguish null from an empty string. These values survive normal scene/prefab persistence, Undo/Redo and edit-mode recompilation. Different collections in a multi-selection require selecting one object to edit; identical collections can be edited together.

Dictionary keys use case-sensitive ordinal equality: `A` and `a` are different keys. Empty and Unicode keys are valid; null keys and duplicates are rejected before replacing any value. Finish a key edit with Enter or by leaving the field. Add creates an unused key. The default comparer and `StringComparer.Ordinal` are supported. Case-insensitive, culture-sensitive and custom comparers display a read-only explanation; loading or editing does not silently replace them with the default comparer. Keys and string values containing an embedded null character retain their data but cannot be edited as text in the Inspector. Unicode glyph display depends on the editor font; missing glyphs do not change the stored strings.

The new fields use a version 1 JSON envelope inside the existing script-field string value. `kind` is `nestedList` or `dictionary`, `leaf` is the existing scalar wire tag, and leaf values are invariant strings (or JSON null for null strings). `items: null` denotes a null container. Nested `items` are arrays of null or scalar arrays. Dictionary `items` are `[key, value]` pairs with `comparer: "ordinal"`, stored in UTF-8 byte order for deterministic output; ordering does not change lookup semantics. For example:

```json
{"version":1,"kind":"nestedList","leaf":"int","items":[null,[],["1","2"]]}
```

A dictionary field stores its own envelope.

```json
{"version":1,"kind":"dictionary","leaf":"float","comparer":"ordinal","items":[["","1.25"],["speed","3.5"]]}
```

Malformed schemas, invalid scalar values and duplicate keys leave the previous collection intact and produce a diagnostic. Existing simple-list and object-list formats are unchanged; no scene-format migration or project-wide rewrite is needed. Through the [Editor Bridge](../Editor/Editor-Bridge.md), `property.set` writes a whole collection at once: a list as a JSON array (`[3, 1, 4]`, rows of objects for lists of structs), a nested list as an array of arrays, a dictionary as `[[key, value], ...]`; `inspect` returns the same shapes and `schema` reports `type` (`list`, `nestedList`, `dictionary`) and `itemType`.

## Hot reload

C# scripts can reload **without restarting** the editor. The defaults are **Auto-recompile on file changes: on**, **Recompile before Play Mode: off**, and **Exit Play Mode on Recompilation: on**. With automatic recompilation off, use the manual compile action or enable compilation before Play. A Play request waits for an already running build; a failed build or assembly swap blocks entry and keeps its diagnostics in the Log panel.

| Situation | Effect |
|---|---|
| Script edit in Edit mode | Auto-recompile, when enabled, replaces instances and restores compatible Inspector values. |
| Script edit during Play, stop-on-recompile enabled | Play stops when recompilation begins; the pre-Play scene is restored. |
| Script edit during Play, stop-on-recompile disabled | A successful reload replaces instances while Play continues. Unselected runtime field values are lost; opt-in `IHotReloadState` values are restored separately from saved Inspector values. |
| Compiler error | No replacement is loaded. If Play already stopped for the rebuild, it stays stopped. |
| Candidate rejected during preflight | The currently loaded assembly and still-live instances remain intact; the Log panel reports the validation failure. |
| Failure after the swap boundary | The exchange failed. Keeping an assembly does not guarantee that old instances or their state survived. |

A successful exchange cancels old coroutines and recreates script instances; their normal Awake/Enable/Start lifecycle runs again (Start can be deferred to the next update). Tasks, call stacks and arbitrary resources are not resumed. Inspector values and running instance fields are different kinds of state: Edit-mode exposed values can be restored, but Play-mode runtime edits are discarded on Stop.

For example, an authored `Health = 100` changed to `34` during Play stays `100` in the saved scene and pre-Play snapshot. An ordinary in-Play reload recreates the field from authored values (then runs the normal lifecycle). If the script explicitly captures/restores `Health` through `IHotReloadState`, the replacement instance can resume at `34`; Stop still restores the authored `100`. Removing the captured key or changing its exact scalar type makes `TryGet<T>` return false, so restore code must retain a suitable default.

Static game fields can survive Stop and the next Play session when the assembly was not replaced. Use `Application.PlayModeExited` for an explicit cleanup/reset hook; no automatic reset of all statics is promised. An assembly replacement creates new game static state, but does not reset every external library.

Compiler errors **and warnings** include their diagnostic code and available source location in the Log panel. Double-click a diagnostic to open its source line. The fast Roslyn path runs compiler diagnostics and source generators, but deliberately skips regular analyzers; use a full `dotnet build` for analyzer diagnostics. Each build produces its own output; old Log entries remain history until cleared. Build diagnostics are bounded to 200 lines (errors first), with an omitted-count notice for the rest.

A failed Play request preserves those diagnostics, including when Play was waiting for a background build. Missing last-build details can be restored after clearing the Log panel; repeated Play requests do not append duplicate copies of already visible diagnostics. Starting Play does not clear the Log panel.

The replacement assembly is loaded and its type signatures and native component contracts checked **before managed scene instances are torn down**. A rejected candidate leaves the working assembly and its registrations intact; the Log panel and rebuild status report failure. The validated assembly bytes are retained until the swap, so a file change between preflight and teardown cannot substitute an unchecked assembly. A first load with no working assembly requires a successful build. Failures after a successful preflight can still recreate instances.

The engine's *core* scripting library cannot be reloaded mid-session. If the ScriptCore DLL next to the candidate or at the running core's path has a different module identity (MVID), reload is refused even when the assembly version is unchanged. Stop the editor, build Funke-Engine and Funke-ScriptCore together, deploy matching binaries, then restart.

### Selected runtime state

Implement `IHotReloadState` on an `EntityScript` to capture named values with `ReloadState.Set` and restore them with `TryGet<T>`. Version 1 supports `bool`, `int`, `uint`, `long`, `ulong`, `float`, `double` and `string` only. Store stable entity/scene/asset IDs explicitly as `ulong` and resolve them again in game code. Objects, wrappers, delegates, tasks, coroutines and pointers are rejected. The neutral snapshot contains strings, never old instances, `Type` objects or handles.

The sequence is candidate validation → capture → normal teardown → new Awake/Enable/Start → restore → first regular update. Restore follows a delayed `OnStart`, so startup cannot overwrite restored values afterward. Use restore itself to rebuild derived data. Earlier lifecycle side effects still happen; this is not a continuation of the old call stack. Missing or type-changed keys return `false`; unread keys and restore exceptions produce an incomplete-restore diagnostic. State is matched by scene GUID, entity UUID and complete type identity. Disabled instances can wait for their startup; Stop, unload, a new capture or a failed exchange clears retained state. It never enters `PendingFieldValues`, scene/prefab files or the pre-Play snapshot. Scripts that do not opt in use ordinary reload behavior.

### Registered state before Play

The **Reset registered game state before Play** preference is off by default. With it enabled, `[ResetOnPlay]` methods in the loaded game assembly run immediately before each successful new Play entry, even if no `OnStart` has ever run. Each method must be static, parameterless, nongeneric, synchronous and return `void`. All signatures are validated before any method runs. Execution order is ordinal declaring full type name, then method name. An exception reports the method and aborts Play; changes made by earlier reset methods are not rolled back.

Pause/resume and failed builds do not invoke these resets. Reload replaces registrations. Unregistered statics and external libraries are untouched. The [session example](../../../Examples/CSharpScripting/SessionState.cs) resets `Score`, keeps `SessionsPlayed` between sessions in the same assembly, and separately transfers selected instance state during Play reload. `Application.PlayModeExited` remains available for cleanup on exit.

### Native component layouts and bindings

Method changes in the game assembly remain hot reloadable. Ordinary user `IComponent` structs use dynamic native storage; their storage is recreated from the replacement schema, so field reorder/size changes can reload. Live arbitrary state is not preserved; exposed values follow the existing reload rules.

A struct that mirrors a **compiled native component** has a stricter contract. Both initial load and reload compare the native mirror size and every primitive leaf's path, type, byte offset and size. Swapping two equally sized fields fails even though `sizeof` is unchanged. Native trailing fields are permitted only outside the explicitly declared mirror prefix. Every built-in with a `Funke.Native` struct publishes its contract from its compiled native members (`Funke-Engine/src/Scripting/ScriptComponentLayout.cpp`); `Tests/Fixtures/ComponentLayouts` pins them for both test suites. An unsupported or missing native contract fails explicitly; a size-only match is never reported as proof of layout compatibility.

Native/package/codegen registrations can supply `ComponentInfo.managedSize` and `managedFields` (`Path`, `Type`, `Offset`, `Size`). These describe the full managed prefix, including private fields and explicit padding. Derive offsets and sizes from the compiled native type; do not copy numbers from the C# file. Paths use managed field names with dotted nested paths, and leaf types use `bool`, `i8/u8`, `i16/u16`, `i32/u32`, `i64/u64`, `f32/f64`, `char`, or pointer-width `ptr/uptr`. Enums use their underlying integer type. The managed mirror must have a supported sequential or explicit unmanaged layout; the computed layout is also checked against its runtime size. A custom native name must be a `const string NativeName` for metadata-only preflight, so validation does not execute user static initialization.

For an intentional native layout change, stop the editor, update the native type/contract and managed mirror together, then run the full affected project/engine build with codegen enabled (`FunkeCodegenEnabled=true`) and restart with the matching binaries. In a source checkout use `scripts/dev/Build.ps1 Engine,Editor,ScriptCore -Config Release -NoRegenCheck` after any required generation, preserving the active module/profiler configuration. Generated native component code must actually be compiled. A restart or managed-only rebuild cannot fix a mismatched native layout. This tree currently uses dynamic user components and has no active CodegenComponents generator; external codegen integrations must supply the contract. Both hot-reload compiler paths deliberately keep `FunkeCodegenEnabled=false`.

The positional NativeBindings/ManagedCallbacks tables retain their existing size plus explicit layout-version handshake. Any added, removed, reordered or signature-changed slot requires matching native/managed table definitions, a coordinated layout-version bump, a build of both sides and an editor restart. Equal table sizes alone cannot detect a slot reorder; changing the version is part of that contract. Component preflight uses dedicated runtime-host entry points and does not add or reorder table slots. Package-specific native ABIs and native source files that have not been rebuilt are outside the component metadata check.

### How fast a reload is

When you save a script, the editor compiles it **in-process** with Roslyn, the C# compiler from your installed .NET SDK, instead of starting `dotnet build`. Editing an existing script usually compiles in well under a second.

* The editor reuses the references, defines, language version, nullable settings, analyzer configuration and source generators that MSBuild selected. Both the in-memory and on-disk caches check nested project imports, including conditional paths that were missing during evaluation. Creating, editing or removing an imported file triggers a fresh evaluation even if the file watcher reports no changes. If an import uses a wildcard or a property the cache cannot resolve, the editor asks MSBuild to evaluate the project again.
* The compiler checks the contents of the project and imported files, so an edit with the same byte count and modification time invalidates both caches. For `Exists(...)` and `!Exists(...)` conditions on properties, items and imports, it also checks whether the marker file or directory appeared or disappeared. If the compiler cannot track the file condition, it asks MSBuild to evaluate the project again.
* A change to the `.csproj`, a `.props`/`.targets` file, `global.json` or an installed package still triggers one full `dotnet build`, because MSBuild may need to copy new dependencies into `bin/`. The reload after that is in-process again.
* Source generators (for example `[GeneratedRegex]`, `[LibraryImport]`, `[JsonSerializable]`) run as usual. Analyzer warnings (`CAxxxx`) appear only in a full `dotnet build` or your IDE.
* Compile errors appear in the Log panel in the usual `File.cs(line,col): error CSxxxx` format.
* If the in-process compiler can't reproduce the build (an unusual project setup, a different .NET SDK, the compiler isn't installed next to the editor), the editor falls back to `dotnet build` and logs why under **ScriptSystem**. Set the environment variable `FUNKE_SCRIPT_COMPILER=dotnet` before starting the editor to always use `dotnet build`.

---

## How it works under the hood (brief)

You don't need this to write scripts, but it helps to know the shape:

* At startup, the engine boots the **.NET runtime** (via hostfxr) and loads two assemblies: **`Funke-ScriptCore.dll`** (the scripting API you call) and **your game's script assembly**.
* A bridge connects the two worlds through matched **function-pointer tables**: `InternalCalls` invokes the native table, and the engine invokes managed callbacks (for example `OnUpdate`). Packages can additionally expose their own P/Invoke APIs.
* This bridge is set up once during the scripting-host startup step described in [Startup Processes](../Engine-Core/Startup-Processes.md#start-scripting).

### Component source organization

Built-in C# component wrappers are grouped by area under `Funke-ScriptCore/Source/Funke/`:

| File | Components |
|---|---|
| `Scene/Components.cs` | General entity components (`NameComponent`). |
| `Scene/Components2D.cs` | 2D transform, sprite/text/terrain rendering, camera and particles, with their related enums. |
| `Scene/Components3D.cs` | 3D transform, mesh rendering, camera, lights and particles, with their related enums. |
| `Scene/ComponentsPhysics2D.cs` | 2D rigidbody, colliders and joints, with their related enums. |
| `Scene/ComponentsPhysics3D.cs` | 3D rigidbody, colliders, character controller and joints, with their related enums. |
| `Scene/ComponentsAudio.cs` | Audio source. |
| `UI/UIComponents.cs` | UI components (`Funke.UI` namespace). |
| `Animation/Animator.cs` | Animator and its animation API. |

Add wrappers to the matching area instead of creating individual files for terrain or joint types. This is source organization only: the scene component types remain in namespace `Funke`, with the same native names and bindings.

---

## Summary

* Write game logic in **C#**: `EntityScript` (per entity), `SceneSystem` (per scene), or `GlobalSystem` (whole app).
* Override lifecycle methods (`OnStart`, `OnUpdate`, `OnFixedUpdate`, …); attach scripts via a `ScriptComponent`.
* Expose fields to the Inspector with attributes like `[ShowInEditor]` and `[ClampValue]`.
* Use the rich API — `Input`, `Time`, `Physics2D`, `Audio`, `Log`, scene queries, math.
* [Bolt scripts](Bolt.md) support entity, scene and global logic with a compatible desktop compiler host.
* Write game logic in **C++** with `NativeScript`; create and attach native scripts in the editor, expose registered fields to the Inspector, and combine them with C# scripts as needed.
* C# **hot reload** and C++ **native rebuild/reload** support iteration in the editor; see their respective sections for state-restoration behavior and toolchain requirements.

## Related pages

* [Script analyzer](Script-Analyzer.md) — the `FNK` warnings for code that compiles but misbehaves in Funke.
* [ECS](../Engine-Core/ECS.md) — entities and components your scripts work with.
* [Scenes](../Engine-Core/Scenes.md) — SceneSystems and the play-mode lifecycle.
* [Assets](../Assets/Assets.md) — referencing textures, audio, and fonts from scripts.
* [Job System](../Engine-Core/Job-System.md) — parallelizing heavy script work.

## Managed assembly commit failures

Candidate loading, dependency/type validation, native mirror layout checks and
project catalogue construction run before retiring the working assembly. Failure
there returns `-1` when the previous assembly is retained, or `0` on an initial
failed load. Resource draining must also succeed before retirement.

After retirement, dynamic native component registration is a commit operation.
A rejected registration now fails the load instead of merely logging and skipping
the component. Partial reflection type loads also fail. The failure path unregisters
partial dynamic registrations, clears catalogue/reload state and metadata caches,
unloads the candidate and clears its assembly directory. It returns `0`; the old
assembly is not resurrected. Fix the cause and load again. Success is logged only
after registration and catalogue publication.

The managed fault-injection regression covers native registration rejection on
both first load and replacement, followed by a successful retry. Existing
preflight/context-collection cases remain applicable. This does not certify every
native teardown or user lifecycle callback as transactional; native lifecycle
restart fault injection remains outstanding.


## Lifecycle failures after assembly commit

An exception in managed `OnStart` or `OnDestroy` is caught at the unmanaged
callback boundary. It is an instance lifecycle failure, not a rollback of the
already committed assembly. A failed start can be retried; a successful start is
not repeated. Releasing an instance removes it even if its destruction callback
failed, and a later assembly replacement can proceed.

`ScriptAssemblyReloadTests` injects these failures into real generated assemblies
and calls the unmanaged entry points directly. Together with handshake and query
binding tests, 31 managed cases passed on 13 November 2026.

### Native swap sequence in the full host

The engine runs a swap in this order: preflight (`PrepareUserAssembly`), Play-only
`IHotReloadState` capture, drain of running script jobs (5 s), teardown of every
live instance (OnDisable, OnDestroy, handle release), assembly exchange, then
recreation. Preflight, capture and drain refusals happen before teardown: every
instance keeps its handle and state, the previous assembly keeps running, and the
reason is in `ScriptSystem::GetLastRebuildOutput()`. After teardown starts, each
instance is torn down exactly once and recreated against the new assembly; an
exception in the old OnDestroy or the new OnStart is logged and does not stop the
swap. The native side marks an instance as started before it calls OnStart, so a
throwing OnStart is not called again, and its `IHotReloadState` restore is skipped.
Field values follow the contract above: Edit mode copies the live values into the
replacement, and Play mode reapplies the authored values (a Play-time change
survives only through `IHotReloadState`).

Two repeatable checks cover this with the real .NET runtime, `ScriptEngine` and
`ScriptSystem` (EDT-012, 11 December 2026, Windows x64 Release):

- The doctest `Managed assembly swap drains, tears down once and recreates in the
  real host` (`Tests/Funke-Engine-Tests/src/ManagedAssemblySwapTests.cpp`, fixture
  `Tests/Fixtures/ManagedAssemblySwap`) drives `ScriptSystem::ReloadManagedAssemblies`
  in Edit and then Play mode on a loaded scene. Each cycle: a corrupt assembly
  (preflight refusal), a running job (drain refusal), a retry into an assembly whose
  OnStart and OnDestroy throw, and the fixed assembly. It checks handles, OnStart and
  OnDestroy counts, the retirement of every old handle, unique new handles, field
  values and the error state after every step (358 assertions). It starts .NET and
  runs `dotnet build`, so it is opt-in:
  ```powershell
  $env:FUNKE_TEST_MANAGED_RELOAD = "1"   # or the path of a Funke-ScriptCore.dll
  scripts\dev\Test.ps1 -Suite Engine -Filter "*assembly swap*"
  ```
- `scripts/ci/assembly_swap_editor_acceptance.py --cli <funke.exe> --editor <Funke-Editor.exe> --root <new dir>`
  starts a private editor (own user data, **Exit Play Mode On Recompilation** off)
  and drives the editor's own hot reload (`funke editor recompile`) during Play: a
  compile error, a drain refusal, a retry into the throwing assembly and the fix.
  It reads the counts through a `[DevCommand]` and requires exactly the two scene
  instances to be live after each step.

The doctest found that a successful `ReloadManagedAssemblies` (used after a package
install) left the error of an earlier refused reload in place, so the editor kept
refusing Play. A successful reload now clears the refusal it reported itself; a
compiler error from the last build stays. A failure after teardown (assembly exchange
failed) now also sets the error. No real-host test can reach that branch: preflight
and the drain run first, and new jobs cannot start while the scope drains.

Physics3D declaration validation is described in [Binding contracts](Binding-Contracts.md).


Contributor contracts: [ScriptHost lifecycle and source ownership](ScriptHost-Lifecycle.md)
and [checked component handles / raw reference lifetimes](Component-Access-Lifetimes.md).

### Play reload and authored values on Windows

The 26 November 2026 Release editor acceptance changed an Inspector field from 73 to 91 before Play and set it to 137 in the running script. With `IHotReloadState`, revision two restored 137 while Play continued. Stop saved 91, Undo saved 73, Redo saved 91 and the next Play started at 91. The ordinary script without the opt-in interface restarted at its authored value on reload. The reproducible opt-in check is in `scripts/ci/backlog_editor_acceptance.py`.
