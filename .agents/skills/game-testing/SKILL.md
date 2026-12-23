---
name: game-testing
description: "Verify a game by running it: test matrix, unit and integration tests, scripted gameplay runs with real input, runtime state inspection, screenshots and logs. Use after implementing or changing gameplay, before claiming something works, and when reproducing a bug."
---

# Game testing

Compilation is not gameplay verification, and a test that did not run is not reported as run.

Load `game-test-budget` first: it decides how many checks a change needs and how to keep them short and deterministic.

## Method

1. Find the project's build, launch, test and screenshot commands. Take a reproducible baseline and note the environment.
2. Build a test matrix from risk: core loop, input, collisions, UI, save and load, scene transitions, failure states, supported platforms.
3. Unit tests for deterministic logic, integration tests for systems, scripted runtime scenarios for gameplay. Use fixed seeds and replayable input.
4. Also test: varying frame rates, boundary values, repeated actions, long sessions, interruption and recovery. Generated worlds: negative coordinates, chunk borders, persistence. Multiplayer: disconnects and latency.
5. Keep logs, screenshots and exact reproduction steps. After a fix, rerun the affected tests and a smoke test.

## Scripted playtests

1. Define deterministic scenarios and input traces.
2. Drive the game through its real input path. A debug command that grants the outcome directly proves nothing about the path to it.
3. Assert on observable outcomes, with timeouts.
4. On failure keep the captures and the seed so the run can be replayed.

Run a path that should succeed and one that should fail. A test that cannot fail is not a test. List what the scenarios do not cover.

## Runtime inspection

1. Use the engine's debug interfaces to read scene state, camera, frame timing and logs at reproducible checkpoints.
2. Record build id, seed and the capture commands, and confirm the evidence belongs to the current build.
3. Keep secrets out of captures.
4. Separate what was observed from what is suspected.

## What proves what

| Evidence | Proves | Does not prove |
|---|---|---|
| Build succeeds | code compiles | anything at runtime |
| Validation passes | files load | behaviour |
| Scripted run with assertions | the loop works on that path | feel, fun, other paths |
| Screenshot | layout, art, overlap at one moment | motion, timing, performance |
| Log without errors | no reported error | absence of silent defects |

## In Funke

- **Files:** `funke validate --project <root>` loads every scene, prefab and asset through the engine.
- **Core loop:** `funke test Tests/core-loop.test.json --json --output <evidence-dir>` runs fixed-step input, assert and `waitUntil` steps in a muted background editor with an isolated save profile, and exits non-zero on a failed assertion, a compile error or a new script exception. Schema: `Github-Docs/Documentation/Editor/Testing.md`.
- **Ad-hoc runs:** `funke run` with `--input-script=<file>`, `--screenshot-at=2s,5.5s,300f`, `--fixed-step=60`, `--quit-at=…`, `--exec="cmd; cmd"`, `--prefs-profile=<name>`. Flags take the `--flag=value` form. In the engine repo `scripts\dev\Run.ps1 -App Runtime -Project <root> -ScreenshotAt 2s,5s -InputScript …` wraps this and reports log warnings and crash dumps.
- **Test hooks:** `[DevCommand]` static methods (`level.load`, `game.state`, …) reachable from the console, `--exec`, input scripts and `funke editor exec`. Add them while writing the feature.
- **Live editor:** `funke editor status | scenes | entities | inspect | play | tap | key | screenshot | logs --level warning | stop` drives an editor you started, offscreen and without taking focus (`Editor/Editor-Bridge.md`).
- **Screenshots** are taken at game time and then opened and looked at. **Logs:** `%LOCALAPPDATA%\Funke\Logs\<exe>.log`.
- Automated runs are muted and never take focus. Full reference: `funke-make-a-game` → `references/testing.md`.
- Engine code (not game code) is tested with `scripts\dev\Test.ps1`; see `funke-build-engine`.

## Done when

The report lists build status, tests passed, failed and skipped, the runtime evidence with paths, reproduction steps for open defects, and what was not verified.

## Related skills

`game-visual-critique`, `game-fun-evaluation`, `game-performance`, `game-production` (gates, defect log), `game-polish`, `game-persistence`.
