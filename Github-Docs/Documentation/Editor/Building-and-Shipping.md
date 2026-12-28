# Building and Shipping

The editor exports games for the desktop platform it runs on: **Windows x64**, **Linux** or **macOS**. **Android, iOS and Web** exports come from platform packages; see [Platform Packages](Platform-Packages.md) for their requirements.

## Build a game

Before exporting:

1. Open **Project Settings** and set the executable name, company, version, window mode, icon, and splash screen.
   To apply a company name automatically to future projects, set **Launcher > Settings > Projects > Default company**.
2. Add every required scene to **Build Scenes** and choose a valid startup scene.
3. Select a build profile for your desktop platform (new projects get `Windows`, `Linux` and `macOS` profiles).
4. Use **Development** while testing and **Release** for distribution. **Debug** adds debug binaries and symbols for attaching a debugger. Build profiles can carry their own configuration, defines and test switches; see [Test Builds and Debug Tools](Testing.md).
5. Choose an empty output directory (outside the project or under its `Builds` folder) and click **Build**.

The output directory defaults to `<project>/Builds/<Platform>`. While its last folder is a platform name (`Windows`, `Linux`, `MacOS`, `Android`, `Web`, ...), it follows the active profile's platform; any other folder name is kept as typed.

On Windows, the editor and CLI preserve Unicode names in project folders, asset paths, build destinations and executable paths. The same ownership checks apply to every destination. Choose an empty folder or reuse a previous Funke build folder.

Enter plain text for the app name and version. The Android manifest and the iOS and visionOS property lists escape XML characters such as `&` automatically. For example, enter `R&D` directly. Android keeps text such as `@ORIENTATION@` in a label literally.

The build profile's **Rendering API** applies to the exported game, including **Build and Play**. It can differ from the editor's API: building leaves the editor's rendering setting unchanged and does not request an editor reload. Change the editor's API separately in **Project Settings**.

What the build produces:

