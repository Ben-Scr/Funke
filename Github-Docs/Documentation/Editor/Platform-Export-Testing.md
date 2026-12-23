# Test an exported game on a device or browser

`scripts/ci/platform_export_smoke.py` runs an **already exported game**, requires messages emitted by its C# scripts, captures its rendered image, and checks expected image colors. It fails on missing messages, script exceptions, browser errors, crashes, timeouts or wrong pixels. It saves the log, screenshot and `result.json` in a new evidence directory. Export/build success alone does not pass this check.

The ordinary Python builder tests still substitute external compilers. This harness is a separate, opt-in release check against real APKs, WebAssembly exports or simulator apps; it does not compile the game or provision a device.

Results distinguish four evidence levels. A green builder unit test does not qualify a platform:

| Evidence level | Required evidence | Current producer |
|---|---|---|
| `unit_mock` | Builder logic with substituted compiler outputs | `test_android_builder.py`, `test_ios_builder.py`, `test_web_builder.py` |
| `real_build` | Actual compiler invocation, source commit, toolchain versions and export hash | `build_export_evidence.py --builder-request` receipt, checked by this harness with `--build-evidence` |
| `real_runtime` | The identified artifact runs, emits the required markers and passes pixel checks | `platform_export_smoke.py` |
| `physical_device` | The same identified build runs on documented physical hardware | Separate device evidence; browser/emulator/simulator results cannot substitute |

The minimum qualification matrix remains open until the corresponding evidence is retained:

| Platform | Builder unit tests | Real build | Real runtime | Physical device |
|---|---|---|---|---|
| Web | Available, `unit_mock` | `web_smoke_lane.py --build-evidence`, locally and in the CI job `web-export-smoke` | Browser lane; CI on software WebGPU only | Hardware adapter check separate (`WebSmoke.ps1 -Adapter hardware`) |
| Android | Available, `unit_mock` | `android_smoke_lane.py --build-evidence` (local, no CI device) | Opt-in device or emulator run | Bound run on a Pixel 9a (below) |
| iOS | Available, `unit_mock` | Unverified by this harness | Opt-in simulator run | Unverified; this harness only supports simulators |

## Prepare a small test project

Use a dedicated test application identifier, such as `dev.funke.exportsmoke`. Give the scene an unmistakable stationary image, for example a magenta square at its center against a dark background. Attach a script that logs a unique marker after several successful updates:

```csharp
using Funke;

public class ExportSmoke : EntityScript
{
    private int m_Frames;

    public override void OnUpdate()
    {
        if (++m_Frames == 120)
            Log.Info("FUNKE_EXPORT_SMOKE_SCRIPT_OK");
    }
}
```

For a stronger release gate, have the script test the required game behavior (asset load, input, audio initialization and save/load round-trip), emit distinct success markers only after those checks pass, and repeat `--expect-log` for each. The harness proves only the behavior actually asserted by those markers and pixels; it cannot determine whether a sound was audible from a screenshot.

All platforms need Python 3.10+ and Pillow (`python -m pip install Pillow`). Global options must come **before** the platform name. `--expect-pixel x,y,R,G,B` uses normalized screenshot coordinates and RGB bytes; repeat it for several known locations. The default color tolerance is 12. Web screenshots cover the game canvas; device screenshots cover the whole display, so account for orientation and system bars. Choose test colors and positions in advance rather than accepting whatever a broken export draws.

## Web

Install Node.js and Playwright in your test environment (`npm install playwright`; `npx playwright install chromium`), or point `NODE_PATH` to an existing installation. An installed Chrome/Edge can be selected using `--browser-executable` or `--browser-channel chrome|msedge`. The browser must provide a working WebGPU adapter; absence of one is a failure, not a skipped success.

```powershell
python scripts/ci/platform_export_smoke.py --output output/web-smoke-001 --expect-log FUNKE_EXPORT_SMOKE_SCRIPT_OK --expect-pixel 0.5,0.5,255,0,255 web --entry Builds/Web/MyGame/index.html --browser-channel chrome
```

The harness serves the export on loopback with the required cross-origin isolation headers, launches a fresh browser context, waits for the script marker and watches for errors for another two seconds. `--settle` increases that observation period. `--browser-arg=...` passes an explicit browser flag when a CI environment requires one. It does not disable the browser sandbox or fake WebGPU support.

### Software and hardware WebGPU adapters

