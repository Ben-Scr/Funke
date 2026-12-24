---
name: funke-cli-testing
description: "Run and test a Funke game from the command line: funke run and its runtime flags, input scripts with keys, mouse, touch, text and gamepad, game-time screenshots, isolated save profiles, simulation runs without rendering, and funke test suites with waitUntil and assert steps and screenshot baselines. Use to verify gameplay without a person at the keyboard, to reproduce a bug deterministically, or to write an automated core-loop test."
---

# Running and testing from the command line

How much to run: `game-test-budget`. Pick the few checks that match the change; a full set is for releases.

Three levels, from quick to rigorous:

| Tool | Use |
|---|---|
| `funke editor …` | fastest loop in an editor that is already open (`funke-cli-editor-bridge`) |
| `funke run` | compiles the scripts and plays the game in the runtime with scripted input and screenshots |
| `funke test` | an isolated run with assertions and an evidence folder; the result is pass or fail |

## `funke run`

```powershell
funke run --project <root> --scene Level2 --input-script Tests\Input\win.json --fixed-step 60 --screenshot-at 2s,6s --prefs-profile qa
```

| Option | Effect |
|---|---|
| `--scene <name>` | start in that scene |
| `--seconds <s>` | quit after that many seconds |
| `--no-compile` | skip the script compile |
| `--prefs-profile <name>` | isolated PlayerPrefs and SaveData for this run |
| `--input-script <file>` | scripted input (below) |
| `--screenshot-at 2s,5.5s,300f` | screenshots at game times (`s`, `ms`, `f` = frame) |
| `--screenshot-dir <dir>` | where they go (default `%LOCALAPPDATA%\Funke\Screenshots`) |
| `--fixed-step 60` | fixed frame time, for reproducible runs |
| `--quit-at <time>` | end the run at a game time |
| `--exec "cmd; cmd"` | console and `[DevCommand]` lines on the first game frame |
| `--headless` | no window and no GPU work; the game logic runs as usual (next section) |

When these flags are passed directly to `Funke-Runtime.exe` or a built game, they take the `--flag=value` form; a space-separated value is silently ignored there.

Any of these flags marks the run as automated: the engine mutes audio (`Application.IsAutomatedRun`) and the window must not take focus. Always give test runs their own `--prefs-profile`, so the player's real saves stay untouched, and delete the profile folder afterwards when the test wrote saves.

## Simulate without rendering

A run whose result is a log or a number must not load the person's graphics card. Add `--headless`:

```powershell
funke run --project <root> --headless --input-script Tests\Input\win.json --fixed-step 60 --prefs-profile qa
```

- No window opens and the GPU stays idle. Scripts, physics, animation, input scripts, UI layout and clicks, cameras, texture sizes, dev commands, logs and exit codes work as in a drawn run.
- With a fixed step (`--fixed-step` or `"fixedStep"` in the script) frames run as fast as the CPU allows, whatever VSync and `TargetFrameRate` say. The game needs no code for it. `Time.ElapsedTime` and `Time.RealtimeSinceStartup` follow the frames there; `Stopwatch`, `DateTime` and `Task.Delay` stay on the wall clock, so game logic built on them behaves differently.
- The screen has the project's build size, so scripted clicks land where they do in a window of that size.
- Nothing is drawn: screenshot steps are skipped with a warning that names the file, pixels read back from camera textures or compute shaders are empty, draw statistics are 0. Check looks, and logic that depends on such pixels, in a drawn run.
- Also `Funke-Runtime.exe --headless`, a built desktop game and `Run.ps1 -App Runtime -Headless` (engine repository).

### Without the switch

`funke test` and Play mode in the editor always draw, and engines before 2026-12-24 don't know `--headless`. There, turn drawing off from the game with a test command, on the first step of the input script:

```csharp
using Funke;

public static class SimulationCommands
{
    [DevCommand("sim.on", Description = "Simulates without drawing, as fast as the CPU allows")]
    public static void Simulate()
    {
        Application.VsyncEnabled = false;
        Application.TargetFrameRate = 0f;                                              // only because nothing is drawn
        RenderSettings.ShadowQuality = ShadowQualityLevel.Off;
        RenderSettings.ParticleQuality = ParticleQualityLevel.Off;
        RenderSettings.PostProcessingEnabled = false;
        Camera3D.Main?.RenderToTexture(16, 16, CameraTextureUpdate.OnDemand);          // a picture nobody asks for
    }
}
```

