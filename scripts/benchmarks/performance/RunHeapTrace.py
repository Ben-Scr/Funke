"""Short native heap profiles (PERF-15) for the material, UI, dispatch and loading fixtures.

Runs a renamed Runtime copy on a copy of the retained November fixture project with FUNKE_HEAP_TRACE
(in-process HeapAlloc/HeapReAlloc import-slot hooks, no admin rights) and FUNKE_FRAME_TRACE, then
writes report.md / report.json with HeapTraceReport.py. Output directories are never overwritten.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
FIXTURE = ROOT / "artifacts/performance/remaining-20261110/reproduction/runtime"

# name -> (fixture mode, extra environment, extra arguments)
SCENARIOS = {
    "material": ("Sprites", {"FUNKE_REMAINING_FIXED": "1", "FUNKE_DISABLE_SPRITE_PASS_CACHE": "0"}, []),
    "ui": ("UI", {}, ["--screenshot-at=145f,245f,345f,455f"]),
    "dispatch": ("Scripts", {}, []),
    "loading": ("Loading", {}, []),
}

UI_INPUT = {"steps": [
    {"frame": 60, "mouse": [0.109375, 0.9166667], "button": "left"},
    {"frame": 80, "scroll": [0, -5], "mouse": [0.85, 0.78]},
    {"frame": 120, "mouse": [0.2, 0.4]},
    {"frame": 250, "mouse": [0.6, 0.7]},
]}

# LoadingBench records no managed totals; the profile copy adds them so managed/GC data can be reported
# separately from the native heap.
LOADING_MANAGED = (
    "results.Add(new{cycle,stage=\"ready\",ms=clock.Elapsed.TotalMilliseconds,",
    "results.Add(new{cycle,stage=\"ready\",frame,managedBytes=GC.GetTotalAllocatedBytes(false),"
    "gcPauseMs=GC.GetTotalPauseDuration().TotalMilliseconds,gen0=GC.CollectionCount(0),gen1=GC.CollectionCount(1),"
    "gen2=GC.CollectionCount(2),ms=clock.Elapsed.TotalMilliseconds,",
)
LOADING_FINAL = (
    "File.WriteAllText(Path.Combine(output,\"checks.json\"),JsonSerializer.Serialize(new{results,cycle,",
    "File.WriteAllText(Path.Combine(output,\"checks.json\"),JsonSerializer.Serialize(new{results,cycle,"
    "managedBytes=GC.GetTotalAllocatedBytes(false),gcPauseMs=GC.GetTotalPauseDuration().TotalMilliseconds,"
    "gen0=GC.CollectionCount(0),gen1=GC.CollectionCount(1),gen2=GC.CollectionCount(2),",
)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare_project(work: Path, config: str) -> Path:
    project = (work / "project").resolve()
    fresh = not project.exists()
    if fresh:
        shutil.copytree(FIXTURE, project)
    # The runtime refuses scripts built against another ScriptCore than the one beside it.
    scriptcore = ROOT / f"bin/{config}-windows-x86_64/Funke-Runtime"
    target = project / "Packages/Funke-ScriptCore"
    target.mkdir(parents=True, exist_ok=True)
    for file in scriptcore.glob("Funke-ScriptCore.*"):
        shutil.copy2(file, target / file.name)
    if fresh:
        loading = project / "Assets/Scripts/LoadingBench.cs"
        text = loading.read_text(encoding="utf-8")
        for old, new in (LOADING_MANAGED, LOADING_FINAL):
            if old not in text:
                raise SystemExit(f"LoadingBench.cs changed; cannot add managed totals ({old[:40]}...)")
            text = text.replace(old, new, 1)
        loading.write_bytes(text.encode("utf-8"))
    # Always rebuild: a stale script build against an older ScriptCore makes the runtime refuse every script.
    subprocess.run(["dotnet", "build", str(project / "RemainingBench.csproj"), "-c", "Release", "-nologo", "-v", "q"],
                   check=True, cwd=project)
    return project


def stage_runtime(work: Path, config: str) -> Path:
    source = ROOT / f"bin/{config}-windows-x86_64/Funke-Runtime"
    runtime = work / "runtime"
    if runtime.exists():
        shutil.rmtree(runtime)
    shutil.copytree(source, runtime, ignore=shutil.ignore_patterns("*.locked-*", "imgui.ini", "*Probe*.exe"))
    # An own exe name gives the run its own log under %LOCALAPPDATA%\Funke\Logs.
    shutil.move(runtime / "Funke-Runtime.exe", runtime / "Funke-PerfHeap.exe")
    if (runtime / "Funke-Runtime.pdb").exists():
        shutil.move(runtime / "Funke-Runtime.pdb", runtime / "Funke-PerfHeap.pdb")
    return runtime / "Funke-PerfHeap.exe"


def run_scenario(name: str, exe: Path, project: Path, out: Path, timeout: int) -> dict:
    mode, extra_env, extra_args = SCENARIOS[name]
    out.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    env.update(FUNKE_FRAME_TRACE=str(out / "frames.csv"), FUNKE_FRAME_TRACE_FRAMES="460",
               FUNKE_HEAP_TRACE=str(out / "heap"), FUNKE_REMAINING_MODE=mode, FUNKE_REMAINING_OUTPUT=str(out),
               FUNKE_DISABLE_SPRITE_PASS_CACHE="0", FUNKE_REMAINING_FIXED="0")
    env.update(extra_env)
    command = [str(exe), f"--project={project}", f"--scene={mode}", "--background", "--mute", "--quit-at=465f",
               "--prefs-profile=perf-heap", f"--screenshot-dir={out}"]
    command += extra_args or ["--screenshot-at=455f"]
    if mode == "UI":
        script = out / "input.json"
        script.write_text(json.dumps(UI_INPUT))
        command.append(f"--input-script={script}")
    context = {
        "scenario": name, "mode": mode, "command": command,
        "environment": {k: v for k, v in env.items() if k.startswith("FUNKE_")},
        "binaries": {p.name: sha256(p) for p in [exe, *exe.parent.glob("*.dll")]},
        "startedAt": time.time(), "timeoutSeconds": timeout,
    }
    with (out / "process.log").open("w", encoding="utf-8", errors="replace") as log:
        try:
            result = subprocess.run(command, cwd=exe.parent, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=timeout)
            context["exitCode"] = result.returncode
        except subprocess.TimeoutExpired:
            context["timedOut"] = True
    context["elapsedSeconds"] = time.time() - context["startedAt"]
    (out / "context.json").write_text(json.dumps(context, indent=2))
    return context


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--work", type=Path, default=ROOT / "bin-int/_agent/perf15")
    parser.add_argument("--config", default="Release")
    parser.add_argument("--scenario", action="append", choices=sorted(SCENARIOS))
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()
    args.output = args.output.resolve()
    args.work = args.work.resolve()
    if args.output.exists():
        raise SystemExit(f"{args.output} exists; captures are never overwritten")
    args.work.mkdir(parents=True, exist_ok=True)
    project = prepare_project(args.work, args.config)
    exe = stage_runtime(args.work, args.config)
    args.output.mkdir(parents=True)
    failed = False
    for name in args.scenario or list(SCENARIOS):
        context = run_scenario(name, exe, project, args.output / name, args.timeout)
        out = args.output / name
        log = (out / "process.log").read_text(encoding="utf-8", errors="replace")
        # A run whose fixture never finished (refused scripts, crash) is not a profile of the workload.
        ok = (context.get("exitCode") == 0 and (out / "heap/heap-summary.json").exists()
              and (out / "checks.json").exists() and "REMAINING_COMPLETE" in log and "reload refused" not in log)
        failed |= not ok
        print(name, "ok" if ok else "FAILED", {k: context.get(k) for k in ("exitCode", "timedOut", "elapsedSeconds")})
    subprocess.run([sys.executable, str(Path(__file__).with_name("HeapTraceReport.py")), str(args.output)], check=False)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