Every Web run records the browser's WebGPU adapter (`vendor`, `architecture`, `device`, `description`, `isFallbackAdapter`) in `runtime.json` and classifies it in `result.json` under `gpu.class`: `software` (fallback adapter, SwiftShader, llvmpipe/lavapipe, WARP/Basic Render Driver), `hardware`, `unknown` or `none`. The vendor the engine logged (`WebGPU initialized … vendor='…'`) must match the browser's adapter, otherwise the run fails. `--expect-adapter software|hardware` (before `web`) fails the run if the class differs. A passing software run says so in `evidenceLevels.real_runtime.reason` and has `gpu.hardwareCompatibilityEvidence: false`; it is never hardware GPU evidence.

Chrome gives a WebGPU adapter without any GPU only with all of these flags (checked in Chrome 158 on Windows: `vendor google`, `architecture swiftshader`, `isFallbackAdapter true`; without `--enable-unsafe-webgpu` there is no adapter, and `--use-angle=swiftshader` alone does nothing for WebGPU):

```text
--enable-unsafe-webgpu --enable-features=Vulkan --use-vulkan=swiftshader --use-webgpu-adapter=swiftshader --enable-unsafe-swiftshader --disable-vulkan-surface
```

### The Web smoke lane

`scripts/ci/web_smoke_lane.py` builds real Web exports of the versioned fixture `Tests/WebSmoke` with `funke build --platform Web --development` and runs this harness on them. It runs the same way on Windows and Linux; `scripts/dev/WebSmoke.ps1` is a wrapper with the same options.

| Case | Expected | Checks |
|---|---|---|
| `pass` | pass | C# marker, magenta sprite pixel, background pixel, adapter class |
| `async-loading` | pass | EDT-024: scenes and a texture through the asynchronous APIs without threads |
| `physics-off` | pass | PM-24: C# physics calls in an export compiled without `Funke.Physics2D`/`Funke.Physics3D` (below) |
| `physics-on` | pass | PM-24: the same calls with both physics modules (Box2D and Jolt in WebAssembly) |
| `adapter-mismatch` | fail | the `pass` export with the opposite `--expect-adapter` |
| `wrong-pixel`, `missing-marker` | fail | wrong expected colour, a marker the game never logs |
| `broken-artifact` | fail | game assembly deleted from the export (HTTP 404) |
| `no-webgpu` | fail | WebGPU disabled in the browser |
| `script-exception`, `no-script-runtime` | fail | a script that throws, an export without the C# runtime |

With `--build-evidence` (below) the `ok` export comes from the production builder of a clean checkout, and these cases are added. Every rejected receipt fails before the browser starts:

| Case | Expected | Checks |
|---|---|---|
| `bound-pass` | pass | the `pass` checks plus the receipt: same commit, platform, export hash, production builder |
| `foreign-artifact` | fail | the receipt of the `ok` export presented for the `script-exception` export |
| `wrong-commit` | fail | the right receipt with another `--expected-commit` |
| `wrong-target` | fail | a receipt whose builder target names another platform |
| `command-receipt` | fail | a receipt of an arbitrary build command (`builder.mode: command`) under `--require-builder-request` |
| `mock-receipt` | fail | the receipt marked `unit_mock`, as a builder unit test with substituted compilers would be |

`--adapter software` adds the SwiftShader flags and requires every passing case to report a software adapter: this is the regular CI lane. A `--source-root` other than the running checkout builds with its own platform cache (`--bound-platform-cache`, default `<source-root>/../platform-cache`). `--adapter hardware` requires a hardware adapter and is the separate release check (`WebSmoke.ps1` defaults to it). `--case` runs a subset. The lane writes `summary.json` with every case's exit code, artifact hash, browser version, adapter and engine adapter line.

```powershell
scripts\dev\WebSmoke.ps1 -Adapter software          # what CI runs
scripts\dev\WebSmoke.ps1 -Adapter hardware          # release check on a machine with a GPU
```

### Script performance on the Web

`scripts/ci/mono_bench_lane.py` (wrapper `scripts\dev\MonoBench.ps1`) exports the fixture `Tests/MonoBench` for Windows and Web and runs both exports in alternating rounds. It reuses the browser driver of this harness, which with its `collectMetrics` option also records the time from navigation to each marker, the WebAssembly memory size and Chrome's process CPU times. Results and method: [Mono interpreter measurements](../Scripting/Mono-Interpreter-Measurements-2026-12.md).