- Disable the entity that owns the UI as well. Repeat the camera and UI part after every scene load: a new scene brings a new camera.
- Use `"fixedStep": 60` in the input script. Each frame still advances 1/60 s, so the logic is the same and only the waiting disappears. Measured on a 5v5 bot shooter: 1 ms instead of 10.5 ms a frame, a whole match in 12 s.
- Pass a tiny window (`Run.ps1 … -ExtraArgs "--resolution","320x180"`) and end the run from the game with `Application.Quit()` once the result is logged.
- An `Animator` or `SkinnedMeshRenderer` whose Culling Mode is not **Always Animate** stops writing its pose, so hit shapes on bones freeze. Leave the mode at its default or compare one drawn run.
- Needs the scene drawn after all? Lowest settings: `RenderSettings.RenderScale = 0.5f`, shadows, ambient occlusion, reflections, fog, soft shadows and post-processing off, `TextureQuality` lowest, `AntiAliasing` off, and keep a frame limit.
- Set these values directly, not through the game's settings menu code, which would save them to the profile.
- A 2D game does the same with `Camera2D.Main?.RenderToTexture(…)`.

## Input scripts

```json
{
  "fixedStep": 60,
  "steps": [
    { "at": "0.5s", "key": "D", "action": "down" },
    { "at": "2.0s", "key": "D", "action": "up" },
    { "at": "2.1s", "key": "Space" },
    { "at": "3s",   "mouse": [0.5, 0.8], "button": "left" },
    { "at": "4s",   "touch": [0.2, 0.8], "finger": 0, "action": "down" },
    { "at": "4.5s", "touch": [0.3, 0.8], "finger": 0, "action": "move" },
    { "at": "5s",   "touch": [0.3, 0.8], "finger": 0, "action": "up" },
    { "frame": 330, "command": "level.goto 5" },
    { "at": "8s",   "screenshot": "level5-start.png" },
    { "at": "8s",   "log": "Level 5 loaded" },
    { "at": "9s",   "quit": true }
  ]
}
```

Each step has a time (`"at"` in seconds or as `"2.5s"`, `"500ms"`, `"120f"`, or `"frame"`) and exactly one action:

| Step | Fields |
|---|---|
| `key` | key name (`A` to `Z`, `0` to `9`, `Space`, `Enter`, `Esc`, `Tab`, arrows, `LeftShift`, `Ctrl`, `Alt`, `F1`…); `action`: `press` (default), `down`, `up` |
| `mouse` | `[x, y]` from 0 to 1, origin top left; with `button` it clicks, without it only moves |
| `touch` | `[x, y]`, `finger`, `action`: `tap`, `down`, `move`, `up` |
| `scroll` | `[x, y]` wheel amounts, optional `mouse` position |
| `text` | UTF-8 text typed into the focused input field |
| `gamepad` | `{ "device": "name", "action": "connect" \| "disconnect" }`, or `"button": "A", "action": "down" \| "up" \| "press"`, or `"axis": "LeftX", "value": 0.75` |
| `command` | a console line, including `[DevCommand]`s |
| `screenshot` | optional file name |
| `log` | a marker line in the log |
| `quit` | ends the run |

- Scripted input goes through the real input path: `Input.GetKey`, input events, UI buttons and the console all see it.
- A broken step is skipped with a log message naming it; the run continues. Read the log.
- A `down` without an `up` stays held until cleanup.
- Focus a real `InputField` (click it) before a `text` step.

## `funke test`

```powershell
funke test Tests\core-loop.test.json --json --output <evidence-dir> [--update-baselines]
```

It starts its **own** editor in the background, prepares packages, compiles scripts, plays a scene at a fixed step, runs the steps and checks state. It never attaches to an editor the user has open.

```json
{
  "formatVersion": 1,
  "project": "..",
  "scene": "Main",
  "size": "640x360",
  "fixedStep": 60,
  "timeoutSeconds": 120,
  "strictScriptErrors": true,
  "steps": [
    { "type": "waitUntil", "frames": 60, "timeoutSeconds": 10,
      "condition": { "kind": "exists", "entity": { "name": "Player" }, "expected": true } },
    { "type": "input", "script": { "steps": [
      { "frame": 0, "key": "D", "action": "down" },
      { "frame": 30, "key": "D", "action": "up" }
    ] } },
    { "type": "assert", "condition": { "kind": "property", "entity": { "name": "Player" },
      "component": "Transform2D", "property": "Position", "compare": "near", "expected": [1, 0], "tolerance": 0.2 } },
    { "type": "assert", "condition": { "kind": "property", "entity": { "name": "Player" },
      "component": "script:type:PlayerController", "property": "Score", "expected": 1 } },
    { "type": "assert", "condition": { "kind": "scriptErrors", "expected": true } },
    { "type": "screenshot" }
  ]
}
```