| Platform | Output |
|---|---|
| Windows | `<Name>.exe` with `Funke-Engine.dll`, `SDL3.dll`, `nethost.dll` and the game content next to it. A project with [C# switched off](../Engine-Core/Engine-Modules.md#script-languages) ships without `nethost.dll`, `Funke-ScriptCore` and the bundled .NET runtime. |
| Linux | `<Name>` (executable) with `libFunke-Engine.so`, `libSDL3.so.0`, `libwebgpu_dawn.so` and the game content next to it. Ship the folder, e.g. as a `.tar.gz`. |
| macOS | `<Name>.app`: the executable and libraries in `Contents/MacOS`, the game content in `Contents/Resources`, an `Info.plist` with the app id and version, and the icon as `AppIcon.icns`. The bundle is ad-hoc signed; sign and notarize it with your Developer ID before distributing it outside your own Macs. |

From a source checkout the editor builds the export runtime incrementally (MSBuild on Windows, `make` on Linux and macOS). It can omit unused [engine modules](../Engine-Core/Engine-Modules.md), including Box2D/Jolt independently of rendering. The first export with a new module set compiles that variant once, which takes several minutes; the progress line names the variant and says so. Later exports only recompile engine files that changed. Progress never moves backwards, and `funke build --verbose` lists the time of each step. If project assets change during an export, it stops and names the changed files. Native scripts, native engine packages or unavailable variants can require the full runtime; the exporter reports that fallback explicitly. `funke build --exact-modules` rejects a fallback containing unselected modules. A build stops when shipped content uses a component from a disabled module. New reduced variants and platform caches use `v2-` IDs; old `2d`/`3d` binaries are not reused as physics-free builds.

### Linux games from Windows

A desktop game is always built on its own system; nothing is cross-compiled. On Windows, `funke build` can hand the project to a Funke that runs in WSL and bring the finished Linux game back:

```powershell
funke build --project MyGame --platform Linux --worker wsl:Ubuntu --worker-engine ~/Funke --release --verify
```

| Option | Meaning |
|---|---|
| `--worker wsl[:<distribution>]` | The WSL distribution that builds; without a name, the default one. No other kind of worker is supported. |
| `--worker-engine <folder>` | A Funke checkout with a finished Release build, or an installation, inside that distribution. Default: `~/Funke`. |
| `--verify` | Runs the game on the worker for three seconds (needs `xvfb-run`; uses the software Vulkan driver) and fetches `verify.log` and `verify.png`. |
| `--worker-accept-engine` | Builds although the worker runs another engine build than this `funke`. |

The command checks the worker first and stops with `blocked:` and the reason if the distribution, Funke, the .NET SDK or the C++ compiler is missing, the machine is not x86_64, or the engine build differs. It then copies the project's sources (without `Library`, `Builds`, `bin`, `obj` and native build folders), verifies every file by SHA-256, builds the packages and the game with the worker's own `funke`, and deletes its copy after a success.

The output folder (default `Builds/Linux`) receives:

- `<Name>-linux-x86_64.tar.gz`: the game. It stays packed because a Windows drive cannot keep the execute permission. Unpack it on Linux.
- `artifact.sha256`: the hash of every file in it, for `sha256sum --check` after unpacking.
- `worker-build.json` records the worker's engine, .NET and compiler versions, the project and archive hashes, and whether the game ran there. The `build` object includes the selected runtime variant and .NET trim result.

The project folder is only read. The worker gets no credentials; packages that are not in the project's `Packages` folder have to be reachable from the worker. macOS games need a Mac: open the project there.

Desktop exports also compile native C++ scripts, when present, in `NativeScripts/build-export` and include the resulting library alongside the C# assemblies. Release exports use the Dist native configuration with the Release gameplay define. This requires a matching native SDK/source tree, CMake and a compatible C++ compiler. Android, Web, iOS and the experimental visionOS package statically link native scripts into the player. A platform package has to advertise `nativeScripts = "1"` in its manifest. Update older installed packages before exporting. The build request supplies the project root and validated project defines. The shared CMake helper compiles sources in `Assets` and `NativeScripts/Source`, skipping the desktop export shim. Each translation unit has a link anchor so the linker retains static script registrations even when the game also uses a managed Web host. Source files and headers are excluded from the shipped Assets folder. The source checkout and the target compiler are required. The experimental visionOS route depends on the iOS package and supports C++ games with C# disabled and no Bolt scripts. Xcode generation and signing require macOS.

For projects with [Bolt scripts](../Scripting/Bolt.md#desktop-exports), the builder validates each retained `.bolt` source and stages the desktop compiler host and SDK notices with the player. Scene and prefab GUID references keep scripts through unused-asset pruning. For Web, Android and iOS, see the [AOT export requirements and verified limitations](../Scripting/Bolt.md#platform-package-exports).

On Windows that runtime is compiled with the MSBuild of Visual Studio 2022 when it is installed, because the engine itself is built with it; otherwise Visual Studio 2026 with the MSVC v143 toolset is used. Set `FUNKE_MSBUILD` to the full path of an `MSBuild.exe` to choose one yourself. The runtime and the engine packages of the project (for example Funke.UI) are compiled in one parallel build, so the engine compiles once per export, and packages always fit the engine they ship with. This build runs while the C# packages and scripts compile. If a script does not compile, the error appears at once, and the export ends when the runtime build that is still running has finished; the next export then reuses its result.

The build is fail-closed: invalid paths, missing scenes, incomplete scripting artifacts, package failures, and incomplete runtime payloads stop the export instead of publishing a partial folder. The completed directory is staged first and then moved into place.

Do not remove files from the result. The executable depends on the adjacent engine, SDL3, .NET host, ScriptCore, project assembly, package libraries, project configuration, assets, and license folders produced by the build.

List the packages your project uses in its `packages` array. The package resolver includes transitive dependencies and loads them before their dependents; missing or incompatible dependencies prevent the affected packages from loading. See [Versions and dependencies](../Packages/Package-System.md#versions-and-dependencies).

### Saving and replacing files

Default profile creation adds only missing Windows, Linux and macOS profiles. Repeating it preserves existing `.build` files, including under Unicode project paths in Windows hosts using a legacy system code page.

`File::WriteAllText` and `File::WriteAllBytes` create an exclusive temporary file in the destination directory. They replace the destination only after writing and closing the file successfully. A failed write leaves the previous version and unrelated files such as `<name>.tmp` intact. When two writes to the same path succeed, the last replacement wins with one complete version. On Windows, the final replacement retries a sharing or access conflict up to three times. If the destination remains locked, the save fails.

Editor preferences, layouts, scene copies, package metadata, exported PNGs and worker reports use these checks. A failed layout save remains eligible for retry. Asset bundles, language downloads and Roslyn outputs also use separate temporary files for each write. These guarantees apply to individual files.

### Android payload installation

The player reads the APK manifest `funke-payload.txt` at startup. It writes the versioned `.payload-hash` marker only after successfully closing and installing every listed file. A file or marker failure stops startup. The next launch retries extraction. Older unversioned markers trigger a one-time reinstall because they could indicate incomplete data.

An unchanged payload skips extraction. A changed payload hash still replaces all game data on the next launch, including unchanged bundles. Only the manifest is read into a string. The installer streams APK entries through one 128 KiB buffer into staged files. It checks each entry against its uncompressed size before publishing it. Keep enough free space for the entire extracted payload.

Filter Android logs by the `Funke` tag for `Installed game payload` or `Game payload is current`. See the [Pixel 9a extraction measurements](../Engine-Core/Platform-Loading-Measurements-2026-12.md#android-payload).

## Which assets ship

The exporter builds a list of files reachable from the game. When it can determine usage, the list includes the following roots and their dependencies.

- The enabled **Build Scenes**, and everything they reference: textures, audio, fonts, prefabs, Data Assets and other scenes (by GUID, asset path or scene name). References inside those assets are followed too.
- Paths in `project.json` (splash images, cursors).
- Files and folders whose path appears as a string literal in a C# script, e.g. `Path.Combine(Application.DataPath, "Levels/Official")` ships the whole `Levels/Official` folder. A literal scene name, e.g. `SceneManager.LoadScene("Credits")`, ships that scene.
- `AssetManager.FindAll<T>("Prefix")` ships every asset of that type under the prefix. Without a literal prefix, every asset of that type ships.
- Everything in **`Assets/StreamingAssets/`**, unchanged.
- The engine's default font, default shape textures, splash logo and localization files.

With a valid pruning plan, C# gameplay ships as compiled assemblies. An unlisted scene can still ship if another root references it. Unreachable assets and their `.meta` files are omitted. The build log records the skipped files and their total size.

The generated `NativeScripts/Source/NativeScriptExports.cpp` file in a starter project does not prevent pruning. Editing its contents or adding your own native sources disables pruning because the exporter cannot trace native asset references.

Built-in files always come from the engine you build with, so engine updates (a new splash logo, fixed default textures) reach older projects too. The project's own `FunkeAssets/` folder, a copy made when the project was created, only replaces an engine file when you changed that file in the project (it is newer than the engine's).

Put files opened through a computed path in `Assets/StreamingAssets/` when the build cannot infer their use. If dependency analysis cannot prove which files are safe to omit, the exporter keeps them and logs the reason. Invalid retained scenes, prefabs or Data Assets still fail conversion. See [export validation and diagnostics](Build-Asset-Validation.md).

## Asset bundles

In **Build Profiles › Asset Packaging**, enable **Bundle Assets** to ship the staged
`Assets/` and `FunkeAssets/` as `Assets.fbundle` and `FunkeAssets.fbundle`.
**Compress Bundles** enables lossless compression. The **Compression** selector offers
**LZ4** for fast loading or **Zstandard** for smaller bundles (compression level 3).
Both switches default to off. Existing profiles keep LZ4 unless Zstandard is selected.

```json
{
  "bundleAssets": true,
  "compressAssetBundles": true,
  "assetBundleCompression": "Zstd"
}
```

Pruning and binary scene conversion run before bundling. GUIDs and `.meta` data
are preserved. The runtime reads individual files directly from the bundles;
compressed files are decompressed only when requested. Files that do not shrink
are stored uncompressed. Bundles have a versioned index and per-file checksums;
invalid indices reject startup and corrupt payloads fail asset loading.

`Assets/StreamingAssets/` stays loose. Use it for direct C# `System.IO` access or
third-party libraries that require real filenames; bundled assets are available
through Funke's asset APIs. Bundle entries are limited to 2,113,929,216 bytes per
file. Keep larger external files in StreamingAssets.

The settings apply to desktop and platform-package content staging. Ship the
complete output directory, including bundles, StreamingAssets and licenses.
Turning bundling off restores loose assets on the next successful build.

## App icon and cursors

**Project Settings › Branding › App Icon** accepts PNG, JPG, BMP or ICO at any size; use a square image of 1024×1024 or larger. Non-square images are centred on a transparent square. Each build places it next to `project.json` as `AppIcon.png`, so the shipped game finds it even if the source file sits outside `Assets/`.

| Target | Where the icon appears |
|---|---|
| Windows | Embedded in the `.exe` at 16–256 px (Explorer, taskbar, title bar). An `.ico` source is embedded unchanged. The window also gets icons at the exact size for the monitor's DPI. |
| Android | An adaptive launcher icon: the image fills the visible area of the launcher's shape (circle, squircle, rounded square) and the corners outside the shape are cut off, so keep important details away from them. The background layer takes the image's border color; an icon with a transparent border keeps a transparent background. Without an App Icon, the Funke logo is used at 66 % size with a transparent margin, so the shape does not cut it. Android's launch screen (shown until the first frame; on Android 12+ with this icon in the middle) uses the splash screen's background color, so it leads straight into the splash; with the splash screen off it stays black. An icon with a transparent border whose color is close to that background gets a dark or white round plate there, so it stays visible. |
| iOS, Web | Passed to the platform package as a PNG, together with the app id. |
| macOS | `AppIcon.icns` in the app bundle (Finder, Dock), made with `iconutil` from the PNG. |
| Linux, macOS (runtime) | Set on the window at several sizes. GNOME on Wayland only shows icons from an installed `.desktop` file; there the window is grouped by the app id. |

The app id is `com.<company>.<name>`, built from **Company** and the project name as lowercase letters and digits, e.g. `com.benscr.geometrydash`. Without a company it is `com.funke.<name>`.

To show players another name than the project name, set `"productName"` in `project.json` (e.g. `"Marble Run"`, spaces allowed). It becomes the app's label on Android, iOS and macOS and the window title. The project name stays the identity: app id, save-data folder and file names do not change, so a game can be renamed after release without becoming a new app or losing saves.

**Branding › Cursors** sets the default cursor and the cursor over Interactable UI elements. Each has a **Hotspot**: the click point in image pixels, measured from the top-left corner (**Center** for crosshairs). The image keeps its aspect ratio and is 32 px on its longest side at 100 % display scaling. Larger scaling uses sharp images up to 400 %, so source images of 128 px or more look best. On Android and iOS cursor settings are ignored. From C#: `Cursor.SetTexture(texture, new Vector2(x, y))`.

## Player prerequisites

A Windows player machine needs:

- Windows x64 with a WebGPU-capable Direct3D 12 or Direct3D 11 graphics driver. Shipped (Dist) Windows builds have no Vulkan backend; a project whose render backend is **Vulkan** uses Direct3D there and logs a warning. Development builds made with the editor's own configuration keep Vulkan for testing.
- The [.NET 10 x64 Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/10.0), only when **Include .NET Runtime** is off in the build profile.
- The [Microsoft Visual C++ 2015-2022 x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).

A Linux player needs a Vulkan driver and the system libraries required by the engine build and .NET; the release CI baseline is Ubuntu 24.04 x64. For macOS games using .NET 10, the supported baseline is macOS 15. Check Microsoft's [supported systems](https://github.com/dotnet/core/blob/main/release-notes/10.0/supported-os.md) when choosing deployment targets. With **Include .NET Runtime** off, players must install the matching .NET 10 Runtime themselves; Apple Silicon uses Arm64 and Intel Macs use x64.

Desktop build profiles enable **Include .NET Runtime** by default (`"bundleDotNetRuntime": true` in the `.build` file). The exporter copies the newest installed stable patch of ScriptCore's required major/minor version, its matching hostfxr and license notices into `dotnet/` beside the game's ScriptCore files. It checks the native runtime architecture and refuses incomplete installations. The export uses the installed runtime offline; update .NET on the build machine and export again to ship security updates. The SDK and unrelated runtimes are not included.

**Trim .NET Runtime** (on by default, `"trimDotNetRuntime"`) runs the .NET SDK's trimmer (`dotnet publish` with `PublishTrimmed`, `TrimMode=partial`) after staging game and package assemblies. Those assemblies and ScriptCore stay whole. The exporter removes unreachable framework code. Debug exports retain debugger, dump and Windows event tracing resources.

On December 14, 2026, an empty Windows x64 2D Release export with C# and no physics, Bolt or text shaping measured **29.86 MiB** including a private .NET 10.0.14 runtime. The shared framework shrank from 76.3 to 11.8 MiB. The same project without scripting measured **16.57 MiB**. These measurements use source-built runtime variants. Windows Dist variants without 3D favor smaller native code. An installed SDK can ship a larger runtime when it lacks the requested variant.

Run [MeasureLeanExports.ps1](../../../scripts/benchmarks/MeasureLeanExports.ps1) with PowerShell 7 after building the Release CLI. The script creates isolated projects under `bin-int/`, runs 1280×720 windowed games without a splash screen and writes `results.json` alongside the exports. It checks size, variant selection, asset pruning, managed runtime inclusion and successful gameplay startup.

```powershell
scripts/benchmarks/MeasureLeanExports.ps1 -Runs 4 -MeasureMinimized
scripts/benchmarks/MeasureLeanExports.ps1 -Runs 4 -MeasureMinimized -Backend Direct3D11
scripts/benchmarks/MeasureLeanExports.ps1 -ProbeScript
```

Compare the first launch separately from repeat launches. The script leaves system and shader caches intact. `FrameMs` runs from process creation through submission of the first gameplay frame. `PrivateMiB` samples private committed memory about one second later. `MinimizedCorePercent` measures CPU time over two seconds as a percentage of one logical core. The script probe exercises C# scene dispatch and a reflection-based JSON round trip. Only size and functional checks gate CI because hardware and background load affect timing and memory.

- The first trimmed export needs the .NET SDK and downloads the runtime pack from NuGet once. The result is cached in `.funke/build/dotnet-trim`, so later exports of unchanged scripts take seconds.
- If trimming fails, Release stops before publishing the new export. Check the SDK and runtime pack, or turn off **Trim .NET Runtime** to ship the full framework deliberately. Development and Debug warn and use the full framework.
- `funke build --json` reports `dotNetTrimStatus` (`trimmed`, `failed`, `fullFallback` or `notRequested`) and `dotNetTrimError`. After trimming, `frameworkBytesBefore` and `frameworkBytesAfter` measure the shared framework only.
- Scripts that reach .NET types only by name or reflection (`Type.GetType("System...")`, `Activator.CreateInstance` on framework types the game never names) can find them missing. The common collections (`List`, `Dictionary`, `HashSet`, `Queue`, `Stack`) are always kept. If an export fails in such a way, turn the option off.

The player explicitly loads that private runtime, including after moving the game folder or the macOS `.app`. A damaged private runtime fails instead of silently switching to a machine-wide version. Turn the option off for smaller downloads when an installer supplies .NET separately; without an installed runtime that build shows a download prompt. Windows still needs the Visual C++ Redistributable; this option bundles .NET only.

Funke is MIT-licensed ([LICENSE.txt](../../../LICENSE.txt)): you may ship and sell games made with it freely. The license only asks that its notice travels with the engine, which the build already does by placing it, together with the third-party notices, in the output's `Licenses` folder. Keep that folder when you distribute the game.

Saved data (`PlayerPrefs`, `SaveData`) is stored in `%LOCALAPPDATA%\<Company>\<Name>`, taken from **Project Settings**. Set both before your first release: changing them later moves players' saves to a new folder.

## Standalone editor prerequisites

The standard installer and public archives contain compiled applications, assets and `EngineSDK/FunkeSDK.json`. They do not contain engine sources, native headers or a ScriptCore source project. Ordinary C# project creation, Editor play mode and desktop export need the **stable .NET 10.0 SDK**; Roslyn comes from that SDK. Git and a native compiler are not required for this workflow.

Additional tools depend on the work:

- The matching optional Native SDK plus Visual Studio or Build Tools with MSVC v143 14.44 or newer for native scripts and packages.
- Visual Studio 2026 (18.0+) for C# IntelliSense when Visual Studio is selected as the script editor.
- Python 3.10 or newer for the package scaffolding commands.
- CMake for a project's `NativeScripts` target.

Premake and the package authoring scripts are included in `EngineSDK`.

Installed desktop exports select the declared Development or Release runtime directly. An available prebuilt module variant is used when compatible; otherwise the declared full runtime is used without invoking an engine build. Missing configurations and damaged declared runtimes fail explicitly. Cross-platform builders that compile the engine still require a complete source checkout and the target toolchain.

Linux CI includes two smaller 2D Release players with C# and Bolt, one with Physics2D and one without. Both omit text shaping. For a custom SDK, build each Dist variant first and pass its ID to `scripts/CopyEngineSdk.py` with `--release-variant` for each one. The script ignores unlisted builds in `bin/`.

Linux Release and Dist builds use GNU binutils to separate symbols before copying binaries or recording package fingerprints. Keep `bin/PrivateSymbols/Linux/.build-id/` with the matching release. In GDB, point `set debug-file-directory` at the parent of `.build-id`. Debug builds keep symbols in the binaries. The Linux Dawn build optimizes for size and retains Vulkan and OpenGL.

Use [Standalone Verification](Standalone-Verification.md) for the automated Launcher/create/edit/play/export/player gate and the separate Windows Sandbox recipe. A restricted host run is recorded separately from a clean-machine result.

## Validate a game release

Test the exact folder or archive you plan to upload:

1. Copy it to a clean Windows x64 VM that has no Funke source checkout and no developer SDKs.
2. Install only the player prerequisites above.
3. Launch the executable from a path containing spaces and non-ASCII characters.
4. Exercise the startup scene, scene changes, C# scripts, native and managed packages, audio, input, save data, fullscreen/window switching, and shutdown.
5. Confirm no absolute developer paths appear in logs or configuration.
6. Unzip the final archive into a second clean directory and repeat the launch test.
7. Scan the archive and record its checksum before publishing.

Treat the clean-machine run as a release gate. Repository CI can verify structure and startup behavior, but it cannot prove that an arbitrary customer machine has the expected drivers and runtimes.

Desktop CI also creates and exports a small C# game, moves its output to a path containing spaces and non-ASCII characters, and runs it with global .NET discovery redirected to a missing directory. It requires the game's script marker and the bundled-runtime log message. Two negative checks remove the framework or the entire private runtime and require startup to fail without falling back to the build machine's installation. Run this check locally with `python scripts/ci/desktop_export_smoke_test.py --cli <path-to-funke>`.

For real browser, Android and iOS simulator runs of already exported games, use [Platform Export Testing](Platform-Export-Testing.md). Those checks require C# success markers and rendered pixels, and retain evidence for each run. The Web workflow is opt-in and consumes an export artifact; mobile checks need an explicitly selected device or simulator.

## Build the standalone engine distribution

Engine maintainers need Visual Studio with MSVC v143 14.44 or newer, the .NET 10 SDK, Python 3.10 or newer, Git, CMake, and a recursive submodule checkout.

After a fresh clone, build the git-ignored Dawn/WebGPU dependency once. A release-only Dawn build is sufficient for the publish bundle:

```powershell
$env:DAWN_BUILD_CONFIGS = "Release"
$env:DAWN_SKIP_PREMAKE = "1"
.\scripts\dawn\SetupDawn.bat
Remove-Item Env:DAWN_BUILD_CONFIGS
Remove-Item Env:DAWN_SKIP_PREMAKE
```

Generate project files once:

```powershell
.\scripts\Setup.bat
```

Build the Release editor/runtime, the stripped Dist runtime, the package tool, ScriptCore, Launcher, SDK payload, notices, and then run the structural verifier:

```powershell
.\scripts\BuildWindows.ps1 -PublishBundle
```

The verified folder and upload artifacts are:

```text
bin\Release-windows-x86_64\Funke-Launcher\
bin\Release-windows-x86_64\Funke-Editor-<version>-Windows-x64.zip
bin\Release-windows-x86_64\Funke-Editor-<version>-Windows-x64.zip.sha256
bin\Release-windows-x86_64\PrivateSymbols\Funke-Editor-<build-id>-Windows-x64-symbols.zip
```

The version comes from `Version.props`. The build ID combines that version with the exact Git commit and is embedded in native and managed binaries plus `BuildMetadata.json`. The build extracts the ZIP into a temporary path containing spaces and non-ASCII characters, verifies that extracted copy, and records its SHA-256. The archive includes:

- Launcher, Editor, and Development Runtime executables.
- The prebuilt `EngineSDK\Runtime-Dist` runtime used for Release game exports.
- Funke-ScriptCore and Funke-PackageTool artifacts.
- Premake, the package workspace scripts, and package create/remove/version tools.
- A versioned SDK manifest with the installation's capabilities and runtime paths.
- Funke, third-party, Dawn, font, and .NET redistribution notices.

Maintainers can add native headers, import libraries and required third-party headers with `BuildWindows.ps1 -PublishBundle -IncludeNativeSdk`, `BuildInstaller.ps1 -IncludeNativeSdk`, or `PackagePosix.py --include-native-sdk`. Developer Launcher staging retains this optional Native SDK; public archives and installers omit it by default.

PDB files are excluded from the public archive. A separate build-ID-keyed private symbols archive contains the exact Release and Dist PDBs, a binary hash manifest, and the build identity needed to diagnose crash dumps.

The CI artifact's 90-day retention is transfer storage only. Copy every private symbols archive to durable, access-controlled storage and retain it for the full supported lifetime of that exact release, plus any longer crash-report retention period.

The structural verifier can also be run directly:

```powershell
.\scripts\verify-standalone-zip.bat Release
```

## Engine release checklist

For signing-account setup, repository protection and the handoff from a preparation draft to signed tag artifacts, see [Desktop engine release operations](Release-Operations.md).

The explicitly approved first preview `v2026.1.0-beta.1` may be published unsigned for early testers, with Windows/macOS restrictions and pending manual acceptance disclosed. This exact exception is defined in `scripts/release_policy.py`; all other release tags follow the signing and final-acceptance requirements below. CI, clean build identity and checksums remain mandatory for the preview.

Before tagging a public release, merge the changelog fragments (`python scripts/dev/Changelog.py assemble` moves every `changes/<Section>/*.md` into `[Unreleased]`), update `Version.props`, add the exact version to `CHANGELOG.md`, and use the matching `v<version>` tag. A release build fails while unmerged fragments are left. Prerelease and final versions are distinct: for example, `v2026.1.0-rc.1` requires `FunkeVersion` to be `2026.1.0-rc.1`.

For unsigned local candidates, the normal publish command is sufficient. Signed release tags require Authenticode signing and a detached CMS signature over the checksum. Store `FUNKE_SIGNING_CERTIFICATE_BASE64` and `FUNKE_SIGNING_CERTIFICATE_PASSWORD` in the protected `windows-release-signing` environment. Configure `FUNKE_SIGNING_TIMESTAMP_URL` as a repository variable when timestamping is required, and `FUNKE_SIGNING_PUBLISHER` (the certificate's common name) as a variable: signed tags are blocked without it, and CI verifies the final ZIP and setup against that publisher.

Before tagging a public release:

1. Confirm GitHub rulesets protect the default branch and release-tag path and require both the `windows-build` and `linux-build` CI jobs. This repository setting is external to the checkout; do not publish a tag while either required check is absent.
2. Run `.\scripts\RunTests.bat --release`, then `.\scripts\RunTests.bat` to cover both Release and Debug native tests.
3. Run `dotnet test Tests\Funke-ScriptCore-Tests\Funke-ScriptCore-Tests.csproj -c Release`.
4. Run the project-local package smoke test:

   ```powershell
   .\scripts\ci\project_package_smoke_test.ps1 -Configuration Release
   ```

5. Run `.\scripts\ci\core_module_build.ps1` so the isolated core-only Engine must link as a complete shared library.
6. Create and verify the release-candidate artifacts with `.\scripts\BuildWindows.ps1 -PublishBundle`.
7. Copy the Launcher bundle to a clean Windows VM, install the standalone editor prerequisites, and create, open, play, build, and run a small project containing both a C# and native package.
8. Run the packaged Launcher, Editor, and Dist Runtime smoke tests and require their natural zero exit after the stable-frame marker.
9. Run the exported-game checks on real targets, bound to the release commit: make a clean checkout of it with `.\scripts\dev\CleanCheckout.ps1 -Path <new folder> -Commit <tag commit>`, then run `.\scripts\dev\WebSmoke.ps1 -Adapter hardware -BuildEvidence -SourceRoot <folder>` on a machine with a GPU and `.\scripts\dev\AndroidSmoke.ps1 -Serial <test device> -BuildEvidence -SourceRoot <folder>`. Keep both `summary.json` files; the Web one must say `"hardwareCompatibilityEvidence": true`. The CI job `web-export-smoke` runs on SwiftShader and is no hardware GPU evidence. [Platform export testing](Platform-Export-Testing.md)
10. Review the bundled licenses and the matching `CHANGELOG.md` section.
11. Move the private symbols artifact to durable, access-controlled storage under its build ID, and retain it for the release's full supported lifetime. Do not treat the 90-day CI artifact as the archive of record.
12. Verify the archive checksum and detached signature:

   ```powershell
   .\scripts\VerifyRelease.ps1 `
       -ArchivePath .\Funke-Editor-<version>-Windows-x64.zip `
       -ChecksumPath .\Funke-Editor-<version>-Windows-x64.zip.sha256 `
       -ExpectedSignerThumbprint <published-code-signing-thumbprint> `
       -RequireSignature
   ```

CI runs on pushes, pull requests and manual dispatch. Python tooling tests and C# ScriptCore tests run independently on Windows, Linux and Apple Silicon macOS; the C# jobs use AnyCPU and upload TRX results without waiting for Dawn or native builds. Native jobs build and test the desktop engine, and runtime smoke tests cover Release/Dist on macOS, Release/Debug/Dist on Linux, and the packaged Windows applications and installer. The Windows standalone job downloads the public archive onto a fresh runner whose sparse checkout contains only the verification script. A draft release requires this gate, all desktop jobs and the managed-test matrix to pass.

Android helper tests, iOS/Web export orchestration tests and Web preview tests run in the Python matrix. The export tests substitute external compilers and downloads: they do not compile APKs, sign iOS apps or execute WebAssembly in a browser. The CI job `web-export-smoke` builds real Web exports of a test game with the production builder, binds them to the commit and runs them in headless Chrome on the SwiftShader WebGPU adapter. Hardware-GPU browser and device export checks remain part of release validation (step 9). A public tag should be created only after the clean-machine engine and exported-game checks pass.

CI regenerates `--module-profile=core` into `premake/generated/core` and builds the isolated Engine on Windows and Linux. Linux CI also runs the Debug engine tests in separate `--sanitize` and `--coverage` variants. AddressSanitizer and UndefinedBehaviorSanitizer fail the job on runtime defects; lcov publishes the engine coverage report. The core, sanitizer, and coverage object directories are distinct, so none of these gates can reuse full-profile or uninstrumented objects.
