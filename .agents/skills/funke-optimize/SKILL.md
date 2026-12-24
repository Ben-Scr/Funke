---
name: funke-optimize
description: "Workflow for making the Funke engine, editor, launcher, CLI, packages or a Funke game faster: measure first, fix only real bottlenecks (never 1% gains), keep a change only when the same measurement proves it, and end with a before/after table. Use for every request to optimize, speed up, profile, reduce frame time, load time, stutter, memory or build time, or to find out why something is slow."
---

# Optimize performance

Find what really costs time, fix that, prove it with the same measurement before and after, and report the numbers. A pass that finds no real bottleneck and changes nothing is a valid result. A pile of tiny gains is not.

## 1. Pin down the target

- Write one line: which scenario, which measure, which device, which goal. Example: "Beach level, frame time, Pixel 9a, below 16.67 ms".
- The scenario is what the person feels: a level at full load, opening a project, pressing Stop, the first launch. A micro benchmark is only a tool on the way.
- For an open request ("make it faster"), measure several scenarios briefly (start, load, busiest frame, spawning, idle) and rank them in one list. Do not start with the code that looks slow.
- If the goal is already met, say so with the number and ask what should get faster. On a PC at 2 ms per frame, a phone or the load time is usually the better target.

## 2. Measure the baseline before touching code

1. Use Release builds. Debug numbers do not count.
2. Freeze the old build: copy its binaries to `bin-int\_agent\<name>\base`. Other sessions rebuild the shared folders, and once you have edited, the old numbers cannot be recovered. Alternative: a temporary switch that selects old or new code in one build.
3. Record at least 3 runs of the scenario and keep the raw output. The differences between them are your noise.
4. Check that the run measured the right thing: no frame cap, the expected graphics backend, all packages loaded, no script reload refused, no errors in the log.
5. Break the time down with a profiler until you can name the function, pass or wait that costs it.

Tools, commands and traps: [references/measuring.md](references/measuring.md).

## 3. Decide what is worth fixing

A cost is a bottleneck when it is **large in the target scenario and noticeable**:

| Measure | Worth fixing from about |
|---|---|
| Frame time | 10 % of the frame and 0.5 ms on the target device |
| Stutter | one frame over the budget or more than twice the median |
| Load, start, build, tool command | 10 % of the wait and 100 ms |
| Memory, download size | 10 % of the total, or growth without an end |
| Scaling | cost that grows faster than the number of objects, at sizes the project really reaches |

These are defaults; a goal from the person wins.

- **Work out the most you can gain first.** Something that takes 3 % of the frame can never give more than 3 %, even if it becomes free. If the best case is below 5 % of the whole, leave it.
- "100 times faster" in a function that takes 0.1 % of the frame is worth nothing. Always relate a cost to the whole scenario.
- Go strictly from the largest cost down. After each fix, profile again: the order changes.
- Many small costs with one shared cause (the same lookup everywhere, an allocation per object) count as one. Look at inclusive time and callers before calling a profile flat.
- Do not polish neighbouring code while you are there. Small finds go into the report as a list, not into the diff.

## 4. Find the cause, then pick the strongest fix

Ask in this order; the first ones give the large wins:

1. **Is the work needed at all?** Hidden views still rendering, a pass whose result nobody sees, everything drawn twice.
2. **Is it repeated without need?** The same file, type or layout looked up every frame or for every object; a cache smaller than the number of things in use, so it throws everything out every frame.
3. **Is it done for too many things?** Culling, dirty flags, lists that hold only what has work.
4. **Is the algorithm or lookup wrong?** A walk over all objects per object, a list search instead of a map.
5. **Can it be batched** into fewer calls, copies, draw calls or uploads?
6. **Can it move?** In parallel, in the background, spread over frames, prepared ahead.
7. **Is it configured badly?** Built without optimization, a debug layer active, a driver or compiler path that handles this form badly.
8. Only then micro-optimize the inner loop.

What this looked like in Funke: the editor went from 21–25 ms to 1.2 ms because the game camera was rendered a second time behind the interface and render targets were recreated every frame (1, 2). A level start went from 217 to 84 ms because every script field searched all types again (2). 20,000 C++ scripts went from 5.8 to 1.8 ms once the editor compiled them with optimization, together with a cheaper scheduler (7).

