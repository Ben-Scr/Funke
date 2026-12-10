# macOS verification on Apple Silicon (10 December 2026)

This page records what was run on one Mac and what was not. It supplements the hosted [macOS CI lane](Testing.md#verified-desktop-ci-run), which builds, tests, exports and packages on a `macos-15` runner without a real display, GPU qualification or audio device.

Every result applies to the machine and source state below. A passing row is not a statement about Intel Macs, other macOS versions or other GPUs.

| | |
|---|---|
| Machine | MacBook Pro, Apple M5 Pro (arm64), built-in display at scale 2 |
| System | macOS 27.2.1 |
| Toolchain | Apple Clang 21.0.0 (Command Line Tools, no Xcode), GNU Make 4 from Homebrew, CMake 4.4.4, .NET SDK 10.0.402, Python 3.13 |
| Build | `make config=release` and `config=dist`, deployment target 15.0, Dawn on Metal |
| Source | Working tree at `e659a476` plus the fixes listed under [Problems found and fixed](#problems-found-and-fixed) |

## Results

| Area | Check | Result |
|---|---|---|
| Native suites | `Funke-Engine-Tests`, `Funke-Editor-Tests` (Release) | 1,092 and 302 cases passed |
| GPU, Metal hardware | `gpu_render_test.py --adapter hardware --backend Metal --negative-probe` | Passed on adapter `Apple M5 Pro`: preflight, 22 framebuffer readbacks in five stages, and the expected-failure probe |
| GPU, all gated cases | Both suites with `FUNKE_TEST_RENDER_GPU`, `_ASYNC_ASSET_GPU`, `_MATERIAL_GPU`, `_PREVIEW_GPU`, `_SKINNING_GPU` and `_GPU_TIMER` set | 1,108 and 303 cases passed, including the forced Dawn device loss during a texture upload |
| GPU timer | `gpu_timer_test.py --backend Metal --adapter hardware` | Passed |
| Application start | `application_smoke_test.py` for Launcher and Editor | Both started and exited cleanly |
| C# in the editor | `csharp_scripting_acceptance.py`, `csharp_collections_acceptance.py`, `backlog_editor_acceptance.py` | Passed: identities, spawning, Play reset, hot reload, collection fields through save and reload, scene systems |
| Managed tests | `dotnet test` for `Funke-ScriptCore-Tests` | 765 passed |
| Python tooling | `run_script_tests.py` | 391 ran, 37 skipped for other hosts, none failed |
| Packages | `package_download_adversarial_test.py` | 33 ran, 1 skipped, none failed |
| Native C++ scripts | `native_abi_boundary_test.py`; a probe script in a private editor | ABI fixture passed. The probe compiled, started and reacted to Space in Play mode. A field value of -23 stored in the scene survived an editor restart, and a source change hot-reloaded with the value kept |
| Input, saves, audio | Probe game through `funke run` and `Funke-Runtime --sound` with an input script | Key down/up, Space and a mouse click arrived. `PlayerPrefs` and `SaveData` (with `Grüße 世界`) were read back by a second run. An `AudioSource` reported playing on the real output device after one second |
| Rendering | Engine screenshot of the probe game, and `funke editor screenshot` in Edit and Play mode | The sprite appeared where the input moved it |
| Export | `backlog_export_acceptance.py`; a Development export of the probe with C# and native C++ scripts | Both `.app` bundles ran after being moved to a path with spaces, umlauts and CJK characters, with the source project unavailable. They used the bundled .NET runtime, passed `codesign --verify --deep --strict` (ad-hoc signature) and exited 0 without ABI warnings |
| Crash report | `SIGSEGV` sent to a running game | `Funke-Runtime-<time>.crash.txt` with version, commit and a symbolized backtrace was written to `CrashDumps` |

An earlier session on the same day and machine passed the runtime smoke tests (Release and Dist), `desktop_export_smoke_test.py`, `editor_bridge_test.py`, `agent_workflow_test.py`, `native_scripting_test.py` and the physics module matrices, and the project owner dragged an asset from the Asset Browser to another application by hand.

## Problems found and fixed

| Problem | Effect on macOS | Fix |
|---|---|---|
| The package tool rejected every destination behind a link, and `/var`, `/tmp` and `/etc` are links into `/private` | Installing a package or an Asset Library project failed for projects under `/tmp` or the temp directory | `/var`, `/tmp` and `/etc` are resolved to `/private/...` before the check. Other links are still rejected |
| `make` only copied a rebuilt `Funke-ScriptCore.dll` into the editor's folder when the editor itself relinked | After a managed-only rebuild the editor refused every hot reload with "Funke-ScriptCore changed on disk" | `scripts/BuildManaged.py` refreshes the copies the native programs already hold |
| Two GPU tests looked textures up by a temp path that is a link on macOS | The Metal GPU gate and the device-loss case failed | The tests use the resolved temp directory |
| Acceptance harnesses assumed a flat export folder, a Windows tool path and an editor that is ready at once; their projects did not enable `Funke.Scripting.CSharp` | Four harnesses failed before testing anything | Bundle layout, host tool path, a retry while the editor loads, and the module were added |

## Not verified

- **Intel Macs and macOS 15 or 26.** The build targets macOS 15, but nothing ran on those systems.
- **Installer.** `BuildMacInstaller.py` stopped at its own baseline check: this checkout's `vendor/bin/premake5` came from Homebrew and requires macOS 26. Build it with `scripts/ci/setup_macos_premake.py` first, as the [installer guide](../../../installer/macos/README.md) says. The DMG and its smoke test pass in CI.
- **Notarization and Gatekeeper.** No Developer ID certificate was used. Exported games carry an ad-hoc signature.
- **Editor interface by eye.** Panels, menus, fonts on the high-resolution display and the Inspector were not compared from screenshots; the automated checks drive the editor through the [Editor Bridge](Editor-Bridge.md). The bridge cannot edit an entity with a native script, so changing a native field in the visible Inspector and saving it was not checked.
- **Audible sound.** Playback state was checked, not what the speakers produced.
- **Material export.** `material_export_acceptance.py` needs Pillow, which was not installed.
- **Android, iOS and Web export from a Mac.** Xcode, the Emscripten SDK and the .NET WebAssembly workload were not installed.
- **Sleep and wake, display changes, fullscreen, gamepads, long sessions.**

## Repeat the checks

```sh
export MACOSX_DEPLOYMENT_TARGET=15.0
gmake config=release -j"$(sysctl -n hw.ncpu)" Funke-Managed Funke-Engine-Tests Funke-Editor-Tests Funke-Runtime Funke-Editor Funke-CLI Funke-Launcher
B=bin/Release-macosx-arm64
python3 scripts/ci/gpu_render_test.py --binary $B/Funke-Engine-Tests/Funke-Engine-Tests --adapter hardware --backend Metal --output <new-dir> --negative-probe
python3 scripts/ci/gpu_timer_test.py --binary $B/Funke-Engine-Tests/Funke-Engine-Tests --backend Metal --adapter hardware --output <new-dir>
python3 scripts/ci/csharp_scripting_acceptance.py --cli $B/Funke-CLI/funke --editor $B/Funke-Editor/Funke-Editor --root <new-dir>
python3 scripts/ci/backlog_export_acceptance.py --cli $B/Funke-CLI/funke --root <new-dir>
python3 scripts/ci/package_download_adversarial_test.py
```

Editors and games started by these scripts open behind other windows and stay muted. The runs above used Homebrew's `gmake`.