The CI job **Web export smoke (software WebGPU)** (`web-export-smoke` in `.github/workflows/ci.yml`) runs the lane on `ubuntu-24.04` after `linux-build`, with the funke CLI that job built, the preinstalled Google Chrome, the .NET 11 SDK with `wasm-tools` (cached), Ninja and the pinned vendor patches applied. SDL3, emdawnwebgpu and the seeded Emscripten cache are cached; Dawn sources are fetched only on a cache miss. It uses `--build-evidence` (next section) with the job's own checkout as the clean source and `$GITHUB_SHA` as the expected commit, and uploads `summary.json`, every run's evidence, the build receipt and the staged request. Its per-lane record (`real_runtime_software_gpu`) is part of the `ci-evidence` aggregate on full and Linux/POSIX runs, so a failing Web lane fails the aggregate and a release. The aggregate keeps `hardware_gpu` as `not_run`: GitHub's runners have no GPU, and the hardware check stays a separate release step (`WebSmoke.ps1 -Adapter hardware -BuildEvidence`, see [Building and Shipping](Building-and-Shipping.md#engine-release-checklist)).

### PM-24 physics calls in the browser

`Tests/WebSmoke/Variants/Physics/PhysicsProbe.cs` creates off-screen 2D bodies (static ground, falling box) and a 3D floor when Funke.3D is present, then logs what `Physics2D`/`Physics3D` queries, gravity, `AddComponent<Rigidbody2D>()` and `LinearVelocity` returned. It also calls the native binding slots (`Physics2D_GetGravity`, `Physics2D_Raycast`, `Rigidbody2D_GetLinearVelocity`, `Physics3D_GetGravity`, `Physics3D_Raycast`) directly with NaN and `0xDEADBEEF…` sentinels in every out-parameter, because the public wrappers zero their own locals and would hide an uninitialised output. The lane compares the exact lines with the module contract in [Engine Modules](../Engine-Core/Engine-Modules.md):

- **without the modules** every query misses, gravity is `0`, `AddComponent<Rigidbody2D>()`/`<BoxCollider2D>()` return `null`, every sentinel is overwritten with `0`, nothing throws, and each module logs exactly one error (`A script used the Funke.Physics2D API, but this build was compiled without the Funke.Physics2D module. The call does nothing.`), allowed with `--allow-error`;
- **with the modules** the 2D and 3D raycasts hit the floors at distance 9.50 with normal (0, 1), the overlap finds the ground, the box falls, and the 2D/3D gravities are −9.80 and −9.81.

The **Exported Web game smoke** GitHub Actions workflow can be dispatched with an existing run ID, exported-game artifact name, HTML entry, script marker and expected pixel. It downloads that artifact and executes its WebAssembly in Chromium with the SwiftShader flags above and `--expect-adapter software`, then uploads the evidence even on failure. This is a software-rendering smoke check; retain a real-GPU browser check for release qualification.

## Android

Install Android platform-tools, enable debugging on a **test** device and authorize the computer. Choose the exact serial from `adb devices`; the script never selects a device implicitly. The current arm64 export needs a compatible device or emulator.

```powershell
python scripts/ci/platform_export_smoke.py --output output/android-smoke-001 --expect-log FUNKE_EXPORT_SMOKE_SCRIPT_OK --expect-pixel 0.5,0.5,255,0,255 android --apk Builds/Android/MyGame.apk --serial DEVICE_SERIAL --package dev.funke.exportsmoke
```

This installs and launches the APK, reads logs for that process and captures the display. It refuses to replace an installed package unless `--replace` is given. The test stops its application when finished, leaves the APK installed, and does not clear user data or the device's log buffer. Use a dedicated test package and device.

`runtime.json` records the device: manufacturer, model, SoC, Android version and API level, build fingerprint, supported ABIs, the ABI the package was installed for, whether it is an emulator, and the GPU adapter the engine reported. A passing run on a device without emulator properties sets `evidenceLevels.physical_device` to `passed`.

Options after `android` add steps that run in this order, each in the same process unless stated otherwise:

| Option | Step | Fails when |
| --- | --- | --- |
| `--tap X,Y` with `--expect-after-tap` and `--expect-pixel-after-tap` | Taps a normalized display point after the start-up checks, waits for the markers and checks a second screenshot, `game-after-tap.png` | marker missing, wrong pixel |
| `--expect-after-resume` | Presses Home, waits 2 s, brings the activity back | the process died or restarted, marker missing |
| `--expect-on-exit` | Presses Back; requires the markers and SDL's `Finished main function` (the game's `main()` returned), then waits until the activity left the foreground | marker missing, activity still in front |
| `--expect-after-relaunch` (needs `--expect-on-exit`) | Launches again; requires the markers from a new process | marker missing, or the quit process ended with any reason other than `EXIT_SELF` |