- `project` is relative to the suite file. `fixedStep` is frames per game second.
- Step types: `input`, `assert`, `waitUntil`, `screenshot`.
- `waitUntil` needs exactly one game budget (`frames` or `seconds`) **and** a positive `timeoutSeconds`.
- Conditions: `exists` (entity), `component` (presence), `property` (an inspected field), `scene` (active scene name), `scriptErrors` (true when no new script exception was reported).
- Entities are selected by exact `name` or persistent `id`. Duplicate names fail, so give test targets unique names.
- A C# script's field is component `script:type:<Full.Class.Name>` and property = the field name. The field must be visible to the inspector (public or `[ShowInEditor]`).
- `compare`: `eq` (default), `ne`, `gt`, `ge`, `lt`, `le`, `near` with `tolerance`. JSON types must match the property's type.
- Wait for an entity to exist before asserting on its properties.
- Unknown fields fail at once. Limits: 256 steps, total timeout up to 3600 seconds.
- Exit code 0 means every step and the cleanup passed, 1 failed, 2 usage error. With `--json`, one report goes to stdout.
- Real mouse, keyboard, touch and gamepad input is ignored during a suite, and in `funke run` until an input script with input steps has finished.
- `editor_shutdown_failed` means every step passed but the editor crashed while closing or needed more than 30 seconds; `editorShutdownSeconds` holds the time.
- The evidence folder holds `report.json`, `editor.log`, `logs.json`, screenshots and a failure screenshot.
- Strict script-error checking is on by default: a new script exception or a failed compile fails the run.

### Screenshot baselines

Let the suite judge looks instead of opening every image:

```json
{ "type": "screenshot", "baseline": "Baselines/hud.png",
  "tolerance": { "channel": 8, "pixels": 0.001 },
  "ignore": [ { "x": 560, "y": 0, "width": 80, "height": 20 } ] }
```

- `baseline` is relative to the suite file. A missing baseline is written and reported as `baseline_created`; the step passes. Open that first image and confirm it is right before you commit it.
- `--update-baselines` rewrites existing baselines (`baseline_updated`). Use it only for a deliberate visual change, and look at the new images.
- Otherwise the step fails with `screenshot_mismatch` when more than `pixels` (fraction, default 0.001 = 0.1 %) of the pixels differ by more than `channel` (0–255, default 8) in any RGBA channel, and with `screenshot_size_mismatch` when the size differs from the suite `size`. `step-<n>-diff.png` in the evidence folder shows differing pixels in magenta, ignored areas in blue; open it.
- The step's `comparison` in `report.json` (and `--json`) holds `status`, `differingPixels`, `differingPercent`, `maxChannelDelta`, `diff`; the top level counts them in `screenshotComparisons`.
- `ignore` rectangles (screenshot pixels, origin top left) leave out clocks, FPS counters and other changing text.
- Shots are reproducible because the suite plays at `fixedStep`: prefer frame budgets (`frames`, input `frame` times) before a shot, and keep particles, random seeds and time-of-day out of the shot or seed them.
- Baselines can differ between GPUs and drivers. Create them on the machine that checks them.

## What makes a test worth having

1. Drive the game with **real input**. A `[DevCommand]` that grants the outcome proves nothing about the path to it. Use commands for setup (`level.load 3`) and for state dumps.
2. Assert on observable state: positions, counters, active scene, text shown.
3. Include a path that should fail (lose, wrong key) and assert that it does.
4. Use `fixedStep` so timing is reproducible, and frame-based step times.
5. Open the screenshots and look at them once, then give the important ones a `baseline` so later runs catch visual regressions. A screenshot proves layout and art at one moment, not motion and not performance.
6. Keep expectations loose enough for physics (`near` with a tolerance), tight enough to catch a regression.

## Reading results

- Log: `%LOCALAPPDATA%\Funke\Logs\Funke-Runtime.log` (runtime) or the suite's `editor.log`. Format: `[time] [logger] [level] message`.
- Crash dumps: `%LOCALAPPDATA%\Funke\CrashDumps\`.
- Report what ran, what passed, what failed, and what was not covered (feel, audio, device performance).

In the engine repository, `scripts\dev\Run.ps1 -App Runtime -Project <root> -InputScript … -ScreenshotAt 2s,5s` wraps `funke run`, keeps the window in the background and summarizes warnings, errors and crash dumps.

Reference: `Github-Docs/Documentation/Editor/Testing.md`, the fixture `Tests/Agent/core-loop.test.json`, `funke-make-a-game` → `references/testing.md`.
