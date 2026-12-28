# Platform Packages

The editor builds for its host desktop platform: Windows, Linux or macOS. Other export targets — Android, iOS and Web — come from a **platform package**: a folder with a `funke-package.lua` and a builder script. Without a compatible package, the target is unavailable in **Build Profiles**.

The Mono package supplies the C# runtime. A project with [C# switched off](../Engine-Core/Engine-Modules.md#script-languages) does not need it on Android, iOS or Web: those builds link and ship no Mono runtime. The iOS path has not yet been built on a Mac or run on an iPhone. Native C++ gameplay libraries use the desktop export path. The Web, Android and iOS builders support the [Bolt AOT export path](../Scripting/Bolt.md#platform-package-exports). See [desktop build requirements](Building-and-Shipping.md) and [Bolt export support](../Scripting/Bolt.md#desktop-exports).

First-party packages live in the engine checkout under `platforms/`:

| Package | Kind | What it adds |
|---|---|---|
| `Funke.Platform.Android` | platform | Signed `.apk` (arm64-v8a, Android 8.0 / API 26+), plus an `.aab` for Google Play in Release |
| `Funke.Platform.iOS` | platform | Xcode project, or a signed `.app` with a development team (macOS only) |
| `Funke.Platform.Web` | platform | Static site: WebAssembly + WebGPU |
| `Funke.ScriptRuntime.Mono` | build-component | C# scripting on Android, iOS and Web through the Mono runtime |

## Where packages are found

The editor looks in these folders, first match per platform wins:

1. Every folder in `FUNKE_PLATFORM_PACKAGES` (`;`-separated on Windows, `:` elsewhere) — for package development.
2. `<user data>/Funke/Platforms/<Name>/` — where installed packages go (`%LOCALAPPDATA%\Funke\Platforms` on Windows, `~/Library/Application Support/Funke/Platforms` on macOS, `~/.local/share/Funke/Platforms` on Linux).
3. `<engine>/platforms/<Name>/` — the first-party packages of an engine checkout.

A platform only becomes available in Build Profiles when its builder supports the machine the editor runs on (`hosts`), so iOS builds need a Mac.

**Package Manager › Platforms** lists every platform package the editor found, with its version, platform, where it was found (**installed**, **engine** or `FUNKE_PLATFORM_PACKAGES`) and whether it runs on this computer (**ready**, or **needs** the hosts it supports). **Install from Folder...** copies a package folder into the user data folder above (replacing an older copy), the button next to it opens that folder, and **Remove** deletes an installed copy. Packages from the engine checkout can't be removed there.

## Using a platform

1. Use a full engine source checkout and install the target's prerequisites below. Platform builders compile the engine through `cmake/FunkeEngine.cmake`; a desktop runtime or native-header SDK alone is insufficient. The builder's `check` command reports missing tools with a fix for each.
2. Create a build profile for the platform in **Build Profiles** and make it active.
3. Click **Build**. The editor prepares the platform-neutral content (scenes, assets, compiled scripts), the package compiles the engine for the target and packages the result into the output folder.

Platform-specific settings go into the profile's `.build` file under `platformOptions`. Every value is passed unchanged to the builder; `env:NAME` reads the value from an environment variable, so passwords never have to be committed:

```json
{
  "name": "Android",
  "platform": "Android",
  "renderBackend": "Vulkan",
  "platformOptions": {
    "keystore": "C:/keys/mygame-release.jks",
    "keyAlias": "mygame",
    "keystorePassword": "env:MYGAME_KEYSTORE_PASSWORD",
    "orientation": "sensorLandscape"
  }
}
```

The first build for a platform compiles SDL3, Dawn and the engine for that target and caches the results in `%LOCALAPPDATA%\Funke\PlatformCache` (override with `FUNKE_PLATFORM_CACHE`); later builds only recompile what changed.

## Android

The Android builder checks JAR contents when it looks up cached DEX files. Replacing a library with a file of the same size triggers a rebuild. The builder publishes the output after D8 succeeds and checks that every numbered file is present and nonempty before reuse.

Requirements: Python 3.10+, CMake, Ninja, the Android SDK with build-tools and the API 36 platform for the current target, the Android NDK, and JDK 17+. Android Studio supplies these tools. A Unity installation's bundled tools can also be used when their versions satisfy the builder's checks.