After the steps, any entry of the package in the crash log buffer fails the run, as does an exit reason such as `CRASH`, `CRASH_NATIVE` or `ANR` (`dumpsys activity exit-info`, saved as `exit-info.txt`).

The process of a game that quit is not ended right away. SDL keeps it cached after `main()` returns, and the next launch ends it with `System.exit(0)` (`EXIT_SELF`) before Android starts a fresh process. This is why the exit step checks that `main()` returned rather than that the process ended.

### The Android smoke lane

`scripts/ci/android_smoke_lane.py` (QAL-014; wrapper `scripts/dev/AndroidSmoke.ps1 -Serial <serial>`) builds Development APKs of the versioned fixture `Tests/AndroidSmoke` with `funke build --platform Android --development` and runs the harness on the device given by `--serial`. Its `AndroidProbe` script logs a marker only after the game itself has observed the behaviour. It covers C# updates, a PNG texture and a WAV loaded from the APK, a silent one-shot that is playing, touch (the magenta marker turns cyan), pause and focus callbacks, `Application.Quit` from the Back key, and on the next launch the PlayerPrefs value and the file in `Application.PersistentDataPath` that the first run saved.

| Case | Expected |
| --- | --- |
| `pass` | passes all steps above |
| `wrong-pixel`, `missing-marker` | fail on the same APK |
| `script-exception` | fails: the APK adds the `Thrower` script from `Tests/WebSmoke` |

`--build-evidence` (wrapper `-BuildEvidence -SourceRoot <clean checkout>`) builds the `ok` APK with the production Android builder of a clean checkout under `build_export_evidence.py --builder-request` and adds `bound-pass` (all `pass` steps plus the receipt), `foreign-artifact`, `wrong-commit`, `wrong-target`, `command-receipt` and `mock-receipt`, as in the Web lane. The rejected receipts fail before anything is installed. The receipt names NDK clang, CMake, Ninja, `javac`, `d8`, `apksigner` and Python with their versions; `d8` and `apksigner` are asked with the builder's JDK. Before each case the lane waits (up to 15 minutes) while another app is in front of the device, so lanes sharing a device do not take each other's screen.

The lane uninstalls the test package `com.funkesmoke.androidsmoke` before each case, so every run starts without save data, and once more at the end. `summary.json` records the commit and whether the working tree had changes, the SDK, NDK, build-tools, platform and JDK versions, adb, the device identity, and each APK's size and SHA-256. Without `--build-evidence` the APK is not bound to a clean commit (QAL-023), so `real_runtime` stays `unverified` even when every case passes.

## iOS Simulator

On macOS with Xcode, supply a `.app` **built for the simulator**, its bundle identifier and the exact UDID of an already booted simulator (`xcrun simctl list devices booted`). A signed device `.app` cannot run in the simulator. Funke's current iOS export targets physical devices; prepare the simulator build separately with a matching native/Mono toolchain. This harness does not convert a device build into a simulator build and does not certify physical-device signing or deployment.

```bash
python3 scripts/ci/platform_export_smoke.py --output output/ios-smoke-001 --expect-log FUNKE_EXPORT_SMOKE_SCRIPT_OK --expect-pixel 0.5,0.5,255,0,255 ios --app Builds/Simulator/MyGame.app --device SIMULATOR_UDID --bundle-id dev.funke.exportsmoke
```

Replacing an installed simulator app also requires `--replace`. Keep a separate physical iOS device check in the release checklist.

## Record release evidence

Keep `result.json`, `runtime.json`, `game.log` and `game.png` together. Report format 2 records `evidenceLevels`, the selected target and a SHA-256 inventory of the APK, complete Web entry directory or iOS app directory. The inventory hashes the canonical JSON file list (sorted paths, byte counts and SHA-256 per file); the source directory itself is not part of the digest. The harness hashes before and after the run and rejects an artifact changed during validation. Keep the evidence directory outside the export, and use regular files rather than linked payloads. Runtime versions are recorded when the selected tool starts successfully.

`passed` describes only this runtime invocation. Without build provenance, even a successful smoke leaves `real_runtime`, `sourceCommit` and `buildToolchain` unverified/null. `qualification` always remains `unverified`; a smoke is not a complete platform qualification. Missing runtime tools/devices produce a blocked runtime result.

For a build-bound runtime check, supply both `--build-evidence receipt.json` and
`--expected-commit <full-lowercase-40-character-commit>` before the platform name.
The expected commit must come from the calling build job. The receipt must come
from a trusted successful **real compiler build**, with its compiler logs retained:

