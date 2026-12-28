"""Run a pair of native release players sequentially, with uncapped presentation."""
import argparse
import csv
import ctypes
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import time

from compare import pairs, record, sha, summarize, validate_image, validate_traffic
from scenes import CASES
from workloads import EXTENDED, MANAGED, counts


def system_times():
    idle, kernel, user = (ctypes.c_ulonglong() for _ in range(3))
    if not ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user)):
        raise ctypes.WinError()
    return idle.value, kernel.value + user.value


def cpu_percent(a, b):
    return round(100 * (1 - (b[0]-a[0]) / max(1, b[1]-a[1])), 1)


def wait_for_cpu(limit):
    for _ in range(100):
        start = system_times()
        time.sleep(.45)
        current = system_times()
        if cpu_percent(start, current) < limit:
            return current
    raise TimeoutError("Host CPU remained busy for 45 seconds")


def run(cmd, env, folder):
    peak = 0
    with (folder / "console.log").open("wb") as stream:
        start = time.time_ns()
        with subprocess.Popen(cmd, cwd=cmd[0].parent, env=env, stdout=stream, stderr=subprocess.STDOUT) as proc:
            try:
                deadline = time.monotonic() + 120
                while proc.poll() is None:
                    if time.monotonic() > deadline:
                        raise TimeoutError(folder)
                    if os.name == "nt":
                        # PROCESS_MEMORY_COUNTERS starts with two DWORDs and eight SIZE_Ts.
                        mem = (ctypes.c_size_t * 9)()
                        if ctypes.windll.psapi.GetProcessMemoryInfo(ctypes.c_void_p(int(proc._handle)),
                                                                   ctypes.byref(mem), ctypes.sizeof(mem)):
                            peak = max(peak, mem[1])
                    time.sleep(.025)
            finally:
                if proc.poll() is None:
                    proc.kill()
            if proc.returncode:
                raise RuntimeError(f"Player exited with {proc.returncode}, see {folder}")
    return start, round(peak / 2**20, 2) if peak else None


def fixture_hashes(root, cases):
    project = root / "funke"
    inputs = [project / "project.json", project / "EngineComparison.csproj",
              *(project / "Assets/Scenes" / (case + ".scene") for case in cases),
              *(root / (case + ".json") for case in cases),
              *sorted((project / "Assets").rglob("*.cs"))]
    return {path.relative_to(root).as_posix(): sha(path) for path in inputs}


