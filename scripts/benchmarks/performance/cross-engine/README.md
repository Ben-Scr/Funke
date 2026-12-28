# Funke and Godot runtime benchmarks

Generate two native projects from the same screen coordinates. Run the release players sequentially. See the [Windows and Chrome results](../../../../Github-Docs/Documentation/Engine-Core/Funke-vs-Godot-2026-12.md) for measured workloads and platform limits.

## Reproduce the comparison

Use Python 3.11 or newer, NumPy, Pillow and, for Web, Playwright with Google Chrome installed. The recorded run used Python 3.13.7, NumPy 2.4.2, Pillow 12.2.0 and Playwright 1.65.0. Use the same Godot version for the editor and export templates. Extract the official standard templates archive and point `$templates` at the directory containing `windows_release_x86_64.exe` and `web_nothreads_release.zip`. Use a Funke Release runtime built with `--benchmark-uncapped` support and the corresponding CLI and Web runtime. The normal player settings stay unchanged unless the flag is passed.

Run these commands from the repository root in PowerShell. Use a fresh directory for each capture. Close competing GPU workloads and leave the windows unobstructed. The players open real windows and exit automatically.

```powershell
$s = 'scripts/benchmarks/performance/cross-engine'
$out = Join-Path (Get-Location) 'bin-int/cross-engine-01'
$editor = 'C:/tools/Godot_v4.8-stable_win64_console.exe'
$templates = 'C:/tools/templates'
$bin = 'bin/Release-windows-x86_64'
python "$s/test_suite.py"
python "$s/scenes.py" "$out/scenes"
python "$s/pack.py" $editor $templates "$out/scenes" "$out/packed"
python "$s/desktop.py" "$bin/Funke-Runtime/Funke-Runtime.exe" "$out/packed/windows/godot.exe" "$out/scenes" "$out/windows"
& "$bin/Funke-CLI/funke.exe" build --project (Resolve-Path "$out/scenes/funke").Path --platform Web --release --output "$out/browser"
python "$s/browser.py" "$out/browser/EngineComparison" "$out/packed/web" "$out/web"
python "$s/verify.py" "$out/windows" "$out/web"
```

The packer skips missing target templates. On a Linux host with hardware Vulkan, use `linux_release.x86_64`, `packed/linux/godot.x86_64` and the Linux Funke runtime with `desktop.py --driver vulkan`. This path still needs hardware verification. The browser runner starts two loopback servers and a disposable headless Chrome instance with WebGPU enabled and the GPU blocklist bypassed. Use it only with trusted local exports. Check the adapter names in `runs.csv` before comparing hardware.

## Workloads and checks

* `sprites-1000`, `sprites-10000` and `sprites-40000` draw separate static sprites sharing a white surface. All are in view. No explicit instancing or custom batching is used.
* `cubes-1000` and `cubes-10000` use one mesh renderer per cube, orthographic projection, unlit white material and no shadows. Each cube contributes 12 triangles. Both engines can optimize repeated geometry internally.
* `fall-1000` and `fall-10000` use dynamic unit-mass boxes, one sprite per body, zero damping and a downward acceleration of 10.8 pixels/s². They start separated and never collide. This measures simulation, transform synchronization and drawing together. Desktop advances 20 ms of simulation per rendered frame in both players. Browser builds use real elapsed time, so this test runs only on desktop.

The generator writes a JSON layout for each case. The runners reject screenshots whose 1280 × 720 foreground mask differs from the layout at any pixel. Luminance above 127 counts as foreground. For falling bodies, the validator allows a single vertical translation within four pixels of the analytical drop, accounting for integration and readback phase. The desktop runner checks both initial and final images, adapter, presentation mode, resolution, primitive counts and the Funke physics step count. The Web runner checks the scene handshake, backbuffer, final image and rendering activity.

## Extended workloads

The [extended results](../../../../Github-Docs/Documentation/Engine-Core/Funke-vs-Godot-Workloads-2026-12.md) cover scripts, contacts, animation, lighting and two versions of the same city. Use the same variables as above and a fresh destination. Build the projects separately to keep the .NET runtime out of the standard tests.

```powershell
$out = Join-Path (Get-Location) 'bin-int/cross-engine-extended-01'
$runtime = "$bin/Funke-Runtime/Funke-Runtime.exe"
$native = @('stack-512','animation-1000','lighting-1000','city-11520')
python "$s/scenes.py" "$out/scenes" --cases @native
python "$s/pack.py" $editor $templates "$out/scenes" "$out/packed"
python "$s/desktop.py" $runtime "$out/packed/windows/godot.exe" "$out/scenes" "$out/windows" --cases @native
& "$bin/Funke-CLI/funke.exe" build --project (Resolve-Path "$out/scenes/funke").Path --platform Web --release --output "$out/browser"
python "$s/browser.py" "$out/browser/EngineComparison" "$out/packed/web" "$out/web" --cases lighting-1000 city-11520 animation-1000
```

For C# use the **.NET** editions of both the Godot editor and Windows release template. Keep the editor beside its bundled `GodotSharp` directory. The capture used Godot.NET.Sdk 4.8.0, Microsoft.NETCore.App 10.0.16 and an installed SDK supporting `dotnet new sln --format sln`. The two script counts share a project. Use a separate export for traffic to keep its startup and working set independent.