```json
{
  "formatVersion": 1,
  "platform": "web",
  "sourceCommit": "<full source commit>",
  "artifactSha256": "<sha256-file-inventory-v1 digest>",
  "evidenceLevel": "real_build",
  "passed": true,
  "buildToolchain": {"emcc": "<actual version>", "dotnet": "<actual version>"}
}
```

Produce the digest using `artifact_identity` on the final export; keep the receipt
outside that export. The harness rejects a different commit, platform, artifact,
mock-build receipt or missing toolchain before launching the runtime. It retains
the receipt hash, commit and toolchain in the result. Successful runtime checks
then produce `real_runtime: passed`, while `real_build` explicitly cites the
separate build receipt. This is provenance validation, not a cryptographic
compiler attestation: a caller-supplied fabricated receipt is not trustworthy.
Use `scripts/ci/build_export_evidence.py` in the trusted build job to produce the
receipt automatically around the actual export command. It requires a clean
checkout at the full expected commit both before and after the command, a fresh
export path, successful tool-version queries and a successful build. A failed
build retains its log and a failed receipt. Put the evidence directory outside
the checkout and the export. For example (replace the paths and commit):

```bash
python scripts/ci/build_export_evidence.py \
  --platform web --source-root /work/checkout --expected-commit "$COMMIT" \
  --artifact /work/export/MyGame/index.html --output /work/build-proof \
  --tool emcc=/sdk/emscripten/emcc --tool dotnet=/sdk/dotnet \
  --builder-request /work/request.json
```

The request mode selects the production Web, Android or iOS builder from the
verified checkout. Supply the platform's normal staged protocol-v1 request with
the verified absolute engine root and an absolute output directory containing
the expected artifact. Use the appropriate toolchain and artifact for that
target (HTML entry, APK or app bundle). The wrapper records the builder's UTF-8
protocol stream in `builder-events.jsonl` and requires a final successful
result naming the expected artifact. Compiler diagnostics go to `build.log`.

The receipt and `build.log` are created in `/work/build-proof`. Publish that
folder as a separate artifact from the Web export. The wrapper trusts the CI
job's chosen build command and tool paths; it cannot distinguish a deliberately
substituted compiler or arbitrary file-generating command. Git cleanliness also
does not attest ignored files, external inputs or dependency downloads. Keep
those inputs versioned or separately pinned in the trusted build job. No
compiler or device qualification is inferred from unit-test fixtures.

**Clean checkout.** The only changes the wrapper accepts are the pinned vendor
patches (`scripts/vendor_patches.py apply`): a modified submodule passes only if
the checkout's own `vendor_patches.py` verifies its files byte for byte. Any
other modified, staged or untracked file fails, before and after the build. The
receipt lists the patched submodules under `vendorPatches`.

**Builder identity.** In request mode the receipt's `builder` names the builder
script and its SHA-256, the request's SHA-256 and the requested `target`
(platform, configuration, modules, script languages, app name); a builder that
changes during the build fails the receipt. Command mode records
`builder: {"mode": "command"}`. The runtime harness rejects a receipt whose
target names another platform, and with `--require-builder-request` it accepts
only a request-mode receipt. The runtime `result.json` then carries
`buildTarget` and `builder` next to `sourceCommit`, `buildToolchain` and the
artifact hash.

**Getting a staged request.** The editor and `funke build` delete their staged
content after every build. With `FUNKE_PLATFORM_STAGE_REQUEST=<new folder>` set,
a protocol-v1 builder copies the request and its content to that folder
(`request.json`, `content/`, `outputDir` set to `<folder>/output`), reports a
failed result (`the platform build was not run`) and builds nothing; `funke
build` therefore exits 1. Point `engineRoot` and `outputDir` at the clean
checkout and a fresh export folder, then run `build_export_evidence.py
--builder-request` on it. `web_smoke_lane.py --build-evidence` does this for the
Web lane. Windows/Linux/macOS desktop exports are not protocol-v1 platform
builds, so request mode and this runtime harness do not cover them; there is no
desktop equivalent yet.

In the exported-Web workflow, set `build_evidence_artifact` to that artifact's
name and `expected_commit` to the same full commit. Both are optional as a pair.
Before downloading proof, the workflow checks that the source run succeeded,
uses the expected commit and is a push/dispatch from this repository, not a fork
or PR run. The game and proof are downloaded from the same run. Without both
inputs, it remains an unbound diagnostic smoke.