def measure(args, case, engine, folder):
    folder.mkdir()
    env = os.environ.copy()
    frames, warmup = args.frames, args.warmup
    end = warmup + frames + 5
    nodes, triangles, sprites = counts(case)
    timings = dict(render3d_ms=None, acquire_ms=None, scripts_ms=None)
    if engine in ("baseline","funke"):
        env.update(FUNKE_LOG_FILE=str(folder / "run.log"), FUNKE_FRAME_TRACE=str(folder / "trace.csv"),
                   FUNKE_FRAME_TRACE_FRAMES=str(end - 4))
        scenes = args.baseline_scenes if engine == "baseline" and args.baseline_scenes else args.scenes
        cmd = [getattr(args, engine), f"--project={scenes / 'funke'}", f"--scene={case}",
               "--fixed-step=50", "--benchmark-uncapped", "--mute", f"--quit-at={end+10}f",
               f"--screenshot-dir={folder}", f"--screenshot-at=1f,{end}f"]
        first, final = folder / "at-1f.png", folder / f"at-{end}f.png"
        start, peak = run(cmd, env, folder)
        logs = "\n".join(f.read_text(errors="replace") for f in folder.glob("*.log"))
        adapter = re.search(r"adapter='([^']+)'.*backend=(\w+).*backbuffer=1280x720", logs)
        backend = "Direct3D12" if args.driver == "d3d12" else "Vulkan"
        if (not adapter or adapter[2] != backend or "[error]" in logs.lower() or
                f"Loaded scene: {case}\n" not in logs or "Benchmark: frame cap and vsync disabled" not in logs
                or not re.search(r"vsync=false.*-> Immediate", logs)):
            raise ValueError(f"Wrong Funke settings or startup failure in {folder}")
        gpu = adapter[1]
        with (folder / "trace.csv").open() as f:
            rows = list(csv.DictReader(f))[warmup:warmup+frames]
        for r in rows:
            if (r["playing"] != "1" or r["paused"] != "0" or float(r["Triangles.sum"]) != triangles
                    or (sprites and float(r["Rendered Sprites.sum"]) != sprites)
                    or (case.startswith("animation") and float(r["Animator Poses.sum"]) != sprites)
                    or (case.startswith("lighting") and float(r["Renderer3D.Lights.sum"]) != 8)
                    or (case.startswith(("fall","stack")) and int(r["Physics2D.Step.calls"]) != 1)):
                raise ValueError(f"Wrong Funke workload at frame {r['frame']} in {folder}")
        samples = [float(r["interval_ms"]) for r in rows]
        for name, field in zip(timings, ("Renderer3D.RenderScene.sum","GPU.SurfaceAcquire.sum","Scripts.sum")):
            timings[name] = statistics.fmean(float(r[field]) for r in rows)
    else:
        env.update(BENCH_OUT=str(folder), BENCH_WARMUP=str(warmup), BENCH_FRAMES=str(frames))
        cmd = [args.godot, "--rendering-driver", args.driver, "--audio-driver", "Dummy",
               "--fixed-fps", "50", "--quit-after", str(end+25), "--", case]
        first, final = folder / "first.png", folder / "frame.png"
        start, peak = run(cmd, env, folder)
        data = json.loads((folder / "timings.json").read_text())
        if (data["scene"] != case or data["nodes"] != nodes or data["cap"] or data["vsync"]
                or (case in MANAGED and ".mono." not in (folder / "console.log").read_text(errors="replace"))
                or data["driver"] != args.driver or data["renderer"] != "forward_plus"
                or not data["release"] or data["primitives"] != triangles):
            raise ValueError(f"Wrong Godot workload in {folder}")
        gpu = data["adapter"]
        samples = [us / 1000 for us in data["frames_us"]]
    if len(samples) != frames:
        raise ValueError(f"Incomplete capture in {folder}")
    validate_image(first, case, 1)
    shift = validate_image(final, case, end)
    if case.startswith("traffic"):
        validate_traffic(first,final,case)
    first_ms = (first.stat().st_mtime_ns - start) / 1e6
    return samples, final, shift, dict(peak_mib=peak, first_image_ms=round(first_ms, 2), gpu=" ".join(gpu.split()), **timings)


def valid_capture(cases, frames, warmup):
    # The scripted movers return to the same position every 100 ticks.
    for case in cases:
        if case.startswith("scripts-"):
            if warmup != 40 or frames < 180 or (frames - 180) % 100:
                return False
        elif case in EXTENDED + MANAGED and (frames, warmup) != (180, 40):
            return False
    return True


