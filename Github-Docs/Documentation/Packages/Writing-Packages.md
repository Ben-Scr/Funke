# Writing Packages

A **package** is how you add new functionality to Funke. Anything the engine core doesn't ship — a custom component, a gameplay system, a third-party integration — lives in a package. This page shows you how to write your own.

If you just want the short version: run the scaffolder, fill in your code, list the package in your project, and the editor builds and loads it.

> **See also:** [Package System](Package-System.md) covers the deeper architecture (the loader, build outputs, the CLI, and the non-obvious rules) once you've got the basics here.

---

## What is a package?

A package is a self-contained folder with:

- a **manifest** (`funke-package.lua`) that describes it, and
- one or more **layers** of code (C++ and/or C#).

When built, a package produces one or two DLLs that Funke loads at startup. Your package can register new components, systems, and behavior, and those show up in the editor just like the built-in ones.

### Where packages live

There are two places a package can live:

| Location | Who it's for |
|----------|--------------|
| `<engine repo>/packages/<Name>/` | Packages shipped with the engine itself. |
| `<your project>/Packages/<Name>/` | Packages that belong to *your* game. **This is where your packages go.** |

End users can also install packages from a cloud registry through the editor's Package Manager — more on that below.

---

## The three layers

A package is made of **layers**. Each layer is a kind of code, and you pick the ones you need:

| Layer | Language | Links the engine? | Use it for |
|-------|----------|-------------------|------------|
| `native` | C++ | **Yes** | Components, systems, anything that talks to the engine in C++. |
| `native_standalone` | C++ | No | Pure C++ with no engine dependency (e.g. wrapping a C library). |
| `csharp` | C# (.NET 10) | n/a (auto-links the script core) | Gameplay logic, managed APIs, tools. |

Two important rules:

- A package can mix `csharp` with `native`, but it **cannot have both `native` and `native_standalone`** — they conflict (one links the engine, the other deliberately doesn't).
- The `csharp` layer automatically references `Funke-ScriptCore`, so you get the scripting API for free.

---

## Quick start: scaffold a package

Don't hand-write the boilerplate — use the scaffolder. From the engine repo root:

```sh
# A C++ package for your project, with an example "Health" component wired end-to-end:
python scripts/packages/NewPackage.py MyGame.Combat --layers native --component Health \
    --project "C:/path/to/MyProject"
```

Other common variations:

```sh
# Pure C# package:
python scripts/packages/NewPackage.py MyGame.Tools --layers csharp --project "C:/path/to/MyProject"

# C++ and C# together, bridged via P/Invoke:
python scripts/packages/NewPackage.py MyGame.Loot --layers native+csharp --project "C:/path/to/MyProject"

# Depends on another package (optionally with a version range):
python scripts/packages/NewPackage.py MyGame.Combat --depends-on MyGame.Core@^1.0.0
```

The scaffolder creates the folder, the manifest, the entry point, the example code, **adds the package to your project's allow-list**, and regenerates the project files so it appears in your IDE. After that you can build from the editor (or your IDE) and it loads automatically.

> **Naming rule:** package names are `PascalCase.PascalCase`, with at least one dot. `MyGame.Loot` ✓, `MyGame.Loot.Combat` ✓, but `loot` ✗, `My-Game` ✗, `MyGame.loot` ✗. The folder name must match the package name.

---

## The manifest (`funke-package.lua`)

The manifest is a small Lua file that returns a table describing your package. A typical one:

```lua
return {
    name        = "MyGame.Loot",        -- required, PascalCase.PascalCase
    version     = "0.1.0",              -- required, MAJOR.MINOR.PATCH
    description = "Loot drops and tables.",
    engine      = ">=2026.1.0",         -- optional, engine versions this release supports

    layers = {
        native = {
            sources          = { "src/**.cpp", "src/**.hpp", "include/**.hpp" },
            includes         = { "include" },
            private_includes = { "src" },
        },
        csharp = {
            sources     = { "Source/**.cs" },
            pinvoke_dll = "Pkg.MyGame.Loot.Native",  -- only if calling into the native layer
        },
    },

    dependencies = { "MyGame.Core@^1.0.0" },   -- optional, other packages this one needs
    moduleRequirementsVersion = 2,
    modules = { "Funke.2D" },                  -- rendering only; add Funke.Physics2D for physics
}
```

Key points:

- **`name`** and **`version`** are required; every layer needs a non-empty **`sources`** list. Bump `version` with `scripts/packages/BumpPackageVersion.py` when you publish a change: patch for fixes, minor for additions, major for anything that breaks packages or games using yours.
- **`dependencies`** lists *other packages* (not NuGet packages, not the script core), each optionally with a version range (`"MyGame.Core@^1.0.0"` or `{ name = "MyGame.Core", version = "^1.0.0" }`). Dependencies build and load first, and a project only needs to list your package; the rest comes along. The range syntax is in [Package System](Package-System.md#versions-and-dependencies).
- **`engine`** states which engine versions the release supports; a project on another engine gets a clear error instead of a crash.
- **`modules`** lists the [engine modules](../Engine-Core/Engine-Modules.md) your package uses: `Funke.2D`, `Funke.3D`, `Funke.Physics2D`, `Funke.Physics3D`, `Funke.Scripting.CSharp`, `Funke.Scripting.Bolt`. A package with a `csharp` layer needs `Funke.Scripting.CSharp` without listing it. Declare **`moduleRequirementsVersion = 2`** to separate rendering and physics. Legacy manifests without this field retain implicit physics for each dimension. Installing a package enables its requirements and their dependencies; unavailable requirements block loading/building. Leave `modules` out for core-only packages. `NewPackage.py --modules Funke.2D` writes version 2 automatically.
- The manifest is validated when project files are generated — mistakes fail loudly with a clear `[Funke Packages]` message, so you'll know right away.

---

## Writing C++ code: the entry point

When using the desktop player's ImGui context, check `PackageImGuiBridge::HasContext()` before accessing it. The player clears the published context on SDL or WebGPU initialization failure and after the last UI user releases it. Acquire the current context again after a restart.

Every C++ package needs an **entry point** — a function Funke calls when it loads your package. Without it, the package won't be recognized.

```cpp
#include "Packages/PackageApi.hpp"
#include "Core/Log.hpp"

extern "C" FUNKE_PACKAGE_API int FunkePackage_OnLoad() {
    FNK_INFO_TAG("Pkg.MyGame.Loot", "Loaded.");
    return 0;   // 0 = success
}

// Optional — runs when the package unloads:
extern "C" FUNKE_PACKAGE_API void FunkePackage_OnUnload() {
}
```

`FUNKE_PACKAGE_API` is the marker that exports these functions across the DLL boundary. Always use it (not the engine's `FUNKE_API`).

Return a non-zero value from `FunkePackage_OnLoad` when the package cannot work. Funke then treats it as not loaded: it calls `FunkePackage_OnUnload`, removes the components and presets the package registered, and unloads the library. The Package Manager shows the package as not loaded with the returned value, and an update that hits this is rolled back to the previous version. Because `FunkePackage_OnUnload` also runs after such a failed load, write it so it copes with a setup that stopped half-way.

### Registering a component

Most C++ packages exist to add a **component**. You register it inside `FunkePackage_OnLoad`:

```cpp
#include "MyLootComponent.hpp"
#include "Inspector/PropertyRegistration.hpp"
#include "Packages/PackageRegistration.hpp"

extern "C" FUNKE_PACKAGE_API int FunkePackage_OnLoad() {
    using namespace Funke;

    std::vector<PropertyDescriptor> props = {
        Properties::Make("DropChance", "Drop Chance", &MyLootComponent::DropChance),
        Properties::Make("TableId",    "Table Id",    &MyLootComponent::TableId),
    };

    Package::RegisterSerializableComponent<MyLootComponent>(
        /* display name    */ "Loot Drop",
        /* subcategory     */ "Gameplay",
        /* serialized name */ "LootDrop",
        /* draw inspector  */ nullptr,   // null = use the automatic inspector
        /* serialize       */ nullptr,
        /* deserialize     */ nullptr,
        /* category        */ ComponentCategory::Component,
        /* properties      */ std::move(props),
        /* icon            */ "particles");   // optional, see below

    return 0;
}
```

Once registered, your component appears in the editor's **Add Component** menu, draws its fields in the Inspector, and saves/loads with scenes automatically. The `props` list is what makes its fields editable — see the inspector documentation for the full set of field types (sliders, asset pickers, enums, references, and so on).

The optional **icon** is the name of an editor icon from `FunkeAssets/Textures/Editor/General` without size and extension (`audio_source`, `particles`, `light_point`, `collider_box_3d`, `rigidbody_2d`, `camera`, `grid`, ...). The Inspector shows it in the component's header. `Package::RegisterComponent` takes it as its last argument too, and `Package::SetComponentIcon<MyLootComponent>("particles")` sets it after registration. Without one the editor guesses an icon from the display name.

You can also declare that two components can't coexist:

```cpp
Package::DeclareComponentConflict<MyLootComponent, Funke::SomeOtherComponent>();
```

### Hooking into scenes and 2D physics

Components that own runtime state outside the registry (a physics body, a cache) need to know when scenes come and go. Register a `SceneExtension` (`Scene/SceneExtensions.hpp`) in `FunkePackage_OnLoad` and remove it in `FunkePackage_OnUnload`:

- `OnSceneCreated(Scene&)`: connect EnTT signals (`on_construct` / `on_destroy`) for your component types.
- `OnRuntimeStateInitialized(Scene&)`: build state for components that already exist (a staged load resumes, play mode copies the scene).
- `OnSceneDestroyed(Scene&)`: drop everything keyed by the scene and disconnect the signals. It can run more than once per scene.

The hooks run for every scene, detached ones included, so check `Scene::IsDetached()` / `IsLifecycleSuspended()` where it matters. `SceneExtensions::Register` applies the hooks to scenes that are already loaded.

A package can also add a 2D physics backend next to Box2D with `PhysicsSystem2D::RegisterExtension(PhysicsExtension2D)`: `SyncToPhysics` (push transform edits, runs in edit mode too), `Step`, `SyncFromPhysics` (write positions back, see `PhysicsSystem2D::DecomposeWorldToLocal`), `DispatchCollisions` (raises the usual `OnCollisionEnter2D/Stay2D/Exit2D` script callbacks), `DrawDebug` (the F8 physics overlay) and `Shutdown`. `BodyComponent` is the `entt::type_hash` of your body component; the transform hierarchy leaves entities with it to the backend. `Funke.Physics` in the package registry uses both hooks.

---

## Scripts in a C# package

A `csharp` layer can ship `EntityScript`s, `SceneSystem`s and `GlobalSystem`s like a game's own scripts. Scenes and prefabs name them by full class name (`"className": "MyGame.Loot.LootDrop"`), or by class name alone when no other package has a class with that name. Public fields show in the Inspector and are saved like any script field.

The editor lists them once the game's scripts are compiled: **Add Component › Packages › <package>** for scripts and components, the Inspector's script picker, the scene's **Add System** list and **Project Settings › Global Systems**. Only public, non-abstract classes with a parameterless constructor show up. Picking one saves its full class name; a plain `Component` (not an `EntityScript`) is saved by class name, because `GetComponent<T>()` looks it up that way.

### Editor windows in a package

A class derived from `Funke.Editor.EditorWindow` with `[EditorWindow("Title", Menu = "Group/Title")]` appears under **Tools** once the scripts are compiled. The editor calls `OnOpen`, then `OnGUI` every frame while the window is visible, and `OnClose`. Draw with `Funke.Editor.EditorGUI` (buttons, toggles, popups, sliders, text fields, progress bars, layout helpers). Windows that were open stay open after a script reload or an editor restart; keep unsaved work in a draft file if it matters, as the Input Actions window of `Funke.Input` does.

A window can read input for previews, for example to test bindings:

| Member | Reads |
|---|---|
| `EditorGUI.IsWindowFocused` | Whether the window being drawn has keyboard focus |
| `EditorGUI.GetKey`, `GetMouseButton` | Held keys and mouse buttons |
| `EditorGUI.GetGamepadButton`, `GetGamepadAxis` | Controller buttons and raw axes (-1..1, triggers rest at -1) for slots 0–3 |
| `EditorGUI.IsGamepadConnected` | Whether a controller is in that slot, regardless of focus |
| `EditorGUI.MouseDelta`, `MouseWheel` | Pointer movement and wheel steps while the pointer is over the focused window |

They read only while the window has focus. The Game View then has no focus, so a running game receives none of that input; unfocused, they read nothing. In built games they always read nothing.

---

## Bridging C# to C++ (P/Invoke)

If your package has **both** a native and a csharp layer, the C# side can call into the C++ side. This is useful when you want fast native data with a friendly managed API on top.

The conventions:

1. Set `pinvoke_dll = "Pkg.<Name>.Native"` in the manifest's csharp layer.
2. Prefix every exported C function with your package name (underscores instead of dots) so symbols don't collide: `MyGame.Loot` → `MyGame_Loot_GetDrop`.
3. Use `extern "C"` on the C++ side and `CallingConvention.Cdecl` on the C# side.

C++ side:

```cpp
extern "C" FUNKE_PACKAGE_API
int32_t MyGame_Loot_RollDrop(int32_t tableId) { /* ... */ return 0; }
```

C# side:

```csharp
using System.Runtime.InteropServices;

internal static class Native {
    private const string Lib = "Pkg.MyGame.Loot.Native";

    [DllImport(Lib, EntryPoint = "MyGame_Loot_RollDrop",
               CallingConvention = CallingConvention.Cdecl)]
    public static extern int RollDrop(int tableId);
}
```

The names and signatures **must match exactly** on both sides — there's no tool that checks this for you, and a mismatch shows up as a runtime error. If you need pointer/`Span` work, set `allow_unsafe = true` on the csharp layer. Prefer pointers and `int` over `out`/`ref` and `bool` in these signatures: blittable signatures work unchanged in the Web build.

### C# wrappers for native components

This example assumes that your native package exports `MyGame_Loot_GetDropChance(uint64_t)` returning `float` and `MyGame_Loot_SetDropChance(uint64_t, float)` returning `void`. Implement them against the component registered by your package. The `RollDrop` export above is a separate entry point.

For `entity.GetComponent<LootDrop>()` and `AddComponent<LootDrop>()` on a component registered in C++, derive a wrapper from `Component`. The engine finds the component by the class name when it equals the serialized name; map the wrapper to the component's **display name** once, from a module initializer, so the script core also treats it as a native component (no managed field state) and name lookups such as `"Loot Drop"` resolve:

```csharp
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Funke;

public class LootDrop : Component
{
    public float DropChance
    {
        get => GetDropChance(RequireComponent<LootDrop>());   // RequireComponent returns Entity.ID
        set => SetDropChance(RequireComponent<LootDrop>(), value);
    }

    private const string Library = "Pkg.MyGame.Loot.Native";

    [DllImport(Library, EntryPoint = "MyGame_Loot_GetDropChance", CallingConvention = CallingConvention.Cdecl)]
    private static extern float GetDropChance(ulong entityId);

    [DllImport(Library, EntryPoint = "MyGame_Loot_SetDropChance", CallingConvention = CallingConvention.Cdecl)]
    private static extern void SetDropChance(ulong entityId, float value);
}

internal static class Registration
{
    [ModuleInitializer]
    internal static void Register() => Entity.RegisterNativeComponent<LootDrop>("Loot Drop");
}
```

The script core runs a package's module initializer before it looks up a component type, so the mapping is there on first use. Native code that hands entities back to C# returns the script id (`GetEntityScriptId` from `Scripting/ScriptEntityReference.hpp`); `Entity.FromID(id)` turns it into an `Entity`, and `ResolveEntityReference` goes the other way in C++.

---

## Android, iOS and Web: native layers are linked statically

The Android, iOS and Web players cannot load package DLLs. Their builders compile your `native` (or `native_standalone`) layer from source and link it into the player, so the same package works everywhere without extra work. What that relies on:

- **Entry points** are renamed per package at compile time (`FunkePackage_OnLoad` becomes `FunkePackage_OnLoad_MyGame_Loot`), so several packages can link into one binary. Define them exactly as shown above, in a `.cpp` of the native layer.
- **Every function C# calls is marked `FUNKE_PACKAGE_API`** in a `.cpp` file. The builder scans for that marker to build the table that resolves `[DllImport("Pkg.<Name>.Native")]` on Android and iOS (and keeps those functions from being stripped). On the Web the .NET relink resolves them from the package's `Pkg.<Name>.Native.a` archive.
- **Globals and helper functions** share one binary with other packages: keep them in your own namespace or an anonymous namespace.
- Static initializers in your package may not run on these platforms; do setup in `FunkePackage_OnLoad`.

The builder logs `Native package layers linked into the player: …` for every build that includes one.

---

## Android: Java code, Maven libraries and manifest entries

A package can bring what an Android SDK needs: Java sources, AARs/JARs from Maven repositories and entries for the game's `AndroidManifest.xml`. Declare them in an `android` table of the manifest; the Android builder picks them up for every game that lists the package (no Gradle involved):

```lua
android = {
    java     = { "Android/Java/**.java" },                    -- compiled into the APK (Java 8 syntax)
    maven    = { "com.example:some-sdk:1.2.3" },              -- plus everything it depends on
    manifest = "Android/AndroidManifest.xml",                 -- merged into the game's manifest
    placeholders = { someAppKey = "default-value" },          -- ${someAppKey} in the manifest
},
```

- **`maven`** coordinates are resolved from Google's Maven repository and Maven Central, transitive dependencies included (the newest requested version of a library wins, as in Gradle). Pin the result with a lock file and ship it with the package; builds then download exactly those files and check their SHA-256:

  ```sh
  python <engine>/platforms/Funke.Platform.Android/Builder/android_maven.py lock Packages/MyGame.Billing
  ```

  This writes `Android/maven.lock.json`. Rerun it whenever the `maven` list changes; without a matching lock the build resolves the libraries again and warns. Downloads are cached per user, so only the first build needs internet access.
- **`manifest`** is a normal `AndroidManifest.xml`: activities, services, providers, `<meta-data>`, permissions and `<queries>` are merged into the game's, like the libraries' own manifests. `${applicationId}` is the game's application ID; every other `${name}` comes from the Android build profile option of that name, or from `placeholders` when the profile does not set it (Release builds warn about that, so a sample key never ships unnoticed).
- Supply placeholder values as plain text. The builder escapes XML characters in both profile options and package defaults. A `tools:node="remove"` directive applies only under its own parent. `tools:node="removeAll"` matches every child of that element type under that parent, including named entries from later libraries.
- **Calling the Java code from C#:** a Java class exposes `public static String method(String)` methods, C# calls them with `AndroidBridge.Call(className, method, argument)`, and Java answers asynchronously with `dev.funke.player.FunkeBridge.send(channel, message)`, received by `AndroidBridge.Subscribe(channel, handler)` on the main thread. Strings are typically JSON. `FunkeBridge.getActivity()` returns the game's activity; SDK calls that touch views belong on its UI thread. See [Platform Packages](../Editor/Platform-Packages.md#ads-and-other-java-libraries-from-packages).

`Funke.Ads` in the package registry is a complete example: a C# API, a Java plugin, AdMob and UMP from Maven, and a manifest entry filled from the build option `admobAppId`.

---

## Turning a package on for your project

A project selects root packages in `project.json`; their transitive dependencies are included and built before their dependents. Add the root package to the `packages` array:

```jsonc
{
  "packages": [
    "MyGame.Core",
    "MyGame.Loot"
  ]
}
```

- Listed packages and their dependency closure are built and registered. Cyclic or missing dependencies fail resolution.
- An empty list (or a missing file) means **no** packages — this is deliberate (a fresh project ships with none).
- After editing the list, **regenerate project files** (the scaffolder does this for you; manual edits don't).
- Rebuilding the engine from the editor also regenerates and rebuilds every enabled native package before relaunch.

> If you used `NewPackage.py --project`, this entry was added for you.

---

## Sharing and installing packages

Packages can be shared through Funke's **cloud registry**. End users don't touch any of the above — they open the editor's **Package Manager**, browse the registry, and click install. The editor downloads the package, verifies it, drops it into the project's `Packages/` folder, adds it to the allow-list, rebuilds, and loads it — all without a restart.

To publish your own package to the registry, you zip the package folder and add an entry (download URL + checksum) to the registry index. The full publishing flow and the registry format are covered in [Package System](Package-System.md#cloud-registry).

---

## Common mistakes to avoid

These trip people up, so internalize them:

- **No entry point** → the package is silently ignored. Every C++ package needs `FunkePackage_OnLoad`.
- **Forgetting the allow-list** → the package never builds. Add it to `project.json` (and regenerate).
- **Editing files but not regenerating project files** → your IDE solution lags behind the manifest. Re-run premake (or use the scaffolder, which does it for you).
- **Copying only a native DLL** → PackageHost also requires its generated `.dll.funkeabi` sidecar. A `native` package must be rebuilt after the engine changes; for source packages under `<project>/Packages/` the editor does this when it opens the project.
- **Mixing `native` and `native_standalone`** → not allowed; pick one.
- **Wrong package name format** → must be `PascalCase.PascalCase`. The folder name must match.
- **P/Invoke name/signature mismatch** → runtime crash. Keep both sides identical.
- **An export without `FUNKE_PACKAGE_API`** → works on desktop if exported some other way, but Android and iOS can't resolve the `[DllImport]`.

---

## Related pages

- [Package System](Package-System.md) — the loader, build outputs, the package CLI, the cloud registry, and the deeper rules.
- [ECS](../Engine-Core/ECS.md) — what a component is and how the engine stores them.
- [Scripting](../Scripting/Scripting.md) — the C# API your csharp layer builds on.