**A clean checkout on a development machine.** `scripts/dev/CleanCheckout.ps1 -Path <new folder>` makes a
detached `git worktree` of `-Commit` (default `HEAD`), clones the submodules from the local checkout's own
submodules, applies and verifies the vendor patches, links the git-ignored prebuilt dependencies (`External/dawn`,
`External/SDL-build`, `vendor/cmake`, `vendor/dotnet11`, `vendor/emsdk`) and runs the receipt's source identity
check. Pass that folder as `-SourceRoot`; `-Remove` deletes it again (links first). Only committed work is in
such a checkout: the lanes, the fixture and `funke`, which stages the request, still come from the running
checkout, and the lane rebuilds `Funke-ScriptCore` from the clean checkout so its engine and managed layer match.
In CI all of them come from the same commit.

Inventory ordering uses case-sensitive POSIX-relative strings on every OS.
Recreate older Windows receipts with mixed-case filenames; the earlier
Windows-specific ordering could differ from a Linux runtime check.

A failed browser startup also saves `failure.png` when possible. Each invocation requires a new output directory, so a failed run cannot reuse a previous screenshot or result. Missing SDKs, devices or WebGPU support must remain explicitly unverified in release notes.

## Local production-builder run on 20 November 2026

The Android builder compiled the native engine and the SDL Java sources for a
staged Development project, packaged the managed payload and produced
`ReloadProbe.apk` (30,877,238 bytes, SHA-256
`7113790ea44f23e1cc049ef2118847161b504d607b8c7fc487d0812e99664393`).
Android Build Tools 36.0.0 verified its v2 and v3 signatures. The native SDL
build skips the optional SDL Android JAR because the APK builder compiles
those Java sources itself. ADB could not start its daemon on port 5037, so
installation, launch and rendered output remain unverified.

The Web builder compiled the native WebAssembly engine. Publishing the managed
host stopped at MSB4216 when MSBuild could not start or connect to the x64
`ComputeWasmBuildAssets` task host. No browser run was possible. The Windows
host did not provide the macOS/Xcode toolchain for an iOS run. The local
checkout also failed the Git source identity check for the ImGuizmo submodule,
so these diagnostic runs have no clean-commit receipt.

## Local real Web smoke on 8 December 2026 (QAL-018)