If the largest cost is a wait (display sync, GPU, disk, lock), making the computing part faster changes nothing. Find out what it waits for.

## 5. Change one thing, measure it, keep or drop it

- One fix, one measurement. Several at once hide a change that made things worse.
- Compare old and new alternately: old, new, new, old. Other programs always run on this PC and the machine drifts.
- **Keep a fix only if** the target scenario improved by at least 5 % (or the stutter or growth is gone), the gain is clearly larger than the noise, and no other scenario got worse. Otherwise take it out again, even if the idea was good, and note its numbers.
- Take your own edits back by hand or from a copy made beforehand. Never use `git checkout` or `git restore`: other sessions have uncommitted work in the same files.
- When the numbers are unclear, measure more or measure something steadier (work counts, CPU cycles). Do not pick the friendliest run.

`.claude/skills/funke-optimize/scripts/ab_compare.py` reads frame traces or plain numbers of both sides and prints the table with a verdict per row (`references/measuring.md`).

## 6. Same result, only faster

- The output must stay the same: compare screenshots pixel by pixel, values bit by bit, or run the tests that cover the code. Compare old with old as well, so that you know what differs by itself.
- **Ask before trading anything away**: image quality, shadow distance, simulation accuracy, features, API compatibility, clearly more memory or disk space, a new dependency. Never count a lowered setting as an optimization.
- Every cache needs a rule for when an entry becomes invalid and an upper limit. Stale data is a worse bug than slow code.
- Parallel code needs clear ownership. Repeat its test several times; one pass proves little.
- Write the condition that keeps the fast path correct as a short comment at the code ("any new flag must call X"), because the next change will break it.
- If possible, guard the gain with a test that counts work (draws, rebuilds, allocations, visited objects). Tests with time limits fail at random on a busy PC.

## 7. Know when to stop

Stop when the goal is reached, when nothing above the limits in section 3 is left, or when what remains is a quality setting, the driver or a wait for the display. Then name the largest remaining cost and why you left it. Do not continue into 1 % territory to have more to show.

Keep the effort in proportion: short runs (about 10 s each), only the tests the change can break (`game-test-budget`), one timing run at a time and never while something you started is building.

## 8. Clean up

- Remove temporary switches, counters, test commands and logging from the code.
- Delete project copies and frozen builds you made; keep small scripts and raw results in `bin-int\_agent\<name>`.
- User-visible gain: a fragment in `changes/Performance/` with scenario, before, after and hardware.
- Update docs or skills that describe the changed behaviour.

## 9. Final answer

The before and after values are part of the answer, not a file it points to. Use this shape and leave out lines that do not apply:

```markdown
**<Scenario> went from <before> to <after> (−X %).**

| Scenario | Before | After | Change |
|---|---:|---:|---:|
| Beach level, frame time (median) | 4.0 ms | 3.4 ms | −15 % |
| Beach level, slowest 1 % | 6.1 ms | 5.0 ms | −18 % |

Measured on: <CPU, GPU or device>, <resolution, settings>, Release, <n> runs per side, alternating. Noise: ±<x> %.

**What was slow**
- <cause> → <fix> (<its own before → after>)

**Tried and dropped:** <idea>: <numbers or reason>
**Side effects:** <memory, disk, behaviour, or none found and how that was checked>
**Checked:** <image or value comparison, tests that ran>
**Still open:** <what was not measured; largest remaining cost and why it stays>
```

Rules for the numbers:

- First the scenario the person cares about, then single functions, marked as such.
- Always both absolute values. A percentage or "3 times faster" alone says nothing. Change = (after − before) ÷ before.
- Do not add up gains of single fixes; measure all of them together at the end and report that.
- Show scenarios that stayed the same or got slower too.
- Only measured values. If the before value is missing, or a device was not tested, write "not measured". Never estimate, and never carry a PC result over to a phone.
- If nothing was worth fixing, give the ranked list of costs with values and say that no code was changed.

## Related skills

`funke-add-profiler` (scopes, Tracy, profiler panel), `game-performance` (budgets, levers and stress tests for games), `funke-native-performance` (moving hot game code to C++), `funke-script-queries-and-jobs`, `funke-rendering`, `game-test-budget`, `funke-build-engine`.