def main():
    parser = argparse.ArgumentParser()
    for arg in ("funke", "godot", "scenes", "output"):
        parser.add_argument(arg, type=lambda s: Path(s).resolve())
    parser.add_argument("--cases", nargs="+", choices=CASES+EXTENDED+MANAGED, default=CASES)
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--baseline", type=lambda s: Path(s).resolve(), help="Frozen earlier Funke runtime")
    parser.add_argument("--baseline-scenes", type=lambda s: Path(s).resolve(),
                        help="Identical managed fixtures compiled against the frozen baseline ScriptCore")
    parser.add_argument("--max-start-cpu", type=int, help="Windows host CPU threshold before each player launch")
    parser.add_argument("--frames", type=int, default=180)
    parser.add_argument("--warmup", type=int, default=40)
    parser.add_argument("--driver", choices=["d3d12", "vulkan"], default="d3d12" if os.name == "nt" else "vulkan")
    args = parser.parse_args()
    if args.max_start_cpu is not None and (os.name != "nt" or not 1 <= args.max_start_cpu <= 100):
        parser.error("--max-start-cpu requires Windows and a percentage from 1 to 100")
    players = ("baseline","funke","godot") if args.baseline else ("funke","godot")
    if args.baseline and args.repeats % 6:
        parser.error("Use a multiple of six repeats to balance all three player orders")
    if not valid_capture(args.cases, args.frames, args.warmup):
        parser.error("Use 40 warmup and 180 measured frames for extended captures. "
                     "The scripted sprite cases also accept additional full 100-frame cycles.")
    if args.repeats < 1 or args.frames < 1 or args.warmup < 5 or args.frames + args.warmup >= 3600 or (
            any(c.startswith("fall") for c in args.cases) and args.frames + args.warmup > 260):
        parser.error("Use positive counts, warmup >= 5 and <= 260 total frames for falling bodies")
    if args.baseline_scenes:
        if not args.baseline or not all(c in MANAGED for c in args.cases):
            parser.error("--baseline-scenes requires --baseline and managed cases")
        fixtures = fixture_hashes(args.scenes, args.cases)
        if fixtures != fixture_hashes(args.baseline_scenes, args.cases):
            parser.error("Managed benchmark fixtures differ between players")
        for player, root in ((args.baseline, args.baseline_scenes), (args.funke, args.scenes)):
            if sha(player.parent / "Funke-ScriptCore.dll") != sha(root / "funke/bin/Release/Funke-ScriptCore.dll"):
                parser.error(f"ScriptCore mismatch for {player}")
    args.output.mkdir(parents=True, exist_ok=False)
    files = [args.funke, *args.funke.parent.glob("*.dll"), *args.funke.parent.glob("*.so"),
             args.godot, args.godot.with_suffix(".pck"), args.scenes / "funke/project.json",
             *(args.scenes / (c+".json") for c in args.cases)]
    if any(c in MANAGED for c in args.cases):
        files.append(args.scenes / "funke/bin/Release/EngineComparison.dll")
        files.extend(args.godot.parent.glob("data_*/EngineComparison.dll"))
    info = dict(platform=platform.platform(), driver=args.driver, warmup=args.warmup, frames=args.frames,
                repeats=args.repeats, sha256={(p.parent.name + "/" if p.name == "EngineComparison.dll" else "") +
                                             p.name: sha(p) for p in files})
    if args.baseline:
        info["players"] = players
        info["baseline_sha256"] = {p.name: sha(p) for p in (args.baseline, *args.baseline.parent.glob("*.dll"),
                                                          *args.baseline.parent.glob("*.so"))}
    if args.baseline_scenes:
        info["fixture_sha256"] = fixtures
        info["baseline_sha256"]["Release/EngineComparison.dll"] = sha(
            args.baseline_scenes / "funke/bin/Release/EngineComparison.dll")
    if args.max_start_cpu:
        info["max_start_cpu"] = args.max_start_cpu
    (args.output / "metadata.json").write_text(json.dumps(info, indent=2) + "\n")
    results = []
    for i, case, engine in pairs(args.cases, args.repeats, players):
        if args.max_start_cpu:
            before = wait_for_cpu(args.max_start_cpu)
        samples, final, shift, extra = measure(args, case, engine, args.output / f"{i}-{case}-{engine}")
        if args.max_start_cpu:
            extra["host_cpu_pct"] = cpu_percent(before, system_times())
        if results and results[0]["gpu"] != extra["gpu"]:
            raise ValueError("Adapter mismatch")
        record(args.output, results, i, case, engine, samples, final, shift, **extra)
    summarize(args.output, results, args.cases, args.repeats, players)


if __name__ == "__main__":
    main()