`scripts/dev/WebSmoke.ps1` (since 11 December a wrapper of [the Web smoke lane](#the-web-smoke-lane)) exported the versioned fixture `Tests/WebSmoke` three times with the real Web builder
(normal, with a throwing script, without a script runtime) and runs this harness on them in headless Chrome or Edge.
Two cases must pass (the normal game, and `async-loading`: scenes and a texture through the asynchronous APIs without threads) and six must fail: wrong pixel, missing marker, missing game assembly (HTTP 404), no WebGPU,
script exception, missing script runtime. Install playwright-core once with
`npm install --prefix bin-int\_agent\tools\playwright playwright-core`. The summary records artifact hash, browser
and the WebGPU adapter the engine reported. First run: Chrome 158, AMD hardware adapter, all seven cases as expected.

`--allow-error "<text>"` (Web, repeatable) lets a test provoke an error on purpose: matching error lines stay in `game.log` as `[expected-error]` and do not fail the run.

Web builds log engine errors with `console.error` and warnings with `console.warn`, with the level in the text
(`[error]`), so this harness and browser tools see them. Before, every Web log line went to `console.log`.

## Local Web lane runs on 11 December 2026 (QAL-018, QAL-023, PM-24)

Windows 11 x64, Chrome 158.0.8127.108 headless, .NET 11.0.100-rc.1.26425.128 with `wasm-tools` (Emscripten 6.0.3), CMake 4.4.0-rc3, Ninja 1.12.1, Python 3.13.7. Other agents were editing and building the same tree.

| Run | Adapter (browser / engine) | Cases | Result |
|---|---|---|---|
| `web_smoke_lane.py --adapter software` (the CI command without `--build-evidence`) | `google` / `swiftshader`, `isFallbackAdapter: true` / `vendor='google'` | all 11 | as expected: 4 pass, 7 fail as intended (`adapter-mismatch`: "Expected a hardware WebGPU adapter, the browser provided a software one") |
| `WebSmoke.ps1 -Adapter hardware` | `amd` / `rdna-3`, `isFallbackAdapter: false` / `vendor='amd'` | `pass`, `adapter-mismatch`, `async-loading`, `physics-off`, `physics-on` | as expected; `hardwareCompatibilityEvidence: true` |
| `--build-evidence` against a clean detached worktree at `9cad085a` with the vendor patches applied | software | `pass`, `bound-pass`, `foreign-artifact`, `wrong-commit`, `wrong-target`, `command-receipt` | 6/6 as expected |

The bound build: the production Web builder ran under `build_export_evidence.py --builder-request` in the worktree (`source_identity` accepted only the five verified vendor-patched submodules). Receipt: `passed: true`, commit `9cad085a5c28c85e87dc9470dabc24dced55d699`, export SHA-256 `60c397483bd8ae7248de17de60903530912bf5b297a63fd67561cd17f2cad117` (304 files), builder SHA-256 `4370ae37…`, target `web`/`Development`/`["Funke.2D"]`, toolchain `dotnet`, `emcc`, `cmake`, `ninja`, `python`. `bound-pass` reported `real_runtime: passed` with that commit and hash, labelled as a software-adapter run. The receipt presented for the `exception` export, for another commit, with a different target and as a command-mode receipt was each rejected before the browser started.

The first bound attempt failed in the browser with `interop layout version mismatch: native 67, managed 68`: `funke` had staged the working tree's newer `Funke-ScriptCore.dll` next to the commit's engine. The lane now builds ScriptCore from `--source-root` when that differs from the funke checkout; in CI both are the same checkout. The run showed that a mixed-version export does not pass.

The GitHub job itself (Linux, preinstalled Chrome, SwiftShader over Vulkan) had not run at that time; it [passed on 16 December](#ci-evidence-and-new-cases-on-22-december-2026).

Evidence: `bin-int/_agent/web-qal018/` (`sw-final2/`, `hw/`, `hw-physics2/`, `bound5/` with `build-proof/` and `staged/`).

## Local Android device run on 11 December 2026 (QAL-014)

`scripts/dev/AndroidSmoke.ps1` ran all four cases on a Google Pixel 9a (`tegu`, Tensor G4, Mali-G715 with Vulkan driver 226504704, Android 17 / API 37, build `CP3A.261005.005`, arm64-v8a). The APKs came from commit `9cad085a` with uncommitted changes in the working tree, built with NDK 27.2.12479018, build-tools 36.0.0, platform android-36 and JDK 21.0.8 (SDK and NDK bundled with Unity 6000.3.8f1). The Development APK is about 28 MB.

`pass` went through every step. The engine chose the Mali-G715 through Vulkan, rendered at 60 FPS in landscape 2424 x 1080, and reported the texture as 8x8 and the one-shot as playing. Touch turned the marker cyan. After Home and return, the same process logged its pause and focus callbacks and kept updating. Back ran `Application.Quit` and `OnApplicationQuit`. The relaunch read `run=2 save=ok` from PlayerPrefs and the save file, and Android recorded the quit process's exit as `EXIT_SELF`. `wrong-pixel`, `missing-marker` and `script-exception` (`Exception in OnUpdate(): System.InvalidOperationException`) failed as required. Without build provenance `real_runtime` remains `unverified`; `physical_device` is `passed`.

One unrelated defect showed up: the Development statistics overlay showed Working set and Private commit as 0.0 MB on Android, because the engine queried them only on Windows. It was fixed the same day: the overlay now shows Resident and Private memory on Android, Linux and macOS as well.

## Bound export runs on 11 December 2026 (QAL-023)

Source: a clean detached worktree of commit `9cad085a5c28c85e87dc9470dabc24dced55d699` with the five pinned vendor patches (the setup `CleanCheckout.ps1` now automates). Both production builders ran under `build_export_evidence.py --builder-request`. Each runtime check used `--build-evidence --expected-commit --require-builder-request`.

**Android**, `AndroidSmoke.ps1 -BuildEvidence -SourceRoot <worktree>` on the Pixel 9a above (Android 17, Mali-G715, arm64-v8a, not an emulator). Receipt: `passed: true`, target `android`/`Development`/`["Funke.2D"]`/`csharp, bolt`, toolchain NDK clang 18.0.3 (NDK 27.2.12479018), CMake 4.4.0-rc3, Ninja 1.10.2, javac 21.0.8, D8 8.10.9, apksigner 0.9, Python 3.13.7, inventory hash `cd158bbeaf8a5bd9367febed892eda3255047850d76d35ecb293c69c855ad3c1` (APK 27,363,324 bytes).

| Case | Result |
|---|---|
| `bound-pass` | passed every step (start, touch, Home/resume, Back → quit with `EXIT_SELF`, relaunch with `run=2 save=ok`); `real_build`, `real_runtime` and `physical_device` all `passed` |
| `foreign-artifact`, `wrong-commit`, `wrong-target`, `command-receipt`, `mock-receipt` | rejected before installation |
| `wrong-pixel`, `missing-marker`, `script-exception` | failed as required |
| `pass` (same APK, no receipt) | **failed once**: after `ANDROIDSMOKE quit run=1` the process stopped inside `AAudioStream_close` during shutdown, so `Finished main function` never came |

`bound-pass` was then repeated six more times with a watcher ready to dump native stacks (`debuggerd -b`) if a quit stalled. All six passed every step, so the stall did not recur and no stacks were captured. One further repeat died when the disk filled up and is not counted. The stall is recorded as a separate, intermittent defect (1 of 8 Back → quit sequences of this APK; none in the earlier runs that day). Evidence: `bin-int/_agent/q23/android-bound/`, `android-repeat/`, `android-repeat-2/`.

**Web**, same worktree, Chrome 158.0.8127.108. Receipt: export hash `63f9be53d772556dd87d81c917f3ec8441dd73b73f993d235d6a7316e48d3220`, toolchain .NET 11.0.100-rc.1, emcc 6.0.3, CMake 4.4.0-rc3, Ninja 1.12.1, Python 3.13.7. The lane stopped on a full disk while exporting its remaining variants, so the cases ran on the exports already built:

| Adapter | Cases | Result |
|---|---|---|
| software (SwiftShader) | `bound-pass`, `pass`, `wrong-pixel`, `missing-marker`, `no-webgpu`, `script-exception`, `no-script-runtime`, `adapter-mismatch` and the five wrong receipts | as expected; `bound-pass` `real_runtime: passed`, `hardwareCompatibilityEvidence: false`. The first `pass` attempt, made while the disk was full, failed on refused loopback connections; the rerun passed |
| hardware (AMD RDNA 3) | `bound-pass`, `pass`, `adapter-mismatch`, `foreign-artifact`, `mock-receipt` | as expected; `bound-pass` `hardwareCompatibilityEvidence: true` |

Once space was freed, the whole lane ran again from scratch in the same worktree. That run rebuilt the bound export (export hash `a626374006faeea39473c7a5d5a55b9bcf6b1297f5ada01bfa22d1c09b1691af`, commit `9cad085a`) and exported every variant. All 17 cases on SwiftShader behaved as expected: `pass`, `async-loading`, `physics-off`, `physics-on` and `bound-pass` passed, while `adapter-mismatch`, `wrong-pixel`, `missing-marker`, `broken-artifact` (HTTP 404 for the assembly), `no-webgpu`, `script-exception`, `no-script-runtime` and the five wrong receipts failed as intended.

Evidence: `bin-int/_agent/q23/web-software-2/` (`build-proof/`, `summary-runs-software.json`, `summary-runs-software-pass2.json`, `summary-runs-hardware.json`) and the full run in `bin-int/_agent/q23/web-software-3/` (`summary.json`, `build-proof/`, `runs/`).

The worktree's own .NET SDK path made Emscripten wipe the shared `emscripten-cache-6.0.3`, because the cache's sanity line names the compiler path. The main checkout's seeded marker then kept it from re-seeding. The cache folder is now per SDK location (`emscripten-cache-<version>-<hash>`), and the lane gives a foreign `--source-root` its own platform cache.

The CI job `web-export-smoke` on a GitHub runner was still open here; see the next section.

## CI evidence and new cases on 22 December 2026

- **Web job in CI (QAL-018):** `web-export-smoke` succeeded on a GitHub Linux runner in [CI run 49819175446](https://github.com/Ben-Scr/Funke/actions/runs/49819175446) (16 December, commit `83f282d3`), with a software adapter. It is no evidence for hardware GPUs.
- **Page reload (QAL-018):** `platform_export_smoke.py --reload` loads the page a second time after the first successful check, waits for the same markers and pixels, then leaves the page. Errors in any of these steps fail the run. The first image is kept as `before-reload.png`. The Web lane uses it for `pass` and `bound-pass`. It passed for both cases in headless Chrome on a GitHub Linux runner on 23 December 2026 ([run 51181340766](https://github.com/Ben-Scr/Funke/actions/runs/51181340766), commit `c76b9686`, software adapter), and all 17 cases of the lane ended as expected. The lane passed again on `2b7e72d4` ([run 51320165719](https://github.com/Ben-Scr/Funke/actions/runs/51320165719)). The hardware-adapter check stays a separate [release step](Building-and-Shipping.md).
- **Android physics variants (PM-24):** `android_smoke_lane.py` has the cases `physics-on` and `physics-off`, with the same probe script and expected log lines as the Web lane.

**Fresh Android emulators:** the system's "Viewing full screen" hint covers the first full-screen start, so a pixel check fails although the game runs. Turn it off once per emulator:

```powershell
adb shell settings put secure immersive_mode_confirmations confirmed
```
