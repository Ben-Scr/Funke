# Desktop runtime matrix (December 2026)

This report lists the desktop systems on which one exported game was run, and the result of each check per system. A row is a statement about that system and that export only. Other OS versions, GPUs, drivers or CPU architectures are **Unconfirmed** until a row for them exists.

Each check has one of three results:

- **Pass**: it ran on that system and met the condition in [Checks](#checks).
- **Fail**: it ran and did not meet the condition.
- **Unconfirmed**: it did not run on that system, or the evidence does not meet the condition.

## Reference systems

| Row | OS | CPU architecture | Graphics backend | GPU and driver | .NET | Source and export |
|---|---|---|---|---|---|---|
| Windows | Windows 11 Pro 26H2, build 26300.10251 | x86-64 (AMD Ryzen 9 7900X) | Dawn on Direct3D 12 | AMD Radeon RX 7800 XT, driver 32.0.32029.2010 (18 Nov 2026). The integrated AMD Radeon graphics (driver 32.0.21045.29003) was present and not selected | Bundled .NET runtime 10.0.14 in the export. The machine also has .NET SDK 10.0.403 and runtimes 7 to 10 installed, but the runs blocked them (see [Checks](#checks)) | Working tree on `bd62b08e` with uncommitted changes, Development export, tree hash `cc81aa29…` ([details](#windows-export)) |
| macOS | macOS 27.2.1 | arm64 (Apple M5 Pro) | Dawn on Metal | Apple M5 Pro (integrated). The Metal driver ships with macOS and has no separate version | .NET SDK 10.0.402. The export used its bundled runtime; the version is not recorded | Working tree on `e659a476` plus fixes. The Development export has no recorded hash. Source: [macOS verification](macOS-Verification-2026-12.md) |
| Linux | Unconfirmed | Unconfirmed | Unconfirmed | Unconfirmed | Unconfirmed | No run on a real Linux system with a GPU (see [Linux](#linux)) |

## Results

| Check | Windows | macOS | Linux |
|---|---|---|---|
| Exported game starts and loads its scene and assets | Pass | Pass | Unconfirmed |
| C# script starts and updates every frame | Pass | Pass | Unconfirmed |
| Keyboard and mouse input from an input script | Pass | Pass | Unconfirmed |
| Audio initializes and an `AudioSource` plays | Pass (muted automated run) | Pass (real output device, `--sound`) | Unconfirmed |
| Audible output | Unconfirmed | Unconfirmed | Unconfirmed |
| `PlayerPrefs` and `SaveData` read back by a second run | Pass | Pass | Unconfirmed |
| Exit code 0 after the game quits itself | Pass | Pass | Unconfirmed |
| Runs after the export is moved to a path with spaces and umlauts | Pass | Pass (also CJK) | Unconfirmed |
| Runs from a different working directory with the source project removed | Pass | Pass (project unavailable; the working directory is not recorded) | Unconfirmed |
| Uses only the bundled .NET runtime | Pass | Pass | Unconfirmed |
| Same export identified by a hash | Pass | Unconfirmed | Unconfirmed |
| No graphics driver or backend: error and exit code 1 | Pass (simulated) | Unconfirmed on hardware; the [CI export test](#ci-regression-test) checks it | Unconfirmed; CI checks it on the hosted runner |
| Missing bundled .NET, missing framework, missing `Funke-ScriptCore` or game assembly: named in the log | Pass | Unconfirmed on hardware; CI checks it | Unconfirmed; CI checks it on the hosted runner |
| Minimize, restore and resize without focus | Pass | Unconfirmed | Unconfirmed |
| Focus change to another application and back | Unconfirmed | Unconfirmed | Unconfirmed |
| Session of about 10 minutes | Pass | Unconfirmed | Unconfirmed |
| Sleep and resume | Unconfirmed | Unconfirmed | Unconfirmed |

The macOS column restates the [macOS verification](macOS-Verification-2026-12.md) of 10 December 2026. It ran the same kinds of checks on its own probe game, not on the Windows export, and recorded no export hash. Intel Macs and macOS 15 and 26 were not run.

## Checks

On Windows, each check ran on the export after it was moved to `…\qal008\Prüfung Spiele Ä\Desktop Matrix Ü`. The source project folder was renamed so the game could not reach it. Every run started from the unrelated working directory `…\scratchpad\fremd cwd` with `--background` (the window never takes focus) and its own `--prefs-profile`. `DOTNET_ROOT` pointed at a folder that does not exist and `DOTNET_MULTILEVEL_LOOKUP=0` was set, so an installed .NET could not be used. Automated runs are muted. The log is `%LOCALAPPDATA%\Funke\Logs\DesktopMatrix.log`.

| Check | Condition |
|---|---|
| Start, assets | `Loaded scene: SampleScene` is logged. The engine screenshot shows the 16×16 test texture from `Assets/Textures/Probe.png`, and `Using bundled .NET runtime: <export>\dotnet` is logged |
| Script update | `MatrixProbe.OnUpdate` logs `MATRIX_UPDATE frames=60` |
| Input | The input script presses `D` down and up, then `Space`, then clicks the left mouse button in the window centre. The script logs all four events. `Space` moves the sprite 2 units, which the screenshots before and after the input show |
| Audio | `AudioManager` initializes, logs `Sound muted: automated run`, and the script reports `AudioSource.IsPlaying == true` after one second |
| Save/load | Run 1 logs `prefsRuns=0 saveRuns=0`. Run 2, with the same profile, logs `prefsRuns=1 saveRuns=1 saveText=Grüße 世界` |
| Exit | The input script's `quit` step ends the game; the process exits with 0 and `MATRIX_QUIT` is logged |

### Windows export

The probe project is a 2D project with only the `Funke.2D` and `Funke.Scripting.CSharp` modules. Its scene `SampleScene` has a camera and one entity with a `SpriteRenderer` (PNG texture), a looping `AudioSource` with `playOnAwake` (2-second WAV) and the C# script `MatrixProbe`. The project is set to a 960×540 window with no splash screen and version `1.0.8`. It was exported with `funke build --development --platform Windows`, which built the module-reduced runtime variant `v2-2d-nobolt-notextshaping`.

| | |
|---|---|
| Source | Working tree on `bd62b08e` (13 Dec 2026) with uncommitted changes by several sessions, including the fix below. The hash therefore identifies this export only, not a commit |
| Files | 152 files, 34,658,976 bytes |
| Tree hash | `cc81aa2975c0d55cf77ee3eec8219beb02bd416c79175f68c9192a136ef82168`: SHA-256 of the manifest of `<sha256>  <relative path>` lines, sorted by path, LF line endings. It was unchanged after all runs |
| `DesktopMatrix.exe` | `24b4acffc88a2648ad2ed8772493010e6b657f5d34c592e7fb05e78f8dcae1d2` |
| `Funke-Engine.dll` | `13a06b18c99bbdd72e05f9f4daaccd10d5a658067c4c0b01bc765bf73ce44e86` |
| `Funke-ScriptCore.dll` | `7fe44c08539df89ddf806377f57709e52737bf595950fe414fd8b36925027b25` |
| `bin/Release/DesktopMatrix.dll` | `f0482aeda750ef73bd36c3d42112a29ba3e823cb93b34eed3239bff980f1c65b` |

### Repeated Windows exports on 14 December 2026

The [binary test ZIP](Standalone-Verification.md#windows-host-check-on-14-december-2026) exported the same DesktopMatrix project (version 1.0.8) to two empty output directories using `funke build --development --platform Windows`. This SDK used its full runtime fallback. The two trimmed outputs each had 152 files, identical relative paths and identical bytes. The [standalone harness](Standalone-Verification.md) computed tree SHA-256 `0c9971cf5c1f7883e72226e4af0b19993899d55a13f07443be998e6d41065a5b` on both. The second export reused the trimming cache. An earlier low-space attempt fell back to an untrimmed .NET runtime after ILLink failed, producing 305 files. Check the trim result before comparing hashes.

After relocation to `Game Test Ü`, both launches from another directory used the bundled .NET runtime and exited with 0. The probe logged sprite load, 60 frames, audio playback status, keyboard and mouse events. The second run read back both counters and `Grüße 世界`. The tree hash remained unchanged. This demonstrates repeatability with a warm cache for the binary SDK. Rebuilding the reduced source variant above or comparing cold builds on different machines is still unverified. Local logs are under `bin-int/_agent/urgent14/` (`matrix2.log`, `matrix3.log`, `matrix-clean.txt`, `run-summary.log`).

### Error cases on Windows

The checks broke one part of the moved export at a time, ran it with `--quit-at=3s`, and restored the part afterwards. A system error dialog for loader failures was suppressed with `SetErrorMode`, which the game inherits.

| Case | How | Exit code | What the log says | Result |
|---|---|---|---|---|
| No usable graphics backend | `FUNKE_TEST_GPU_BACKEND=Metal` (not available on Windows) | 1 after 0.2 s | `Metal backend unavailable (No supported adapters)`, then `Initialization failed: … Graphics backend failed to initialize` | Pass |
| Vulkan without a driver | `FUNKE_TEST_GPU_BACKEND=Vulkan`, `VK_DRIVER_FILES`/`VK_ICD_FILENAMES` set to a missing file | 1 after 0.3 s | `Vulkan backend unavailable (No supported adapters)`, then the same initialization error | Pass |
| `Assets` folder missing | renamed | -1 | `Unhandled exception at app boundary: Project load rejected: Project Assets directory not found: <path>` | Pass (the path is named; see limits) |
| `project.json` missing | renamed | 0 | Warning `project.json not found …; falling back to built-in sample scene`, and the built-in scene runs | Pass as a diagnostic; see limits |
| `FunkeAssets` missing | renamed | 0 | Warnings that default textures and the default font are missing; the game itself still runs | Pass |
| Game assembly missing | `bin` renamed | 0 | `C# game scripts not found: <path>\bin\Release\DesktopMatrix.dll. Scripts in the scenes will not run; …` | Pass after the fix below |
| `Funke-ScriptCore.dll` missing | renamed | 0 | `C# scripts are disabled: Funke-ScriptCore is missing or incomplete (<export folder>). …` | Pass after the fix below |
| .NET framework missing in the bundle | `dotnet/shared/Microsoft.NETCore.App` renamed | 0 | The .NET host's `You must install or update .NET …` with the bundle path, then `Failed to initialize .NET runtime: 0x80008096`. No installed runtime is used | Pass |
| Bundled `dotnet` folder missing | renamed | 0 | `Bundled .NET runtime is missing: <path>` | Pass |
| `Funke-Engine.dll` missing | renamed | `0xC0000135` (`STATUS_DLL_NOT_FOUND`) | Nothing: Windows stops the process before the game runs. Without the suppressed error mode, Windows shows its own dialog naming the DLL | Pass (the operating system reports it) |

No case crashed, hung or wrote a crash dump.

### Window and long session on Windows

One run of the moved export with `--quit-at=600s`, from the same working directory with its own profile. A helper changed the window through Win32 calls that do not activate it: `ShowWindow` with `SW_SHOWMINNOACTIVE` and `SW_SHOWNOACTIVATE`, and `SetWindowPos` with `SWP_NOACTIVATE`. The game window was never the foreground window.

| Step (wall clock) | Observed |
|---|---|
| Minimize at 25 s and 55 s, restore at 40 s and 70 s | The window was iconic and then restored. The script's `OnApplicationPaused` ran on each minimize. Game time stood still while minimized: 600 s of game time took 632 s. After each restore the game kept updating, and the engine screenshot at game time 45 s shows the scene |
| Resize larger at 85 s, smaller at 100 s | The engine logged the new framebuffer sizes 1582×853 and 1202×677, and `Application.ScreenWidth/Height` followed. Screenshots at 75 s, 105 s and 595 s show the scene at 1202×677 without stretching |
| 10 minutes | A heartbeat every 60 s of game time, 84,795 frames, then exit code 0 with `MATRIX_QUIT`. No warnings or errors |
| Memory (a leak indicator, not a measurement) | Private bytes were 367 MB at 30 s and 371 MB from 120 s to the end. The managed heap stayed at about 1.5 MB |

Focus changes were not tested: giving the game focus would take it from the user's applications. Sleep and resume were not tested.

## Problems found and fixed

| Problem | Effect | Fix |
|---|---|---|
| A game whose compiled C# assembly (`bin/<config>/<Game>.dll`) was missing started without any message | Every script in the scenes silently did nothing, with exit code 0 and no warning or error in the log | Outside the editor, `ScriptSystem` now logs `C# game scripts not found: <path>` once |
| A game without a complete `Funke-ScriptCore` (dll, `.runtimeconfig.json`, `.deps.json`) logged only `Cannot load user assembly: engine not initialized` | The log did not say which file was missing | `ScriptSystem` now logs `C# scripts are disabled: Funke-ScriptCore is missing or incomplete (<folder>)` once |

### CI regression test

`scripts/ci/desktop_export_smoke_test.py`, which runs in the Windows, Linux and macOS CI lanes, now also checks the moved export for three more cases:

- A game with an unavailable graphics backend must exit with 1 and log `Graphics backend failed to initialize`. The test uses `FUNKE_TEST_GPU_BACKEND=Metal`, or `Direct3D12` on macOS.
- A game without `Funke-ScriptCore.dll` must not start its script and must log the missing ScriptCore.
- A game without its `bin` folder must not start its script and must log the missing game assembly.

The updated test passed locally on the Windows system above. It also passed on hosted runners on 23 December 2026: Linux with software Vulkan ([run 51320165719](https://github.com/Ben-Scr/Funke/actions/runs/51320165719), commit `2b7e72d4`) and macOS on Apple silicon ([run 51305287727](https://github.com/Ben-Scr/Funke/actions/runs/51305287727), commit `378febdc`; a later editor step of that job failed). Hosted runs do not count as matrix rows.

## Observed limits

- **Startup errors are only in the log.** A missing `Assets` folder or graphics driver closes the game with exit code -1 or 1 and no dialog. A player who starts the game by double-clicking sees the window close or never appear.
- **Missing scripting does not stop the game.** If .NET, `Funke-ScriptCore` or the game assembly is missing, the game keeps running without its scripts and exits with 0. Only the log names the problem.
- **A missing `project.json` shows the engine's sample scene** instead of the game, with only a warning. This fallback is meant for running `Funke-Runtime` without a project. An exported game with a renamed executable falls back the same way.
- **A missing `Assets` folder is logged as `Unhandled exception at app boundary`.** The message names the folder, but the prefix reads like a crash.
- **No real driver was removed.** The graphics cases force an unavailable backend or hide the Vulkan driver. A Windows system without a working Direct3D 12 driver was not tested.

## Linux

No row ran on a real Linux system with a GPU. The repository's Linux evidence is from CI and WSL, and it does not count as a matrix row:

- The hosted Ubuntu CI lane runs the runtime smoke test, the missing-graphics-driver test (nonexistent Vulkan ICD) and `desktop_export_smoke_test.py` on software Vulkan (lavapipe) under Xvfb ([CI evidence](Testing.md#verified-desktop-ci-run)).
- The editor startup and recovery workflow passed under WSL2 with Xvfb and lavapipe on 26 November 2026 ([Linux editor acceptance](Testing.md#linux-editor-startup-and-recovery-acceptance)).

A Linux row needs a named distribution, kernel, GPU and Mesa or vendor driver, and the checks above run on one hashed export.

## Repeat the Windows row

1. Create the probe project with `funke create`. Set `modules` to `Funke.2D` and `Funke.Scripting.CSharp`, and add the sprite, audio and script entity described in [Windows export](#windows-export). Give the PNG and WAV `.meta` files.
2. Export it with `funke build --project <dir> --development --platform Windows --output <dir>`. Hash the output, then move it to a path with spaces and umlauts.
3. Rename the source project. From another working directory, with `DOTNET_ROOT` pointing at a missing folder and `DOTNET_MULTILEVEL_LOOKUP=0`, run `<Game>.exe --background --prefs-profile=<new name> --input-script=<file> --screenshot-dir=<dir>` twice.
4. For each error case, rename one part, run with `--background --quit-at=3s`, and rename it back. For the graphics cases, set `FUNKE_TEST_GPU_BACKEND` instead.
5. Run `scripts/ci/desktop_export_smoke_test.py --cli bin/Release-windows-x86_64/Funke-CLI/funke.exe` for the automated subset.
