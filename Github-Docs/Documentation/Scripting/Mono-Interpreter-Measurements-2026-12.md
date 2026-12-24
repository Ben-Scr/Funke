# C# on the desktop JIT, Android and the Web Mono interpreter (December 2026)

This page compares the same C# workloads on the desktop player (.NET 10 CoreCLR with tiered JIT) and in a Web export (Mono interpreter in WebAssembly), and records which culture-sensitive results and saved files differ between the two. It also records an attempt to build the Web export with Mono's ahead-of-time (AOT) compiler.

The first run on 14 December covered the desktop and the Web. A [second run](#android-and-the-trimmed-web-export-23-december-2026) on 23 December added an Android phone and the trimmed Web export. The numbers apply to the devices, browser and builds named here; iOS and other browsers are listed under [Not measured](#not-measured).

| | |
|---|---|
| Machine | AMD Ryzen 9 7900X (12 cores, 24 threads, max 4.7 GHz), 32 GB RAM, AMD Radeon RX 7800 XT, Windows 11 Pro 10.0.26300 |
| Load | Other programs (games, builds) were running, as on every run on this machine; see [Method](#method) |
| Desktop build | `funke build --platform Windows --release` (Dist binaries), bundled trimmed .NET 10.0.14 runtime, tiered compilation at its defaults, D3D12 |
| Web build | `funke build --platform Web --release`, .NET SDK 11.0.100-rc.1.26425.128 with `wasm-tools` (Emscripten 6.0.3), runtime .NET 11.0.0-rc.1, interpreter with the SDK's default settings, class library not trimmed |
| Browser | Headless Chrome 158.0.8127.108 (Playwright, Node 26.14), hardware WebGPU adapter `amd` / `rdna-3`, page cross-origin isolated (5 µs timer resolution), served from `127.0.0.1` |
| Project | Fixture `Tests/MonoBench`, modules Funke.2D, Funke.Physics2D and Funke.Scripting.CSharp on both targets. Export size: desktop 32.3 MB, Web 37.9 MB |
| Source | `bd62b08e` with uncommitted changes from concurrent work in the tree |

## Results

Ten runs per target in two batches of five, each run a fresh process or browser. Workload times pool 30 samples per run (300 per target); the bracket gives the lowest and highest median of a single run. Ratios are Web median divided by desktop median.

| Workload (per sample) | Desktop ms, median (p25–p75) [run medians] | Web ms, median (p25–p75) [run medians] | Web / desktop |
| --- | ---: | ---: | ---: |
| `compute`: 200,000 xorshift and float steps | 0.244 (0.233–0.262) [0.232–0.262] | 1.11 (1.00–1.30) [0.97–1.31] | 4.6× |
| `interop`: 2,000 `Transform2D.Position` get+set pairs | 0.332 (0.326–0.339) [0.324–0.340] | 1.63 (1.15–1.87) [1.13–1.91] | 4.9× |
| `alloc`: 20,000 linked objects, 2,000 strings, 2,000-entry dictionary | 0.195 (0.188–0.209) [0.187–0.214] | 3.30 (2.38–3.63) [2.31–3.66] | 17× |
| `json`: System.Text.Json serialize + deserialize, 100 records | 0.079 (0.073–0.088) [0.071–0.098] | 2.18 (1.61–2.29) [1.55–2.40] | 28× |
| `savedata`: `SaveData.Save` + `TryLoad`, same 100 records | 8.95 (7.24–12.1) [6.30–13.4] | 3.27 (2.45–3.49) [2.32–3.76] | 0.4× |

`savedata` on the desktop writes atomically to the disk and is dominated by file I/O: its thread CPU time was 1.87 ms (median) of the 8.95 ms. On the Web the file system is in memory, so this row does not compare script speed. On the desktop, the thread CPU time of the other workloads matched their wall time within 1 %, so preemption by other programs did not distort the medians.

| Script update dispatched by the engine, 1,000 entities | Desktop µs per entity, median (p25–p75) | Web µs per entity, median (p25–p75) | Web / desktop |
| --- | ---: | ---: | ---: |
| Empty `OnUpdate` (dispatch only) | 0.087 (0.070–0.109) | 0.270 (0.241–0.300) | 3.1× |
| `OnUpdate` that reads and writes `Transform2D.Position` | 0.267 (0.250–0.299) | 1.13 (0.98–1.30) | 4.2× |

The dispatch time is taken from the first to the last of the 1,000 `OnUpdate` calls in one frame, 150 frames per mode and target, alternating the two modes every five frames. No frame had to be discarded.

| First call and start | Desktop, median (min–max) | Web, median (min–max) |
| --- | ---: | ---: |
| First `compute` call, ms | 0.34 (0.33–0.37) | 2.97 (1.72–3.28) |
| First `interop` call, ms | 1.05 (1.03–1.10) | 5.69 (4.49–6.21) |
| First `alloc` call, ms | 2.26 (1.96–2.43) | 14.0 (10.8–16.2) |
| First `json` call, ms | 8.18 (7.85–9.03) | 27.4 (22.2–33.2) |
| First `savedata` call, ms | 28.1 (13.5–467) | 20.7 (15.3–25.2) |
| Creating 1,000 entities with a C# script (once per run), ms | 148 (138–205) | 527 (426–617) |
| Cold start to the first script update, ms | 644 (597–19,966) | 964 (870–1,510) |

Cold start on the desktop is measured from process start, on the Web from navigation to the page. The Web figure includes loading 37.9 MB over the loopback interface; a real server adds download time. The desktop maximum of 20 s was the first launch of the freshly exported executable; the next highest was 1.6 s. The 467 ms first `savedata` call was a single desktop run.

| Memory and CPU at the end of a run | Desktop, median (min–max) | Web, median (min–max) |
| --- | ---: | ---: |
| Managed heap after a full collection, MB | 1.38 (1.35–1.41) | 5.07 (5.03–5.18) |
| Gen 0 collections during the run | 10 (5–15) | 34.5 (31–39) |
| Process peak working set, MB | 143 (142–158) | not available |
| WebAssembly memory, MB | not applicable | 128 (128–128) |
| JavaScript heap in use, MB | not applicable | 8.2 (8.1–30.6) |
| CPU seconds until the run finished | 2.20 (1.83–2.44), game process | 4.23 (4.09–4.76), renderer process; GPU process 1.45 more |

The WebAssembly memory never grew beyond the initial 128 MiB the Web builder reserves (`EmccInitialHeapSize`), so the workloads used less than that. The desktop figure includes the D3D12 device.

## Android and the trimmed Web export (23 December 2026)

A second run added a phone and compared the Web export with and without [trimming](../Editor/Platform-Packages.md#download-size-of-c-games). Six fresh runs per target in alternating order, release builds of the same fixture, 180 samples per workload and target. The Web and desktop ran on the machine above, the phone is a Pixel 9a (Tensor G4, Android 17, `arm64-v8a`, battery 50 %, 34 to 36 °C, no thermal throttling reported). Runtimes: desktop .NET 10.0.16, Android Mono .NET 10.0.11, Web .NET 11.0.0-rc.1. *Android* is the default Release export with precompiled C# (AOT), *Android JIT* the same export without it. All samples: [results file](../../../Tests/MonoBench/results/windows-x64-chrome-pixel9a-20261223.json).

| Workload, median ms (p25–p75) | Desktop | Android | Android JIT | Web, trimmed | Web, whole library |
| --- | ---: | ---: | ---: | ---: | ---: |
| `compute` | 0.253 (0.248–0.265) | 0.869 (0.846–1.01) | 0.893 (0.828–0.997) | 0.983 (0.956–1.07) | 0.985 (0.955–1.02) |
| `interop` | 0.426 (0.414–0.501) | 1.48 (1.04–1.58) | 1.45 (1.01–1.55) | 1.33 (1.26–1.60) | 1.31 (1.25–1.45) |
| `alloc` | 0.226 (0.211–0.267) | 2.43 (2.14–3.11) | 2.09 (1.80–2.89) | 2.71 (2.46–3.33) | 2.56 (2.44–2.98) |
| `json` | 0.094 (0.088–0.113) | 0.949 (0.829–1.07) | 0.928 (0.753–1.05) | 1.94 (1.78–2.30) | 1.87 (1.77–2.02) |
| `savedata` | 9.78 (8.21–39.0) | 4.02 (3.26–4.92) | 4.39 (3.78–5.59) | 3.15 (2.83–3.83) | 3.14 (2.83–3.59) |
| `OnUpdate` with transform, µs per entity | 0.287 (0.269–0.344) | 1.29 (1.00–2.36) | 1.42 (1.05–2.22) | 1.01 (0.91–1.26) | 0.93 (0.89–1.06) |
| Empty `OnUpdate`, µs per entity | 0.091 (0.081–0.108) | 0.282 (0.232–0.485) | 0.333 (0.250–0.517) | 0.198 (0.175–0.250) | 0.175 (0.165–0.220) |

| Start and memory, median (min–max) | Desktop | Android | Android JIT | Web, trimmed | Web, whole library |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cold start to the first script update, ms | 772 (691–1,749) | 567 (489–1,572) | 720 (676–1,203) | 1,028 (914–2,306) | 1,006 (897–1,263) |
| First `json` call, ms | 9.5 | 15.8 | 22.5 | 26.0 | 26.6 |
| Creating 1,000 scripted entities, ms | 10.8 (9.9–11.6) | 15.5 (12.1–22.4) | 26.8 (20.4–34.4) | 62.3 (55.3–71.0) | 58.0 (56.4–67.6) |
| Managed heap after a full collection, MB | 1.5 | 5.8 | 5.8 | 5.1 | 5.2 |
| Peak memory of the process, MB | 150 | 229 | 222 | not available | not available |
| WebAssembly memory, MB | | | | 128 | 128 |
| Export size, MB | 35.5 | 31.9 (APK) | 27.7 (APK) | 21.1 | 40.5 |

What follows from it:

- **Warm C# code on the phone** takes 3.5 times as long as on the desktop for arithmetic and engine calls, and about 10 times as long for allocation and JSON. Two milliseconds of a frame cover about 1,500 entities whose `OnUpdate` moves a transform.
- **Precompiled C# (AOT) shortens the start, not the frame.** Against the JIT the first script update came about 0.15 s earlier and creating scripted entities took 40 % less time, for 4.2 MB more APK. Once the JIT is warm, both are equally fast within the spread.
- **Trimming the Web library changes the download, not the speed.** The `_framework` folder shrinks from 189 files and 36.7 MB (13.0 MB gzip, 11.0 MB Brotli) to 45 files and 17.4 MB (5.6 MB gzip, 4.7 MB Brotli). Run times, start over the loopback interface and memory do not differ beyond the spread.
- **Results are the same everywhere.** All 26 checks with an expected value passed in all 30 runs, including script and package discovery, private members, generic construction, JSON collections, type converters, C# jobs and error texts. Android follows the same invariant culture rules as the Web: `double.TryParse("1,5")` yields 15 and `new CultureInfo("de-DE")` throws. `SaveData` files are byte-identical on Android and the Web and load on the desktop.

Desktop and Web runs shared the machine with builds and other programs, and the disk was nearly full, which shows in the desktop's `savedata` row. The entity creation times are lower than in the December 14 table because the engine changed in between.

### Trim warnings

A publish with trim analysis warnings enabled reports 106 of them. All point into `Funke-ScriptCore` and the fixture's own assemblies, which the builder keeps whole, and none into the .NET library:

| Kind | Count | Why it is safe here |
| --- | ---: | --- |
| `IL2026`, reflection-based System.Text.Json | 27 | Reads and writes types from kept assemblies; the builder turns reflection-based JSON on |
| `IL2026`, `Assembly.GetTypes`, `GetType(name)`, loading assemblies, type converters | 21 | Searches game, package and ScriptCore assemblies, all kept whole |
| `IL2065` to `IL2080`, members and constructors of a `Type` | 57 | The types are scripts, components and Data Assets from kept assemblies |
| `IL2091`, generic argument | 1 | Unmanaged structs from kept assemblies |

The builder therefore still hides these warnings. They cannot point at the remaining risk, a game that looks up a .NET library type or member by name. Such a type is only kept when code refers to it. `Tests/MonoBench` runs the same reflection checks against both exports, so a type or member that goes missing fails there. `trimDotnet: false` ships the whole library.

## Practical budgets

These budgets come from the 14 December run on the hardware above. For Android, see the second run. A phone browser or a laptop on battery runs the interpreter slower by an unmeasured factor, so treat them as upper limits and measure on the target device with `scripts\dev\MonoBench.ps1`.

- **Per-frame C# updates on the Web.** An `OnUpdate` that reads and writes a transform costs about 1.1 µs per entity (1.3 µs at the 75th percentile). Two milliseconds of a 16.7 ms frame cover about 1,500 such entities on the Web, against about 7,500 on the desktop. Empty or early-returning updates cost about 0.27 µs per entity on the Web.
- **Engine calls.** A transform get+set pair costs about 0.8 µs on the Web and 0.17 µs on the desktop. Loops that call the engine thousands of times per frame should cache values and write back once.
- **Allocation and JSON.** Allocation-heavy code runs about 17 times slower on the Web and triggered about three times as many gen-0 collections. System.Text.Json with reflection runs about 28 times slower; a 100-record round trip takes about 2.2 ms once warm and about 27 ms on first use. Serialize at load screens or between levels, not in the frame loop, and warm up JSON types during loading.
- **Plain arithmetic** in tight loops runs about 5 times slower on the Web than on the desktop JIT.
- **Spawning scripted entities** cost about 0.15 ms per entity on the desktop and 0.5 ms on the Web in this run, including first-use costs. Create large numbers of scripted entities during loading or spread them over frames.

## Culture-sensitive formatting and saved data

The fixture checks each value below on every run. Values with an expected result matched it in all 20 runs on both targets. Observed values were identical across runs of the same target. The desktop ran with the Windows user locale `de-DE`.

| Check | Expected | Desktop | Web |
| --- | --- | --- | --- |
| `1234567.891.ToString("N2", CultureInfo.InvariantCulture)` | `1,234,567.89` | same | same |
| `0.1f.ToString(InvariantCulture)`, `double.Parse("1234.5", InvariantCulture)` | `0.1`, `1234.5` | same | same |
| Dates with `InvariantCulture` (`yyyy-MM-dd HH:mm:ss`, default, `O`) | `2026-12-14 13:05:09`, `12/14/2026 13:05:09`, `2026-12-14T13:05:09.0000000Z` | same | same |
| `ToUpperInvariant`, ordinal sort | `ISTANBUL STRAßE`, `A,B,a,b` | same | same |
| `JsonSerializer.Serialize` of float, double, decimal, UTC `DateTime`, non-ASCII string, large `long` | fixed string | same | same |
| JSON round trip, `PlayerPrefs` double and string round trip | values unchanged | same | same |
| `SaveData` file, line endings normalized | fixed indented JSON | same | same |
| `SaveData` file bytes | | CRLF line endings | LF line endings |
| Loading a `SaveData` file written with LF and with CRLF | both load | both load | both load |
| `CultureInfo.CurrentCulture.Name` | | `de-DE` | empty (invariant) |
| `1234567.891.ToString("N2")`, `1234.5.ToString()`, `$"{1.5f}"` | | `1.234.567,89`, `1234,5`, `1,5` | `1,234,567.89`, `1234.5`, `1.5` |
| `date.ToString("d")` | | `14.12.2026` | `12/14/2026` |
| `double.TryParse("1,5")` | | 1.5 | 15 |
| Default string sort of `b,A,a,B`; `string.Compare("a", "B", CurrentCulture)` | | `a,A,b,B`; negative | `A,B,a,b`; positive (ordinal) |
| `new CultureInfo("de-DE")`, `CultureInfo.GetCultureInfo("de-DE")` | | works | throws `CultureNotFoundException` |
| `TimeZoneInfo.Local` | | `W. Europe Standard Time`, +60 min | `Europe/Berlin`, +60 min |

Saved data and invariant formatting are therefore consistent between the desktop and the Web. Code that formats, parses or sorts with the current culture is not: it follows the player's locale on the desktop and invariant (ordinal for comparisons) rules on the Web, where parsing `"1,5"` yields 15. Use `CultureInfo.InvariantCulture` for anything that is saved, sent or parsed, and do not create named cultures in code that also runs on Android, iOS or the Web. The Android player gives the same results as the Web in this table.

## Ahead-of-time compilation on the Web

The Web export runs every script in Mono's interpreter. The `wasm-tools` workload of the .NET 11 SDK ships Mono's AOT compiler for `browser-wasm`, so the Web export was tried as the one AOT target. The experiment relinked the host project that the Web builder generates (`dotnet publish` with `RunAOTCompilation=true`); no Funke builder change was made or shipped.

1. With the builder's `PublishTrimmed=false`, the SDK stops: *AOT is not supported without IL trimming*. AOT on the Web therefore requires a trimmed class library. The builder did not trim at the time of this experiment; it does now.
2. With `PublishTrimmed=true` the build succeeded in about a minute, but the trimmer removed the game assembly and `Funke-ScriptCore` completely: the host program references them only by name, and the engine loads them at runtime. The output could not run any script.
3. With both assemblies rooted (`TrimmerRootAssembly`), `TrimMode=partial` and `JsonSerializerIsReflectionEnabledByDefault=true` (trimmed apps otherwise turn off reflection-based System.Text.Json), 35 assemblies were compiled in about two minutes, with trim warning IL2104 for both Funke assemblies. `dotnet.native.wasm` grew from 12.7 MB to 23.6 MB; the published site shrank from about 35 MB of `_framework` files to about 27 MB. The export stopped during startup: `ScriptEngine::LoadCoreAssembly` calls the function pointer that `mono_method_get_unmanaged_callers_only_ftnptr` returns, and the browser reported `RuntimeError: table index is out of bounds`.

No AOT timings exist. Enabling AOT on the Web needs the native-to-managed entry points to work in AOT images, the script assemblies and every type reached by reflection to be rooted for the trimmer, and source-generated or explicitly enabled System.Text.Json. Android Release builds already use Mono AOT for the game assemblies ([Precompiled C#](../Editor/Platform-Packages.md#precompiled-c-aot)); the [second run](#android-and-the-trimmed-web-export-23-december-2026) compares them with the JIT.

## Method

The fixture [`Tests/MonoBench`](../../../Tests/MonoBench) contains one controller script, `MonoBench`, and the per-entity script `BenchMover`. The workload code is identical on every target; only the desktop-only instrumentation (thread cycles, process memory) is compiled out with `FUNKE_WEB`, `FUNKE_ANDROID` and `FUNKE_IOS`. Each run:

1. Logs the runtime description and the time from process start to the first update (desktop), checks the culture table above and creates 1,000 entities with `BenchMover`.
2. Calls every workload once and records that first call.
3. Runs every workload at least 30 times over at least 1.5 seconds, so tiered compilation on the desktop can promote the hot methods before timing.
4. Takes 30 timed samples per workload, one per frame, with `Stopwatch` and, on Windows, the thread's CPU cycles (`QueryThreadCycleTime`, converted with a rate calibrated at startup). In the same frames it records the dispatch cost of the 1,000 movers.
5. Logs one `MONOBENCH {json}` line per result.

`scripts/ci/mono_bench_lane.py` (wrapper `scripts\dev\MonoBench.ps1`) exports the fixture for both targets, runs each export once per round and alternates which target goes first in each round, so changes in background load affect both. Desktop runs use `--background --mute` and a separate player-data profile; Web runs use headless Chrome through `scripts/ci/platform_export_smoke.cjs`, which also records the time from navigation to each marker, the WebAssembly memory size and Chrome's CPU counters. The lane writes `summary.json` with every sample and `summary.md`. The runs behind this page are stored as [batch 1](../../../Tests/MonoBench/results/windows-x64-chrome158-20261214-batch1.json) and [batch 2](../../../Tests/MonoBench/results/windows-x64-chrome158-20261214-batch2.json). Both batches ranked the workloads the same way, and their Web/desktop ratios differed by at most about 20 %; frame rate and screenshots were not used as evidence.

```powershell
scripts\dev\MonoBench.ps1                  # desktop and Web, 5 alternating rounds, Release
scripts\dev\MonoBench.ps1 -Target web -Rounds 7
scripts\dev\MonoBench.ps1 -Rounds 6 -Target desktop,web,web-untrimmed,android,android-jit -Serial <adb serial>
scripts\dev\MonoBench.ps1 -WorkDir <earlier folder> -Resume     # continue an interrupted run started with -KeepExports
```

## Not measured

| Target | Status |
| --- | --- |
| Android devices other than the Pixel 9a | Not measured. |
| iOS (Mono interpreter) | Not measured: no Mac or iPhone. |
| Web in other browsers (Edge, Firefox, Safari) or on phones and laptops | Not measured. |
| Web with Mono AOT | No working build; see [above](#ahead-of-time-compilation-on-the-web). |
| Desktop on Linux or macOS | Not measured with this fixture. |

## Remaining work

The following optimizations follow from these measurements. None of them is delivered.

1. Web AOT or a hybrid mode: make the native-to-managed entry points work in Mono AOT images, root the script assemblies, and verify reflection over script types.
2. Creating scripted entities: about 0.15 ms per entity on the desktop and 0.5 ms on the Web, measured once per run.
3. Per-call engine access from scripts on the Web: about 0.8 µs per transform get+set pair; a batched or by-reference path would reduce the number of calls.
4. System.Text.Json on the Web: source-generated serializer contexts avoid most of the reflection cost and also work in a trimmed build.
