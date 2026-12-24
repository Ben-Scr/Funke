#!/usr/bin/env python3
"""QAL-020: one Web export with "threads": "true", run with and without cross-origin isolation.

Exports Tests/WebThreads (a game with native C++ scripts, no C#) once. The page must start the threaded player when the
server sends the isolation headers, and the sequential player plus a warning when it does not. Both modes must pass the
same checks and compute the same results; the job times of both are reported side by side.

    python scripts/ci/web_threads_lane.py --work-dir bin-int/_agent/web-threads --node-path <folder with playwright-core>

Needs funke, emsdk 4.0.3+, Ninja, CMake, Node with playwright-core and a Chromium-based browser with WebGPU.
"""

from __future__ import annotations

import argparse
import functools
import http.server
import json
import os
import platform
import shutil
import statistics
import sys
import threading
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts" / "ci"))
import mono_bench_lane as bench  # noqa: E402
import platform_export_smoke as smoke  # noqa: E402
import web_smoke_lane as web_lane  # noqa: E402

FIXTURE = REPO / "Tests" / "WebThreads"
PREFIX = "WEBTHREADS "
SEQUENTIAL_WARNING = "jobs run sequentially"
CHECKS = {"capability", "dependency", "nested", "file-in-job", "job-after-exception", "work-is-spread",
          "mandelbrot", "light", "small"}


class PlainHandler(smoke.WebHandler):
    """An ordinary static host: no isolation headers."""

    def end_headers(self) -> None:
        self.send_header("Cache-Control", "no-store")
        http.server.SimpleHTTPRequestHandler.end_headers(self)


HANDLERS = {"isolated": smoke.WebHandler, "plain": PlainHandler}


def parse(log: str) -> list[dict]:
    lines = (line[line.find(PREFIX) + len(PREFIX):] for line in log.splitlines() if PREFIX + "{" in line)
    return [json.loads(text[:text.rfind("}") + 1]) for text in lines]


def evaluate(mode: str, log: str) -> dict:
    """The run's records as one summary; raises when the mode is wrong or a check failed."""
    records = parse(log)
    start = next((r for r in records if r["kind"] == "start"), None)
    if not start or not any(r["kind"] == "done" for r in records):
        raise bench.BenchError(f"{mode}: the game did not finish.")
    if start["parallel"] != (mode == "isolated"):
        raise bench.BenchError(f"{mode}: the game reports parallel={start['parallel']} with {start['workers']} workers.")
    if (SEQUENTIAL_WARNING in log) != (mode == "plain"):
        raise bench.BenchError(f"{mode}: the page must warn about sequential jobs exactly when it is not isolated.")
    checks = {r["key"]: r["ok"] for r in records if r["kind"] == "check"}
    failed = sorted(key for key in CHECKS if not checks.get(key))
    if failed:
        raise bench.BenchError(f"{mode}: failed checks: {', '.join(failed)}")
    return {"mode": mode, "workers": start["workers"], "workersUsed": next(r["workersUsed"] for r in records if r["kind"] == "spread"),
            "workloads": {r["name"]: r for r in records if r["kind"] == "workload"}}


def compare(runs: list[dict]) -> dict:
    """Median of the runs' medians per workload and mode; the computed results must be identical everywhere."""
    table = {}
    for name in runs[0]["workloads"]:
        if len({run["workloads"][name]["result"] for run in runs}) != 1:
            raise bench.BenchError(f"{name}: the two modes computed different results.")
        for mode in HANDLERS:
            for key in ("plainMs", "jobsMs"):
                values = [run["workloads"][name][key] for run in runs if run["mode"] == mode]
                table.setdefault(name, {}).setdefault(mode, {})[key] = {
                    "median": round(statistics.median(values), 4), "min": min(values), "max": max(values)}
    return table


