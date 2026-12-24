---
name: game-test-budget
description: "Decide how much to test, and keep it small and deterministic: pick only the checks a change can break, prefer unit tests and asserted fixed-step runs over long playthroughs and screenshots, run logic tests without rendering or at the lowest graphics settings, keep each run short, and say what was left out. Use BEFORE starting any test run of a game or the engine, before rerunning a suite, when a project has piled up many scripted runs, and when tests take minutes, time out or give different results each time."
---

# Test budget

The goal is enough evidence for this change, not every test that exists. The person is waiting, and other sessions share the CPU and GPU.

## Budget

| Situation | Run | Aim for |
|---|---|---|
| Text, comments, docs | reference and format checks only | seconds |
| Small change, one feature | the 1 to 3 checks that cover it | about 1 minute |
| Larger change or several features | 5 to 10 checks, one or two per touched feature | 5 minutes or less |
| Shared code that most features use | those, plus one short smoke run per scene | 10 minutes or less |
| Release, or the person asks for everything | the full set | give the estimate first |

These are defaults. A request from the person or a project rule that requires a certain check wins. If the evidence needs more than the budget, say why and how long it takes, and ask before a run of more than about 10 minutes.

Estimate before you start: number of runs × (start and loading + scripted time) ÷ runs in parallel. Scripted time is the lower limit; on a busy PC a graphics-heavy run can take several times as long.

## Choose the checks

1. List what the change can break: the files changed, who calls them, which scenes use them.
2. Take the cheapest check that would fail if it broke (next section).
3. One check per risk. Two runs that would fail for the same reason are one too many.
4. Leave out what the change cannot reach, and name it in the report.

Never select "all files in the test folder" because it is easy to type.

## Cheapest check first

1. Compile and validate files.
2. Unit test of the logic, without window or graphics.
3. Fixed-step run with assertions on state (position, count, temperature, active scene).
4. The same run with a screenshot baseline that a tool compares.
5. Screenshots a person or agent has to look at: only for new or changed looks, a few per change.
6. Real-time runs: only for speed measurements, one at a time, on a quiet PC.

Go down the list only when the step above cannot show the fault.

## Make it deterministic

- Fixed step, fixed random seeds, fixed start state, own save profile. Freeze time of day, weather and wind unless they are what is tested.
- Set up the situation directly with a command (load the scene, place the object, set the fuel) and test only the part in question with real input. Do not play 40 seconds to reach it.
- Wait for a condition with a limit in game frames, not for a guessed number of seconds.
- Decide pass or fail with a number and a tolerance. A run that only ends with exit code 0 proves that it did not crash, nothing more.
- Speed up slow processes (burning, filling, growth) with a test setting where the outcome stays the same; keep one run at normal speed when the duration itself matters.
- Click UI by element name or through a command where possible. Fixed coordinates miss their button after the next layout change, and the test still passes when nothing asserts the result.
- Quit as soon as the last check is done.

## Draw only what the check looks at

The person works on the same PC. Before each run ask: does anyone or anything look at the picture?

| What the run proves | How it runs |
|---|---|
| Rules, AI, economy, physics, saves, balance: the result is a log or a number | **No rendering.** Unit test or headless run (Funke: `funke run --headless`); otherwise simulate with the camera and the UI switched off |
| Logic that needs the scene drawn or real clicks in the UI | Lowest graphics settings, smallest window that still works, capped frame rate |
| Looks, effects, layout, graphics settings | The quality under test, only for this run, and as short as possible |
| Speed | The settings the players use, one run at a time |

- Never leave a logic run at the game's default quality, and never uncap the frame rate while a scene is being drawn: that takes the whole graphics card.
- Without drawing, an uncapped fixed-step run is welcome: it finishes many times faster than real time.
- Switch settings for the run only (`RenderSettings`, a test command). Do not save them to the player's settings.
- Start such runs with low process priority, at most two at once.
- Check once that the simulated run gives the same kind of results as a drawn one: animation, hit shapes and triggers can depend on visibility.

## Running

- Build once, then run the checks without building again.
- At most two or three graphics runs at once, fewer when the PC is busy. More in parallel makes every run slower and causes false timeouts.
- Run anything over about a minute in the background and report the first failure when it shows up.
- Do not start a long run while the code is still changing: the result is void after the next edit.

## When a check fails

1. Rerun only that check, alone. A timeout on a busy PC is not yet a fault; read how far it got.
2. If the result changes without a code change, the check is unreliable. Find the cause (time, random numbers, order, load). Do not repeat it until it passes.
3. After the fix, run the failed check and those that share the changed code, not everything.

A crash or failure that did not come back is reported as seen once and unexplained, never as fixed.

## Keep the set small

- Extend an existing check before adding a new one.
- Runs written to look at something once belong in a scratch folder; delete your own when done.
- Mark each check as quick or full, so that the quick set is the default.
- Suggest merging or removing overlapping old checks to the person. Do not delete checks you did not write.

## In Funke

- Engine: `scripts\dev\Test.ps1 -Suite Engine -Filter "*Prefab*"` instead of all suites.
- Game logic with pass or fail: `funke test Tests\<name>.test.json --json` with a small `size` such as `640x360`, `fixedStep`, `waitUntil` and `assert` steps, and `baseline` for looks.
- A quick look at one moment: `funke run` or `scripts\dev\Run.ps1 -App Runtime` with `--fixed-step 60` (`-FixedStep 60`), an input script that ends with `quit`, and one or two screenshots.
- Logic runs without rendering: `funke-cli-testing` → *Simulate without rendering*.
- Files: `funke validate --project <root>`.
- Syntax and options: `funke-cli-testing`.

## Report

State what ran and passed, what failed, what was left out and why, and how long it took. A smaller selection is fine; hiding it is not.

## Related skills

`game-testing` (which kinds of tests exist and what they prove), `funke-cli-testing`, `game-performance` (measuring speed).