| Option | Meaning |
|---|---|
| `abi` | Processor architecture. Only `arm64-v8a` is supported, which is also the default; see [Architectures](#architectures). |
| `keystore`, `keyAlias`, `keystorePassword`, `keyPassword` | Release signing. Without a keystore the APK is signed with a generated debug key — fine for testing, not for stores. |
| `orientation` | Raw `android:screenOrientation` value that overrides the project's **Mobile > Orientation** setting; normally leave it empty. |
| `backgroundAudio` | `true` declares the foreground media service (and its permissions) that `Audio.PlayInBackground` uses to keep playing with the app in the background. |
| `notifications` | `true` declares what [`Notifications`](../Scripting/Scripting.md#what-scripts-can-do-the-api) needs: the alarm receiver, which also restores scheduled reminders after a reboot or an app update, and the `POST_NOTIFICATIONS` and `RECEIVE_BOOT_COMPLETED` permissions. |
| `deepLinks` | Links that open the app, comma separated; scripts read them with [`DeepLinks.TryTakeOpened`](../Scripting/Scripting.md#what-scripts-can-do-the-api). `kompass` claims every `kompass://` link, `kompass://checkin` only that host, and a path narrows the match further (`android:pathPrefix`). `https://example.com/app` declares a verified App Link, which needs the site's `/.well-known/assetlinks.json`. A scheme must be lowercase; an entry with a query fails the build. |
| `location` | `precise` (or `true`) declares `ACCESS_FINE_LOCATION` and `ACCESS_COARSE_LOCATION` for [`GeoLocation`](../Scripting/Scripting.md#what-scripts-can-do-the-api); `approximate` only the coarse one. |
| `biometrics` | `true` declares `USE_BIOMETRIC` for `Biometrics.Authenticate` (fingerprint, face or device PIN prompt). |
| `permissions` | Extra manifest permissions, comma separated. Bare names get the `android.permission.` prefix; `:N` adds `maxSdkVersion`. A music player reading the phone's songs uses `READ_MEDIA_AUDIO, READ_EXTERNAL_STORAGE:32` and asks at runtime with `Application.RequestPermission`. |
| `versionCode` | Integer version for stores; derived from the project version when empty. |
| `aot` | `true` / `false`: precompile C# scripts ahead of time (see below). Empty = on for Release, off for Development. |
| `aotLlvm` | `true` optimizes the AOT code with LLVM: faster compute-heavy code, but Mono can pass wrong arguments on arm64 (see [below](#precompiled-c-aot)). Default `false`. |
| `appBundle` | `true` / `false`: also build the Android App Bundle (`.aab`) Google Play needs. Empty = on for Release, off for Development. |
| `bundletoolPath` | A `bundletool-all.jar` to use; empty = bundletool 1.18.3, downloaded once and checked against its SHA-256. |
| `sdkPath`, `ndkPath`, `jdkPath` | Explicit tool locations. |

Packages can read further options, for example `admobAppId` for [Funke.Ads](#ads-and-other-java-libraries-from-packages).

The APK contains the engine, SDL3 and the Mono runtime as native libraries; game content is unpacked to private storage on first launch. The builder targets Android 16 (API 36), declares `android:appCategory="game"`, and keeps the classic back button with `enableOnBackInvokedCallback="false"`. Its native build enables 16 KB page support. Before publishing, check Google's [target API requirements](https://developer.android.com/google/play/requirements/target-sdk) and [16 KB compatibility guidance](https://developer.android.com/guide/practices/page-sizes), including every third-party native library added by packages.

### Architectures

| ABI | Status |
|---|---|
| `arm64-v8a` | Supported; exported games have run on a Pixel 9a. |
| `x86_64` | Not supported. It has not been built or run yet, so games do not start on the emulator of an Intel or AMD PC; use a phone, or an emulator on an ARM machine. |
| `armeabi-v7a`, `x86` | Not supported: the engine and its .NET runtime are built for 64-bit devices only. |
| `riscv64` | Not supported: there is no .NET runtime pack for it. |

Another value in `abi` ends the build with this reason before anything is compiled. Before packaging, the builder also reads the header of every native library, including those of Mono and of packages' AARs, and stops if one was built for another architecture or an AAR has libraries only for other architectures.

### Publishing on Google Play

Play accepts only App Bundles for new apps. A Release build writes both files to the output folder: `<Game>.aab` to upload, `<Game>.apk` to install on a phone for a last check (`adb install <Game>.apk`).

1. **Create an upload key once** and keep it safe (back it up; losing it means asking Google for a key reset). The `keytool` of the JDK the builder uses creates it:

   ```bash
   keytool -genkeypair -v -keystore C:/keys/mygame-upload.jks -alias upload -keyalg RSA -keysize 2048 -validity 10000
   ```

2. **Point the Android profile at it**, with the passwords in environment variables:

   ```json
   "platformOptions": {
     "keystore": "C:/keys/mygame-upload.jks",
     "keyAlias": "upload",
     "keystorePassword": "env:MYGAME_KEYSTORE_PASSWORD"
   }
   ```

   Without a keystore the bundle is signed with the generated debug key and the build warns: Play would make that key your upload key.
3. **Raise the version** for every upload: `buildVersion` in `project.json` (or the profile's `versionCode`) must grow, Play rejects a version code it has seen.
4. **Upload** the `.aab` in Play Console under *Test and release*, start with internal testing. Play App Signing signs the APKs players download; your key only proves the upload is yours.
5. Fill in *App content* (privacy policy, ads, data safety, content rating, target audience) before the first release.

### Ads and other Java libraries from packages

Engine packages can bring Android code with them: Java sources, libraries from Maven (AARs and JARs, such as Google's ad or billing SDKs) and manifest entries. The builder resolves the libraries without Gradle, merges their manifests and resources into the game's and dexes everything into the APK and bundle. [Writing Packages](../Packages/Writing-Packages.md#android-java-code-maven-libraries-and-manifest-entries) describes the `android` section of `funke-package.lua`.

**Funke.Ads** provides Google AdMob banners, interstitials, rewarded ads and consent UI, with editor simulation. Its [source and README](https://github.com/Ben-Scr/Funke-PackageRegistry/tree/main/packages/Funke.Ads) are available in the package repository; the registry index does not currently publish a release. Add a local copy of that package folder until a registry release is available, and set the profile option `admobAppId`.

Scripts reach a package's Java classes through `AndroidBridge`:

```csharp
// Calls `public static String greet(String)` on a Java class the package ships.
string? answer = AndroidBridge.Call("com.example.mylib.MyPlugin", "greet", "{\"name\":\"Ada\"}");

// Java answers later with dev.funke.player.FunkeBridge.send("MyPlugin", json); handlers run on the main thread.
AndroidBridge.Subscribe("MyPlugin", json => Log.Info(json));
```

`Call` returns null when the class or method is missing, it threw (the exception is in logcat), or off Android. Java code that touches views hops to the UI thread itself (`FunkeBridge.getActivity().runOnUiThread(...)`). `AndroidBridge.Simulate(channel, message)` delivers a message as if Java had sent it, for tests and editor stand-ins.

### Precompiled C# (AOT)

Release builds compile the game's assemblies, `Funke-ScriptCore` and the framework assemblies they use directly (including `System.Private.CoreLib`) to native ARM64 code with Mono's AOT compiler, and ship them as `lib/arm64-v8a/libaot-<Assembly>.dll.so`. Startup no longer pays for compiling them. Code the AOT step does not cover — deeper framework dependencies such as networking, or generic code it cannot foresee — still runs through the JIT, so nothing has to be configured. The player's log shows `Mono runtime started (android-arm64, AOT: N precompiled assemblies, JIT for the rest)` followed by one `AOT image loaded` line per assembly.

`aotLlvm: true` additionally optimizes the images with LLVM. Compute-heavy scripts then run noticeably faster: on a Pixel 9a a 3D SPH fluid with 4000 particles went from 29–32 FPS (JIT) to 49–57 FPS (simulation step 5.5–6.3 → 3.7–4.0 ms, surface meshing 8–11 → 3.4–4.9 ms). It is off by default because Mono's arm64 LLVM backend disagrees with Mono's own code generator about where float structs passed on the stack live. When a method's arguments use up the eight floating-point registers, for example `Pose(Vector3, Vector3, Vector3, Quaternion, float)`, LLVM code places each further float in its own 8-byte stack slot, while JIT and non-LLVM AOT code pack `Vector3`, `Quaternion`, `Color` and similar structs as the ARM64 calling convention requires. LLVM cannot compile every method (Mono silently falls back to its own code generator for some), and JIT-compiled code calls into the images too, so such calls reach the other side with garbage arguments. In Ion Relay this broke the first-person arms' transforms into screen-filling geometry. If you enable it, test the game on a device. Methods whose float and float-struct parameters fit into the eight registers (each float and each struct component counts as one) are safe, as are structs passed with `in`.

The compiler (`Microsoft.NETCore.App.Runtime.AOT.<host>.Cross.android-arm64`, same version as the runtime pack) is downloaded from nuget.org on the first AOT build and verified like the runtime pack. Each compiled image is cached in `%LOCALAPPDATA%\Funke\PlatformCache\Android\aot`, keyed by the assembly and everything it references: the first Release build spends about 5 seconds on the framework (about a minute with LLVM, mostly `System.Private.CoreLib`), later builds only recompile the game's assemblies, which takes seconds. The APK grows by roughly 5 MB (about 15 MB once installed). Development builds skip AOT to stay quick; set `aot` to `true` in a Development profile to measure AOT performance there.

## iOS

The iOS and visionOS builder replaces `Content` on each export. Keep custom project files outside this directory. The Xcode copy phase mirrors `Content` into the app’s `game` directory so renamed or deleted files disappear on incremental builds.

Requirements: a Mac with Xcode, CMake and Python 3.10+. Builds for devices (arm64).

| Option | Meaning |
|---|---|
| `developmentTeam` | Apple team ID. With it the builder runs `xcodebuild` and produces a signed `.app`; without it you get an Xcode project to open, sign and run yourself. |
| `bundleId` | Overrides the bundle identifier generated from company and project name. |

iOS forbids JIT compilation, so C# runs in Mono's interpreter.

## Web

Requirements: Python 3.10+, CMake, Ninja, and a browser/device combination with WebGPU enabled.

See [Web rendering support and limits](../Engine-Core/Web-Rendering.md) for tested effects, browser diagnostics and features that require a desktop player.

- **Games without C# scripts** need the [Emscripten SDK](https://emscripten.org) 4.0.3 or newer (`EMSDK`, or `<engine>/vendor/emsdk`).
- **Games with C# scripts** need the **.NET 11 SDK** with the WebAssembly workload: `dotnet workload install wasm-tools`. The engine is compiled with that SDK's own Emscripten and linked together with the Mono runtime by `dotnet publish`, because WebAssembly cannot create the native/managed call bridges at runtime — they are generated from your assemblies at build time. Point `FUNKE_DOTNET_WASM_SDK` (or the `dotnetSdk` option) at the SDK if it is not the `dotnet` on your `PATH`.

Both native and C# Web exports use the app name as plain text in the browser tab title. Enter the name as you want it displayed. For example, `R&D &copy; 2026` keeps the literal `&copy;` in the title.

The output is a folder with `index.html`. Serve it through `http://localhost` for development, for example with `python -m http.server`, or publish it on an HTTPS static host. WebGPU requires a secure context; an ordinary remote HTTP origin or `file://` is insufficient.

| Option | Meaning |
|---|---|
| `emsdk` | Emscripten SDK for games without C#. |
| `dotnetSdk` | .NET 11 SDK with `wasm-tools` for games with C#. |
| `debugSymbols` | `true` keeps DWARF debug information for browser debugging; the `.wasm` grows roughly tenfold. Function names in stack traces are kept either way. |
| `trimDotnet` | C# games. On by default: the .NET library is trimmed to what the game's assemblies use. `false` ships the whole library (about 20 MB more). |
| `precompileScripts` | C# games. `true` compiles the C# code to WebAssembly instead of interpreting it; see [Precompiled C# on the Web](#precompiled-c-on-the-web). Needs `trimDotnet`. Off by default. |
| `threads` | Games without C#. `true` also builds a player with worker threads; see [Worker threads](#worker-threads). Off by default. |
| `optimizeSize` | `true` compiles the engine with `-Os` instead of `-O3`. The engine `.wasm` becomes about 16 % smaller (UI showcase: 14.5 MB to 12.2 MB, 3.0 MB to 2.7 MB with Brotli), and engine code runs somewhat slower. The first export with this option builds the engine once more into its own cache. |
| `precompress` | C# games. `true` writes `.br` and `.gz` copies next to every `_framework` file, for servers that serve precompressed files (nginx `gzip_static`/`brotli_static`, IIS, ASP.NET static files). It adds about two minutes to the export, and the browser only gets the smaller download if the server is set up for it. |
| `gzipDownloads` | C# games on static hosts. When enabled, the exporter replaces large compressible WebAssembly files, DLLs and the asset registry with `.gzip.bin` files. The loader accepts gzip bytes or content already decoded by the browser. It checks the original file size and retries interrupted runtime downloads before compilation. Takes precedence over `precompress`. Off by default. |
| `onDemandAssets` | Defaults to `true` for single-threaded Web players. Set it to `false` to include all game assets in the startup download. |
| `deferAssetPatterns` | Optional semicolon-separated, case-sensitive glob patterns relative to `Assets/`, such as `Meshes/Decor/*;Audio/Music/*`. These also defer matching assets referenced only by scripts. A wildcard can span subdirectories. Startup scene dependencies remain eager. |
| `assetPackCacheMiB` | Soft limit for downloaded on-demand packs in whole MiB. Defaults to `64`. Set `0` to keep every fetched pack until reload. |

### On-demand assets on the Web

A startup prefab variant can refer to its base by GUID or asset path in `PrefabRef`. The exporter follows the chain for both loose and bundled assets. For scene, prefab and material texture references, the exporter treats `"000200"`, `200` and `200.0` as the same asset ID. Use decimal strings for large GUIDs to avoid floating-point rounding. If it cannot resolve the base, it keeps assets in the initial download.

The Web exporter compares the startup scene with the other scenes listed in the build. It follows references through nested prefabs and material texture slots, including custom texture properties. It uses the source GUIDs and the staged asset registry to group textures, audio, fonts and meshes used by later scenes into files under `web-assets/`. Bundled and loose assets keep their runtime paths. Upload the complete export, including this directory. The total upload stays about the same.

If one pack fails, the scene stops waiting for the other packs. A later error from an abandoned download no longer fails the next load. Other scenes and individual assets still waiting for that pack can receive its error.

Use asynchronous scene loading or `PreloadSceneAsync` when moving between levels. The browser starts fetching material textures during scene preparation and waits for their packs before marking the scene ready. Scene and asset requests share a limit of four parallel downloads. Asynchronous requests for the same pack share a download. After three failed attempts, each request still waiting for that download receives the failure on its next poll. A new request can retry immediately, even while another caller has yet to collect the old failure. A successful synchronous read also clears the failure, so an evicted pack can be downloaded again.

When over budget, the player drops the least recently read packs between frames. It waits for downloads to finish and protects packs used by loaded or pending scenes (including preloads), retained assets, pending asset loads and recent reads. A shared pack stays resident while any owner needs it. Protected packs can exceed the limit. The limit excludes startup data, Wasm memory, decoded assets and GPU allocations.

Revisiting a level can require another download. Increase the budget for frequent backtracking or set it to zero if previously loaded packs must remain available offline. An explicit synchronous read after eviction can block again. See the [Chrome memory and network measurements](../Engine-Core/Platform-Loading-Measurements-2026-12.md#web-pack-cache).

Wait for preload completion before reading the asset synchronously. An uncached synchronous read blocks the main thread and requires synchronous XMLHttpRequest support. It can satisfy a request queued in the same JavaScript turn, but may duplicate a download already in flight. See the [Chrome pack measurements](../Engine-Core/Loading-and-Tools-Measurements-2026-12.md#web-pack-reads). If an embedding host blocks those requests, use the asynchronous APIs or disable `onDemandAssets`.

Assets with no known scene references stay in the initial download unless selected by `deferAssetPatterns`. Use the patterns only for assets that scripts can load later. Startup dependencies, metadata and the beginning of a bundle needed for header reads stay eager. A build with threads, missing scene or referenced prefab or material sources, an unavailable registry, an unknown bundle format or more than 512 packs keeps the eager loading path. Check the browser network panel for `web-assets/` requests when entering a new level.

### Precompiled C# on the Web

A Web export interprets C# code. With the option `precompileScripts` set to `true` the game, its packages, `Funke-ScriptCore` and the trimmed .NET library are compiled to WebAssembly with Mono's AOT compiler. C# then runs 2 to 5 times as fast ([measurements](../Scripting/Mono-Interpreter-Measurements-2026-12.md#ahead-of-time-compilation-on-the-web)). Turn it on when a profile shows that scripts take a noticeable part of the frame, or for games meant for phones.

What it costs, measured with the shooter Fuseline: `dotnet.native.wasm` grows from 17 MB to 36 MB (gzip 5.0 MB to 10.7 MB) and the export takes one to two minutes longer. Only release exports have been tested. Hosts with a limit per file may need the engine file split or compressed.

### Worker threads

By default a Web build has one thread and the job system runs jobs one after another. With the option `threads` set to `true`, the export holds two players: the sequential one, and one in `threads/` whose job system and asset decoding use up to 8 Web Workers. `index.html` picks one at startup:

- **The page is cross-origin isolated:** the threaded player starts. Browsers only allow shared memory between threads on such pages. Serve the game over HTTPS (or `localhost`) with these two headers on every file:

  ```
  Cross-Origin-Opener-Policy: same-origin
  Cross-Origin-Embedder-Policy: require-corp
  ```

  Everything the page loads from other sites then needs a `Cross-Origin-Resource-Policy` or CORS header, and a page that embeds the game in an iframe must be isolated as well. Some hosts offer this as a setting (itch.io: "SharedArrayBuffer support").
- **It is not:** the sequential player starts, and the browser console says why. The game behaves the same, only slower where it relies on jobs.

Game code asks `JobSystem.IsParallel` (C++ `JobSystem::IsParallel()`) instead of checking for the platform.

Measured with native C++ jobs in Chrome 159 on a Ryzen 9 7900X (8 workers, median of 5 page loads, `scripts/ci/web_threads_lane.py`):

| Work | Plain loop | Jobs, isolated page | Jobs, other page |
|---|---|---|---|
| Heavy per item (Mandelbrot rows) | 9.5 ms | 1.2 ms (7.9× faster) | 9.6 ms |
| Light per item | 0.75 ms | 0.21 ms (3.5× faster) | 1.1 ms |
| A few thousand trivial items | below 0.01 ms | 0.09 ms | below 0.01 ms |

Small loops cost more as jobs than as a plain loop, as on desktop. The second player adds about 8 MB to the upload; a visitor downloads only one of the two. The first export with this option compiles the engine a second time.

Limits: C# games cannot use the option, because the .NET runtime for the browser is single-threaded; the export stops with that message. 3D physics steps on one thread in every Web build. Only Chrome has been measured.

### Download size of C# games

Development and release exports of C# games trim the .NET library. Script, package and `Funke-ScriptCore` assemblies are kept whole, so reflection over your scripts, their saved fields and `SaveData`/`JsonSerializer` of your own types work as before. Only .NET library code that none of those assemblies references is removed. Code that finds .NET library types or members by name at runtime, for example `Type.GetType("System.Xml.XmlDocument")` or reflection over the private members of a .NET type, may fail in a trimmed build. Reference such types directly in code, or set `trimDotnet` to `false`.

Measured on the UI showcase (Funke.UI, `_framework` folder):

| | Files | Size | gzip | Brotli |
|---|---|---|---|---|
| Before (whole .NET library) | 189 | 40.1 MB | 13.7 MB | 10.5 MB |
| Trimmed (default) | 38 | 20.0 MB | 6.2 MB | 4.7 MB |
| Trimmed + `optimizeSize` | 38 | 17.7 MB | 5.6 MB | 4.3 MB |

A small 2D game without UI (`Tests/MonoBench`) drops from 189 files and 36.7 MB (11.0 MB Brotli) to 45 files and 17.4 MB (4.7 MB Brotli). Its run times, start on a local server and memory stayed the same, and all compatibility checks gave the same results in both exports; see the [measurements](../Scripting/Mono-Interpreter-Measurements-2026-12.md#android-and-the-trimmed-web-export-23-december-2026).

Of the remaining size, `dotnet.native.wasm` (the engine, SDL, the Mono runtime and native package code) is 14.5 MB, and the managed assemblies are about 5 MB. The engine part of the `.wasm` cannot be trimmed this way. Serve `.wasm` and `.js` files compressed: a host that applies gzip or Brotli on the fly cuts the download to about a third.

Things to know about Web builds:

- `PlayerPrefs`, `SaveData` and other files in `Application.PersistentDataPath` are stored in the browser's IndexedDB for the site, so they survive reloads. Clearing the site data in the browser deletes them.
- `Application.Quit` stops the game and shows a message; a browser tab cannot close itself.
- A frame-rate cap (`Application.TargetFrameRate`) applies when VSync is off, as on desktop, but cannot exceed the display's refresh rate.
- A C# game ships only the parts of the .NET library it uses; see [Download size of C# games](#download-size-of-c-games).
- C# Web exports start downloading game content while .NET initializes. The loading percentage tracks game content bytes, excluding the .NET runtime. Loose files and bundle parts share a limit of 16 simultaneous requests. The loader uses the sizes in `game/funke-content.json` to stream parts directly into their positions in the original file. Export again to get the updated loader and manifest together. Native-only Web exports use Emscripten's separate preload path.
- C# Web exports split runtime content files larger than 128 MiB into download parts under `game/__funke_parts/` without changing bundle compression. This avoids itch.io's 200 MB limit per extracted file. Upload a ZIP with `index.html` at its root, and still check the host's total-size, file-count and path-length limits.
- While a text field is edited, a hidden text area holds the page's focus, so IME composition, pasted text (Ctrl+V), emoji pickers and phone on-screen keyboards reach the field. Copying (Ctrl+C, `Application.ClipboardString`) also writes to the system clipboard; reading it only sees text pasted into the game. On phones the keyboard opens when the field is tapped.
- `VideoPlayer` uses the browser's `<video>` element; see [Video files](../Scripting/Scripting.md).
- The game runs on the browser's frame loop. Jobs run one after another on the main thread, except in games without C# exported with [worker threads](#worker-threads). `Schedule` has then already done the work when it returns, so `Complete()`, dependencies and awaiting a handle work unchanged.
- `LoadSceneAsync`, `PreloadSceneAsync` and `AssetManager.LoadAsync` work without threads: the preparation that runs on workers elsewhere runs on the main thread, one scene file, one batch of prefabs or one asset decode per frame. The frame loop keeps running between those steps, progress and cancellation work as on desktop, and a failed load leaves the loaded scenes untouched. A single large file or image still blocks for its own parse or decode time.

## Screen orientation on phones and tablets

**Project Settings > Display > Mobile > Orientation** decides which way up an Android or iOS game may be held. Left and Right name the side the top of the device points to, the same on both platforms:

| Setting | Allowed |
|---|---|
| Auto | Landscape (either side) when the window is wider than tall, otherwise portrait (either way up) |
| Landscape | Both landscape sides, turns with the device |
| Landscape Left / Landscape Right | Only that side (top of the device to the left / right) |
| Portrait / Portrait Upside Down | Only that way up |
| Portrait (either way up) | Both portrait directions |
| Any except Upside Down | Both landscape sides and upright portrait |
| Any | All four |

The builders write the setting into the Android manifest and the iOS `Info.plist`, so the game starts the right way round instead of rotating after launch. Games always run fullscreen on phones and tablets: the status and navigation bars are hidden, and `Window.IsFullScreen` has no effect there.

## Notches, camera cutouts and rounded corners

On phones and tablets, part of the fullscreen picture sits behind the notch, a camera cutout, rounded corners or the home indicator. UI keeps clear of these automatically: top-level UI elements anchor to the *safe area* instead of the screen edges, so a button anchored to the top-left corner is not hidden under the camera.

Full-screen backgrounds, fades and overlays should cover the whole screen instead. Enable **Ignore Safe Area** on their RectTransform: edges that sit on the safe area then stretch to the screen edge, and children are laid out inside the enlarged rect.

Layouts computed in a script read the insets, in screen pixels, from `Application.SafeArea`:

```csharp
SafeAreaInsets safe = Application.SafeArea;
float usableWidth = Application.ScreenWidth - safe.Left - safe.Right;
```

On desktop and the Web the safe area is the whole screen and `Application.SafeArea.IsZero` is true.

Phones are often much wider than 16:9 (the Pixel 9a is 2.24:1). With the default **Project Settings > Display > UI Scaling > Scale Mode** *Match Width or Height*, a 1920×1080 canvas becomes taller than such a screen and buttons in its corners are cut off. Set **Scale Mode** to **Fit**: the whole reference resolution then always fits inside the safe area, and the extra space appears beside it. **Fill** does the opposite and covers the screen, cutting off edges.

A canvas with a fixed size (for example 1920×1080) then sits as a 16:9 box in the middle of a wider screen, and buttons anchored to its corners stay inside that box. Enable **Fill Parent Width** and **Fill Parent Height** on the canvas RectTransform: it then covers the screen's safe area instead of using its Size, so children anchored to corners and edges move to the screen's corners and edges, while centred content stays centred. Use it on every full-screen container that has edge-anchored children (main menu, HUD, pause screen). A toolbar along the top or bottom edge only needs **Fill Parent Width**; add **Ignore Safe Area** when its background should reach the screen edge.

## On-screen keyboard

Tapping an Input Field on a phone or tablet opens the system keyboard; the system moves the picture up when the keyboard would cover the field. The keyboard matches the field: a number pad for *Integer Number* and *Decimal Number*, a hidden-text keyboard for secret fields. Closing the keyboard (back gesture or hide key) ends editing, the same as tapping outside the field (anywhere that isn't another input field, including buttons and lists).

On Android the keyboard receives the text and selection of the focused non-secret field. Choosing a suggestion replaces the composing word and preserves the keyboard’s caret position, including before an existing suffix. The Android window can pan to expose the focused field. For multiline fields it follows the active visual line. Dismissing the keyboard restores the viewport.

On a Pixel 9a running Android 17 with Gboard, Finanzblick’s amount and date fields left the header in the same position in portrait. Folio’s search field did the same in landscape. Tapping the second line of a long note moved the line from underneath Gboard to y=332–352 on a 1080-pixel-high surface, above the keyboard at y=367. Closing Gboard restored the header to its original position. In GestureProbe, accepting a suggestion in the middle of a sentence and typing another letter placed that letter before the existing suffix. The test apps used separate Android package IDs. The Folio test copy used the current `ValueChanged` event name and the Finanzblick test copy used invariant number formatting for the installed Mono runtime.

The keyboard's delete key edits the field's text on the Java side, like any other keyboard edit. Holding it deletes at the keyboard's own repeat rate; a short tap deletes one character or the selection. On the Pixel 9a with Gboard (8 December 2026) a held delete key removed 38 characters in 2.5 s and kept going for a 9 s hold, about one character every 57 ms; Gboard did not switch to deleting whole words. Earlier engines turned each delete into an engine Backspace press. The resulting field update restarted the keyboard's input and ended the key repeat after one character.

Cut, copy and paste work like in other apps: holding a finger on the text selects the word under it, and dragging selects a range. Android then shows its own floating toolbar (*Cut*, *Copy*, *Paste*, *Select all*, in the phone's language); a long-press on an empty field offers *Paste*. Secret fields never offer *Cut* or *Copy*. On the desktop the same actions are Ctrl+X, Ctrl+C, Ctrl+V and Ctrl+A; macOS uses Cmd instead of Ctrl.

## Debug overlays on phones and tablets

On Windows and Linux, F6 and F7 toggle the runtime stats and log overlays; macOS uses Cmd+Shift+6 and Cmd+Shift+7. Phones and tablets have no F-keys, so on Android and iOS both overlays are always visible while they are enabled (Project Settings › Build › Diagnostics). Unless set there or in `project.json` (`showRuntimeStats`, `showRuntimeLogs`), they are on for the Development profile and off for Release, including `funke build --release`.

## C# on Android, iOS and Web

The desktop player hosts .NET through `hostfxr`, which only exists on Windows, macOS and Linux. On the other platforms `Funke.ScriptRuntime.Mono` embeds the official Mono runtime packs. Android and iOS download them from nuget.org on the first build and check them against the SHA-512 hash NuGet publishes; the Web build takes them from the .NET SDK's workload. Scripts are the same `net10.0` assemblies as on desktop and get `FUNKE_ANDROID`, `FUNKE_IOS` or `FUNKE_WEB` as a define constant.

Limitations on these platforms:

- No ICU data is shipped, so the current culture is invariant: formatting and parsing use invariant rules (`double.Parse("1,5")` gives 15), string sorting and culture comparisons are ordinal, and `new CultureInfo("de-DE")` throws `CultureNotFoundException`. Use `CultureInfo.InvariantCulture` for anything that is saved, sent or parsed. `SaveData`, `PlayerPrefs` and System.Text.Json give the same data as on the desktop; `SaveData` writes LF line endings here and CRLF on Windows, and either form loads on every platform.
- iOS runs scripts in the interpreter, and so does the Web unless [`precompileScripts`](#precompiled-c-on-the-web) is on; it is slower than the desktop JIT. Android Release builds run precompiled (AOT) code, Development builds Mono's JIT, which produces noticeably slower code than the desktop runtime. On the Web, interpreted and measured with Chrome on a desktop CPU, a script update that moves a transform costs about 1.1 µs per entity (desktop: 0.27 µs), arithmetic and engine calls take about 5 times as long as on the desktop, allocation about 17 times and System.Text.Json about 28 times. Android and iOS have not been measured yet. See [Mono interpreter measurements](../Scripting/Mono-Interpreter-Measurements-2026-12.md) for budgets and the benchmark fixture.
- Hot reload is an editor feature and does not apply. On Android and iOS the game assembly is loaded into the default load context, because Mono only uses AOT code for non-collectible assemblies. Extra DLLs next to the game assembly (NuGet dependencies) are still found.

## Writing a platform package

A platform package is a folder:

```text
Funke.Platform.MyConsole/
  funke-package.lua
  Builder/build.py
  Native/            -- usually a CMake project that calls funke_add_engine() / funke_add_runtime()
```

```lua
return {
    name        = "Funke.Platform.MyConsole",
    version     = "0.1.0",
    kind        = "platform",          -- or "build-component" for shared pieces like the Mono runtime
    platform    = "Web",               -- the BuildPlatform it provides
    description = "...",
    builder     = "Builder/build.py",
    hosts       = "windows,macos,linux",
    protocol    = "1",
}
```

The builder is a command-line program speaking the **Funke Platform Builder protocol v1**. The Python SDK in `scripts/platform/funke_platform_sdk` implements it (`run_builder(describe, check, build)`), plus helpers for tool discovery, cached SDL3/Dawn builds and logging.

| Command | Output (stdout, JSON) |
|---|---|
| `describe` | One object: `platform`, `displayName`, `hosts`, `artifact`, `architectures`, `options` (name → description), `protocol`. |
| `check --engine-root <dir>` | One object: `ok`, `issues` (`severity`, `message`, `fix`), `details`. |
| `build --request <file>` | JSON lines: `{"event":"progress","value":0.4,"stage":"..."}`, `{"event":"log","level":"info","message":"..."}`, and finally `{"event":"result","ok":true,"artifact":"<path>","error":""}`. |

The build request names the engine root, project root, the staged content folder (`project.json`, `Assets/`, `FunkeAssets/`, compiled scripts in `bin/<config>/`, `Funke-ScriptCore.dll`, `Licenses/`), the output folder, configuration (`Development` or `Release`), app name and id, version, company, icon, entity bits and the profile's `platformOptions`. `appId` is `com.<company>.<name>` (lowercase letters, digits and `_`, never starting with a digit). `iconPath` is the staged content folder's `AppIcon.png`: square, RGBA, up to 1024 px, never upscaled. It is the project's app icon, or the Funke logo if none is set. The editor shows progress and log events in the build window and publishes the output folder only when the result is `ok`.

The request also lists the engine modules of the project in `modules` and its enabled script languages in `scripting` (`"csharp"`, `"bolt"`); a request without `scripting` means both. `BuildRequest.uses_scripting("csharp")` tells a builder whether to include the C# runtime. With C# off the staged content folder has no compiled scripts and no `Funke-ScriptCore.dll`.

The engine's portable CMake build (`cmake/FunkeEngine.cmake`) compiles the engine and the runtime for any CMake toolchain; a package supplies the toolchain, SDL3 and WebGPU libraries, and its own entry point.