def export(args: argparse.Namespace, work: Path) -> Path:
    log = work / "lane.log"

    def funke(*arguments: str) -> None:
        result = bench.run([args.funke.resolve(), *arguments], log=log)
        if result.returncode:
            raise bench.BenchError(f"funke {arguments[0]} failed ({result.returncode}); see {log}")

    parent = work / "project"
    parent.mkdir(parents=True)
    funke("create", "WebThreads", "--path", str(parent), "--no-git", "--no-register", "--no-compile", "--no-agent-files")
    project = parent / "WebThreads"
    for scripts in project.glob("Assets/**/*.cs"):
        scripts.unlink()   # the starter's C# would make this a .NET build
    shutil.copytree(FIXTURE / "Assets", project / "Assets", dirs_exist_ok=True)
    data = json.loads((project / "project.json").read_text(encoding="utf-8"))
    bench.merge(data, json.loads((FIXTURE / "project-overrides.json").read_text(encoding="utf-8")))
    bench.write(project / "project.json", json.dumps(data, indent=2) + "\n")
    bench.write(project / "BuildProfiles" / "Web.build", json.dumps(
        {"name": "Web", "platform": "Web", "platformOptions": {"threads": "true"}}, indent=2) + "\n")
    funke("build", "--project", str(project), "--platform", "Web", "--release", "--output", str(work / "export"))
    return next((work / "export").rglob("index.html"))


def play(args: argparse.Namespace, entry: Path, mode: str, out: Path) -> dict:
    out.mkdir(parents=True)
    env = {**os.environ, **({"NODE_PATH": str(args.node_path.resolve())} if args.node_path else {})}
    handler = functools.partial(HANDLERS[mode], directory=str(entry.parent))
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            options = {"url": f"http://127.0.0.1:{server.server_port}/index.html", "output": str(out), "timeout": args.timeout,
                       "settle": 0.5, "markers": [PREFIX + '{"kind":"done"'], "allowErrors": ["expected by WebThreads"],
                       "executable": None, "channel": args.browser_channel, "headed": False,
                       "browserArgs": web_lane.HARDWARE_ARGS.get(platform.system(), []) if args.adapter == "hardware" else web_lane.SOFTWARE_ARGS,
                       "width": 960, "height": 540, "collectMetrics": True}
            result = bench.run(["node", bench.DRIVER], input=json.dumps(options), timeout=args.timeout + 60, env=env)
        finally:
            server.shutdown()
            thread.join(timeout=5)
    log = (out / "game.log").read_text(encoding="utf-8") if (out / "game.log").is_file() else ""
    if result.returncode:
        raise bench.BenchError(f"{mode}: {result.stderr.strip()[-600:]}; see {out}")
    return {**evaluate(mode, log), "runtime": json.loads((out / "runtime.json").read_text(encoding="utf-8")),
            "metrics": json.loads((out / "metrics.json").read_text(encoding="utf-8"))}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work-dir", type=Path, required=True, help="New folder.")
    parser.add_argument("--funke", type=Path, default=web_lane.default_funke())
    parser.add_argument("--entry", type=Path, help="Existing export instead of building one.")
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--adapter", choices=("hardware", "software"), default="hardware")
    parser.add_argument("--browser-channel", choices=("chrome", "msedge", "chromium"), default="chrome")
    parser.add_argument("--node-path", type=Path)
    parser.add_argument("--timeout", type=float, default=90)
    args = parser.parse_args()
    work = args.work_dir.resolve()
    work.mkdir(parents=True)
    try:
        entry = args.entry.resolve() if args.entry else export(args, work)
        runs = []
        for index in range(args.rounds):
            for mode in (list(HANDLERS) if index % 2 == 0 else list(reversed(HANDLERS))):
                runs.append(play(args, entry, mode, work / "runs" / f"{index:02d}-{mode}"))
        table = compare(runs)
    except bench.BenchError as error:
        print(f"Web threads lane failed: {error}", file=sys.stderr)
        return 1
    sizes = {str(p.relative_to(entry.parent).as_posix()): p.stat().st_size for p in entry.parent.rglob("*") if p.is_file()}
    bench.write(work / "summary.json", json.dumps({"runs": runs, "table": table, "bytes": sizes}, indent=1) + "\n")
    print(f"{runs[0]['runtime']['browser']}; workers used " + ", ".join(sorted({f"{r['mode']} {r['workersUsed']}/{r['workers']}" for r in runs})))
    print("| Workload | mode | plain loop ms | jobs ms | speed-up |\n|---|---|---|---|---|")
    for name, modes in table.items():
        for mode, values in modes.items():
            plain, jobs = values["plainMs"], values["jobsMs"]
            print(f"| {name} | {mode} | {plain['median']} ({plain['min']}-{plain['max']}) | {jobs['median']} ({jobs['min']}-{jobs['max']}) | "
                  f"{plain['median'] / jobs['median'] if jobs['median'] else 0:.2f}x |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
