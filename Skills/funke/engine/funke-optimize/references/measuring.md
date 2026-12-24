# Measuring in Funke

## Pick the tool

| Question | Tool |
|---|---|
| Where does a frame go, CPU and GPU, old against new? | `FUNKE_FRAME_TRACE` + `scripts/ab_compare.py` |
| Which function costs the CPU time? | `scripts/sampler.cpp` (no admin rights needed) |
| Which GPU pass costs time in a running game? | dev console: `gpu.passes start`, then `gpu.passes stop` |
| What does one engine scope cost over time? | `FUNKE_PROFILE_SCOPE`, Profiler panel, Tracy (`funke-add-profiler`) |
| Who allocates native memory? | `FUNKE_HEAP_TRACE=<new folder>` (Windows, not Dist; ignore the frame times of that run) |
| Who holds memory? | dev console: `memory.report` |
| Isolated engine probes (transforms, layout, jobs, physics) | `scripts/benchmarks/performance/Run.py` |
| Engine load scenes (sprites, lit meshes, skinned characters) | `scripts/benchmarks/performance/RunLoadScenes.py` |
| Editor frame time | `funke editor exec "uied vsync off"`, then read `uied fps` about 10 times |
| C# on a phone | `scripts\dev\MonoBench.ps1` |

Details of the traces and probes: `scripts/benchmarks/performance/README.md`.

## Frame trace

Set these before starting Runtime or Editor (Debug or Release; Dist has no profiler):

- `FUNKE_FRAME_TRACE`: path of a CSV that does not exist yet
- `FUNKE_FRAME_TRACE_FRAMES`: 1 to 3600, default 600
- `FUNKE_LOG_FILE`: own log for this run

The trace does not end the application. Add `--quit-at=…f` and a time limit for the process. Typical player call:

```
Funke-Runtime.exe --project=<copy> --scene=<Name> --background --mute --fixed-step=60 --prefs-profile=bench --input-script=<in.json> --quit-at=450f
```

`interval_ms` is the full frame, `work_ms` the frame without the pause before the next one. `work_ms` still contains waiting for the display or the GPU: that is `GPU.SurfaceAcquire`. Scopes are inclusive and nested, so do not add them up. Not every column is milliseconds (`GPU.QueueSubmits`, `GPU.TextureUploadBytes`, counts).

**Lift the frame cap first.** Without this, every build measures 6.94 ms (144 per second), the display's rate, or on a busy PC some jitter around it. Put a test-only command into the project copy and call it from the input script at frame 20:

```csharp
using Funke;

public static class BenchCommands
{
    [DevCommand("bench.uncap", Description = "No vsync and no frame limit")]
    public static void Uncap()
    {
        Application.VsyncEnabled = false;
        Application.TargetFrameRate = 0;
    }
}
```

## Compare

The scripts are in `.claude/skills/funke-optimize/scripts/` (source: `Skills/funke/engine/funke-optimize/scripts/`).

```
python ab_compare.py --base old1.csv old2.csv old3.csv --new new1.csv new2.csv new3.csv
python ab_compare.py --base-values 217,221,214 --new-values 84,86,83 --label "Level start" --unit ms
```

It prints a Markdown table for the final answer. Verdicts: `faster` / `slower` (above the limit and the runs do not overlap), `too small` (below `--min-gain`, default 5 %), `within noise` (runs of both sides overlap), `too few runs` (fewer than 3 per side). It drops the first 120 frames (`--warmup`), and warns when a side mostly waits (capped, or limited by the GPU) or when a pass no longer runs at all.

Measure the same build against itself once to see the noise. In a test on this PC, three runs against three runs of one identical build differed by 17 % in the median frame time.

## Sampling profiler

Build in a Visual Studio x64 prompt (or after `vcvars64.bat`), output outside the repository's sources:

```
cl /O2 /EHsc /std:c++20 /Fo<out>\ /Fe<out>\sampler.exe sampler.cpp
sampler.exe <pid> <seconds> <out.txt> [--wall]
```

- `<out.txt>` lists threads, then functions by own time (exclusive) and by time including callees (inclusive), for all threads and for the busiest one. `<out.txt>.stacks` has one stack per line, innermost function first.
- Sample 10 s or more. It takes about 100 samples per second.
- By default only threads that computed are sampled. `--wall` also samples the first thread while it waits; use it for stalls and loading.
- Names inside Dawn and other optimized libraries can be wrong, because the linker merges identical functions. Trust names of our own code more.
- C# methods appear as unknown addresses. Time C# with scopes, `System.Diagnostics.Stopwatch` or per-system counters.
- Symbols fit only the build the program was started from.

## A busy PC

Other games, builds and agent sessions always run here. Frame times swing by ±40 %, single frames reach 30 to 90 ms without any cause in our code.

- Prefer numbers the load does not change: draw calls, passes, uploads, allocated bytes, objects visited, CPU cycles of the thread (`QueryThreadCycleTime`).
- Alternate old and new and change the order every pair. Use the best of several runs for micro benchmarks and the median for frames.
- Screenshots and one FPS reading prove nothing about speed.
- One graphics run at a time. Never build at the same time.
- Do not close the person's programs to get quieter numbers.

## Traps that have faked results

| Trap | Check |
|---|---|
| Frame cap: both sides show the same time | uncap; `GPU.SurfaceAcquire` must be small; the log must not say `Unknown command 'bench.uncap'` |
| Another session rebuilt the player or ScriptCore: "C# reload refused", so no scripts ran | frozen build per side, one project copy per build, scripts built for both copies; read the log |
| Package skipped after an engine build ("Rebuild the package against this engine"): the HUD is missing and the frame looks faster | log says `Loaded N package(s)` with the expected number; rebuild packages |
| Other graphics backend than expected, for example from a leftover `FUNKE_TEST_GPU_BACKEND` | `backend=` in the log |
| Cold and warm mixed: shader cache, file cache, first start after a build | report them separately; for a cold start use an empty `FUNKE_USER_DATA_ROOT` |
| C# timed before the runtime optimized it | warm up for some hundred calls first |
| GPU times from before 11 December 2026 move in steps of 0.066 ms | measure the old state again |
| Random music, random cars, effects that follow the clock | fixed step, fixed seeds; compare old with old |
| Phone throttles when warm | wait until it cooled down (about 33 °C), compare within one session |
| New and old project copy differ | copy twice from the same source, change nothing else |
| The broken version is fast: black image, empty scene, early exit | look at one screenshot of each side and check object counts |

Copy projects, never test in the original. Check the size of the project **including `bin` and `Builds`** and the free disk space before copying; one copy has already filled the drive.

## Ideas already measured and rejected

Look here and in `changes/Performance/`, `CHANGELOG.md` and the comments in the code before trying an idea again. Add yours with numbers when it is likely to come up again.

| Area | Idea | Result |
|---|---|---|
| Renderer3D | depth prepass | no gain: hardly any overdraw, and the second draw costs as much as the first |
| Renderer3D | sorting opaque objects front to back | slower in the test arena |
| Renderer3D | light list per object | no GPU gain with 31 lights, CPU +0.4 ms |
| Renderer3D | separate position buffers for shadows | 1 % |
| Renderer3D | reading fog and ambient occlusion steps in groups of four | slower |
| Renderer3D | ending the soft shadow filter early | changes the shadow edge |
| Start | reading files ahead to warm the cache | only helps the very first start |
| Script compile | analyzer in an unbounded `Parallel.For` | slower than serial; at most 8 at a time was best |

These were measured on a Radeon RX 7800 XT with Direct3D 12 in December 2026. Phones can behave differently.