```powershell
$mono = 'C:/tools/Godot_v4.8-stable_mono_win64/Godot_v4.8-stable_mono_win64_console.exe'
$template = 'C:/tools/mono/templates/windows_release_x86_64.exe'
foreach ($group in 'scripts','traffic') {
    $cases = if ($group -eq 'scripts') { 'scripts-1000','scripts-10000' } else { 'traffic-11520' }
    $cases = @($cases)
    python "$s/scenes.py" "$out/$group-project" --cases @cases
    python "$s/managed.py" "$out/$group-project" $runtime $mono $template "$out/$group-export"
    python "$s/desktop.py" $runtime "$out/$group-export/windows/godot.exe" "$out/$group-project" "$out/$group" --cases @cases
}
python "$s/verify.py" "$out/windows" "$out/scripts" "$out/traffic" "$out/web"
```

Keep the 40 warmup and 180 measured frames on desktop. The final image corresponds to a particular script or animation phase. All image checks happen outside the measured window.

| Case | What the suite checks |
| --- | --- |
| scripts | One C# callback per sprite reads and writes its transform. All sprites must move about five pixels horizontally by the final sample. |
| stack | Each of four shelves holds 128 dynamic boxes. The initial mask must match. After impact, each group must rest on its shelf and retain 95–102% of its initial projected area. |
| animation | A one-second looping clip drives both scale axes on each sprite. The runner checks both full and half-size poses. Web captures both endpoints after timing, independently of browser phase. |
| lighting | Eight white point lights cover a grid of 1,000 lit cubes. Every light must have a bright center and lower intensity at the edge. The test allows different falloff curves. |
| city | A seeded layout specifies every box and material. Its projected silhouette must match within 100 pixels, with at least ten luminance levels. |
| traffic | The same city uses lit materials, one directional light and C# animation of both parts of each of 320 vehicles. Check movement in at least 240 vehicle regions and reject motion outside the lanes. |

## Compare a change against both the previous player and Godot

Freeze each Funke runtime in a separate directory with its matching engine DLL, ScriptCore and assets. Use the same project and Godot release pack for the whole comparison. For example, after generating the baseline scenes above, run the following with the new runtime and the path to the saved old runtime.

```powershell
python "$s/desktop.py" "$bin/Funke-Runtime/Funke-Runtime.exe" "$out/packed/windows/godot.exe" "$out/scenes" "$out/comparison" `
    --baseline "bin-int/before/Funke-Runtime.exe" --repeats 6 --max-start-cpu 35 --cases cubes-10000 cubes-1000
python "$s/verify.py" "$out/comparison"
```

In this mode, the runner cycles through all six launch orders. Each player runs first, second and third equally often. The CSV labels the original player `baseline`, the candidate `funke` and the reference `godot`. The optional Windows CPU check waits up to 45 seconds for a 450 ms sample below the given percentage before each launch. Host activity can still change after launch. The runner records that activity and leaves all valid samples in the comparison.

When a managed binding changes, compile two copies of the fixture against their respective players. Pass the copy for the updated player as the regular scenes directory and add `--baseline-scenes <old-fixture>` for the older player. The runner checks the scene files, C# sources, project files and input JSON for equality. It checks each fixture’s ScriptCore against its player and records the hashes. Use this option only with managed workloads.

The three extra Funke timings in `runs.csv` are per-run averages of the 3D rendering, surface acquisition and scripting scopes in milliseconds. Some scopes can overlap. Compare them individually. See the [Windows optimization report](../../../../Github-Docs/Documentation/Engine-Core/Windows-3D-Comparison-2026-12.md).

For a deterministic three-player desktop comparison, run `python scripts/benchmarks/performance/cross-engine/scopes.py <output>` while the raw trace and image directories are available. It verifies the recorded timings, requires matching first and last Funke images across builds and runs, and writes `scopes.csv` with per-run mean times from the measured frames. The [script dispatch report](../../../../Github-Docs/Documentation/Engine-Core/Windows-Script-Dispatch-2026-12.md) uses these values to separate script execution from presentation waits.

For longer measurements of `scripts-1000` and `scripts-10000`, use `--warmup 40 --frames 1180` with the same players and scenes. These movers repeat every 100 ticks, so the extra ten cycles preserve the final screenshot pose. Other extended cases still require 180 measured frames.

## Read the evidence

Each runner alternates engine order across cases and repetitions. Defaults are five pairs per case, 40 warmup intervals and 180 measured intervals. Use `--cases sprites-1000 cubes-1000 --repeats 1` for a smoke test. Keep identical counts on both sides. A failed validation stops the run. Only a complete matrix gets a `summary.json`.

* `metadata.json` records hashes, OS and capture settings. Retain the binaries for future reruns.
* `intervals.csv` contains every measured wall-clock interval in milliseconds. Desktop samples Funke frame starts and Godot process callbacks. Both include engine work and waits. Instrumentation differs between players. Web samples the start of animation callbacks that acquired a WebGPU canvas texture or cleared a WebGL2 backbuffer. These intervals include browser scheduling and do not measure GPU execution time.
* `runs.csv` contains the arithmetic mean, median, nearest-rank p95 and p99, worst interval, count over 16.67 ms, image hash, displacement and adapter. Windows also records peak process working set observed during the run. The first PNG timestamp includes startup, rendering, readback and encoding. The two capture hooks run at different points, so this field is diagnostic only.
* `summary.json` reports the median of each run metric, the range of run means and the median absolute deviation of run medians. Use mean frame time to compare throughput. Check the range and slow frames before drawing conclusions.

Each local run directory retains images, logs and native traces. The published evidence omits local paths and player binaries. To verify the published frame counts, timings and ranges with just Python, run the following from the repository root.

```powershell
$evidence = 'Github-Docs/Documentation/Engine-Core/Evidence/funke-vs-godot-2026-12'
python scripts/benchmarks/performance/cross-engine/verify.py "$evidence/windows" "$evidence/web"
```
