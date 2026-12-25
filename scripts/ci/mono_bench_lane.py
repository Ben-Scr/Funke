#!/usr/bin/env python3
"""QAL-021: run the same C# workloads on the desktop JIT and on Mono (Web: interpreter, Android: AOT or JIT) and compare.

Exports the versioned fixture Tests/MonoBench once per target with `funke build`, then runs it --rounds times per
target, alternating the order every round (desktop, web / web, desktop, ...), so load from other programs on the
machine hits both targets alike. Every run is a fresh process or browser, so each one also measures a cold start.

The fixture logs one "MONOBENCH {json}" line per result (see Tests/MonoBench/Assets/Scripts/MonoBench.cs):
  start      process start -> first script update (desktop), runtime description
  culture    culture-sensitive formatting and persisted data; checks with an expected value must match everywhere
  spawn      creating 1000 entities with a script
  workload   compute / interop / alloc / json / savedata: first call, then 30 timed samples after warm-up
  dispatch   engine -> C# OnUpdate cost per entity for 1000 entities, empty and with a Transform2D get+set
  memory     GC heap, collections; desktop process peak working set
The browser side adds navigation -> marker times, the wasm heap size and Chrome's renderer CPU counters
(platform_export_smoke.cjs with collectMetrics).

"web-untrimmed" is the Web export with "trimDotnet": "false" (QAL-022): the same project with the whole .NET library.
"web-aot" is the Web export with "precompileScripts": "true": C# compiled to WebAssembly instead of interpreted.

Android has two targets: "android" is a Release export (game assemblies compiled ahead of time), "android-jit" a
Development export (Mono JIT). Each has its own application id, is installed once on the device given with --serial
and uninstalled at the end. A run waits until no other app is in front and the device is not throttling, and records
battery level and temperature.

Writes <work-dir>/summary.json (every sample, environment, statistics) and summary.md (tables). Exports are
deleted at the end unless --keep-exports is given (a Web export is ~40 MB).

Needs funke (scripts/dev/Build.ps1 CLI), the Web platform (.NET 11 + wasm-tools, Ninja, CMake), Node with
playwright-core on NODE_PATH and a Chromium-based browser with WebGPU.
"""

from __future__ import annotations

import argparse
import functools
import http.server
import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import threading
import time
from pathlib import Path
from urllib.parse import quote

REPO = Path(__file__).resolve().parents[2]
FIXTURE = REPO / "Tests" / "MonoBench"
DRIVER = REPO / "scripts" / "ci" / "platform_export_smoke.cjs"
sys.path.insert(0, str(Path(__file__).resolve().parent))
import platform_export_smoke as smoke  # noqa: E402  (WebHandler, classify_adapter)
import web_smoke_lane as web_lane  # noqa: E402  (browser flags, funke location)

PREFIX = "MONOBENCH "
START_MARKER = 'MONOBENCH {"kind":"start"'
DONE_MARKER = 'MONOBENCH {"kind":"done"'
WEB = ("web", "web-untrimmed", "web-aot")
ANDROID = {"android": "com.funkebench.monobench", "android-jit": "com.funkebenchjit.monobench"}


class BenchError(RuntimeError):
    pass


class Interrupted(Exception):
    """The device was used for something else during a run; the run is repeated."""


def run(command: list, *, timeout: float = 3600, env: dict | None = None, log: Path | None = None,
        cwd: Path | None = None, input: str | None = None) -> subprocess.CompletedProcess:
    options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, encoding="utf-8",
                            errors="replace", timeout=timeout, env=env, cwd=cwd, input=input, **options)
    if log:
        with log.open("a", encoding="utf-8") as stream:
            stream.write(f"$ {' '.join(map(str, command))}\n{result.stdout}{result.stderr}\n[exit {result.returncode}]\n")
    return result


def parse_lines(text: str) -> list[dict]:
    """Every MONOBENCH {json} line of a log, in order."""
    records = []
    for line in text.splitlines():
        at = line.find(PREFIX + "{")
        if at < 0:
            continue
        payload = line[at + len(PREFIX):].strip()
        try:
            records.append(json.loads(payload))
        except json.JSONDecodeError:
            # The console may append a source location; cut at the last closing brace.
            records.append(json.loads(payload[:payload.rfind("}") + 1]))
    return records


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode("utf-8"))


def merge(target: dict, overrides: dict) -> dict:
    for key, value in overrides.items():
        target[key] = merge(target.get(key, {}), value) if isinstance(value, dict) else value
    return target


class Bench:
    def __init__(self, args: argparse.Namespace):
        self.args = args
        self.work = args.work_dir.resolve()
        self.log = self.work / "lane.log"
        self.funke = args.funke.resolve()

    # ---------------------------------------------------------------- build
    def project(self) -> Path:
        parent = self.work / "project"
        parent.mkdir(parents=True)
        self.funke_cmd("create", "MonoBench", "--path", str(parent), "--no-git", "--no-register", "--no-compile")
        project = parent / "MonoBench"
        shutil.copytree(FIXTURE / "Assets", project / "Assets", dirs_exist_ok=True)
        data = json.loads((project / "project.json").read_text(encoding="utf-8"))
        merge(data, json.loads((FIXTURE / "project-overrides.json").read_text(encoding="utf-8")))
        write(project / "project.json", json.dumps(data, indent=2) + "\n")
        self.funke_cmd("package", "add", str(FIXTURE / "Package" / "MonoBench.Extras"), "--project", str(project))
        write(project / "BuildProfiles" / "Android.build",
              '{\n  "name": "Android",\n  "platform": "Android",\n  "renderBackend": "Vulkan"\n}\n')
        return project

    def funke_cmd(self, *arguments: str) -> subprocess.CompletedProcess:
        result = run([self.funke, *arguments], log=self.log)
        if result.returncode:
            tail = "\n".join((result.stdout + result.stderr).splitlines()[-20:])
            raise BenchError(f"funke {arguments[0]} failed ({result.returncode}):\n{tail}")
        return result

    @staticmethod
    def pattern(target: str) -> str:
        return "index.html" if target in WEB else "*.apk" if target in ANDROID else "MonoBench.exe"

    def existing_export(self, target: str) -> Path | None:
        found = sorted((self.work / "exports" / target).rglob(self.pattern(target)))
        return found[0] if len(found) == 1 else None

    @staticmethod
    def find_adb() -> str:
        import android_smoke_lane
        return str(android_smoke_lane.resolve_toolchain(REPO).sdk / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb"))

    def export(self, project: Path, target: str) -> Path:
        output = self.work / "exports" / target
        platform_name = "Web" if target in WEB else "Android" if target in ANDROID else "Windows"
        config = {"android": "release", "android-jit": "development"}.get(target, self.args.config)
        if target in WEB:
            write(project / "BuildProfiles" / "Web.build", json.dumps(
                {"name": "Web", "platform": "Web",
                 "platformOptions": {"trimDotnet": "false" if target == "web-untrimmed" else "true",
                                     "precompileScripts": "true" if target == "web-aot" else "false"}}, indent=2) + "\n")
        if target in ANDROID:
            path = project / "project.json"
            data = json.loads(path.read_text(encoding="utf-8"))
            data["buildCompany"] = ANDROID[target].split(".")[1]
            write(path, json.dumps(data, indent=2) + "\n")
        print(f"Exporting {target} ({config}) ...", flush=True)
        started = time.time()
        self.funke_cmd("build", "--project", str(project), "--platform", platform_name, f"--{config}",
                       "--output", str(output))
        self.build_seconds[target] = round(time.time() - started)
        pattern = self.pattern(target)
        found = sorted(output.rglob(pattern))
        if len(found) != 1:
            raise BenchError(f"{target}: expected one {pattern} in {output}, found {len(found)}")
        return found[0]

    # ---------------------------------------------------------------- runs
    def run_desktop(self, exe: Path, index: int) -> dict:
        out = self.work / "runs" / f"{index:02d}-desktop"
        out.mkdir(parents=True)
        started = time.perf_counter()
        result = run([exe, "--background", "--mute", "--prefs-profile=monobench"], timeout=self.args.timeout,
                     cwd=exe.parent)
        seconds = time.perf_counter() - started
        write(out / "game.log", result.stdout + result.stderr)
        records = parse_lines(result.stdout)
        if result.returncode or not any(r.get("kind") == "done" for r in records):
            raise BenchError(f"desktop run {index} failed (exit {result.returncode}); see {out / 'game.log'}")
        return {"target": "desktop", "index": index, "records": records, "processSeconds": round(seconds, 3)}

    def run_web(self, target: str, entry: Path, index: int) -> dict:
        out = self.work / "runs" / f"{index:02d}-{target}"
        out.mkdir(parents=True)
        handler = functools.partial(smoke.WebHandler, directory=str(entry.parent))
        env = {**os.environ}
        if self.args.node_path:
            env["NODE_PATH"] = str(self.args.node_path)
        flags = web_lane.SOFTWARE_ARGS if self.args.adapter == "software" else \
            web_lane.HARDWARE_ARGS.get(platform.system(), [])
        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                options = {"url": f"http://127.0.0.1:{server.server_port}/{quote(entry.name)}", "output": str(out),
                           "timeout": self.args.timeout, "settle": 0.5, "markers": [START_MARKER, DONE_MARKER],
                           "allowErrors": [], "executable": None, "channel": self.args.browser_channel,
                           "headed": False, "browserArgs": flags, "width": 960, "height": 540, "collectMetrics": True}
                result = run(["node", DRIVER], input=json.dumps(options), timeout=self.args.timeout + 60, env=env)
            finally:
                server.shutdown()
                thread.join(timeout=5)
        write(out / "browser-driver.log", result.stdout + result.stderr)
        log = (out / "game.log").read_text(encoding="utf-8") if (out / "game.log").is_file() else ""
        records = parse_lines(log)
        if result.returncode or not any(r.get("kind") == "done" for r in records):
            raise BenchError(f"{target} run {index} failed: {result.stderr.strip()[-400:]}; see {out}")
        runtime = json.loads((out / "runtime.json").read_text(encoding="utf-8"))
        metrics = json.loads((out / "metrics.json").read_text(encoding="utf-8"))
        engine = smoke.ENGINE_ADAPTER.search(log)
        return {"target": target, "index": index, "records": records, "runtime": runtime, "metrics": metrics,
                "adapterClass": smoke.classify_adapter(runtime.get("webgpuAdapter")),
                "engineAdapter": engine.group(0) if engine else None}

    # ---------------------------------------------------------------- Android
    def shell(self, *command: str, timeout: float = 60) -> str:
        return run([*self.adb, "shell", *command], timeout=timeout).stdout

    def install(self, target: str, apk: Path) -> None:
        run([*self.adb, "uninstall", ANDROID[target]], timeout=60, log=self.log)
        result = run([*self.adb, "install", str(apk)], timeout=300, log=self.log)
        if result.returncode:
            raise BenchError(f"{target}: install failed: {(result.stdout + result.stderr).strip()[-400:]}")

    def device_state(self) -> dict:
        battery = self.shell("dumpsys", "battery")
        thermal = re.search(r"Thermal Status: (\d+)", self.shell("dumpsys", "thermalservice"))
        value = lambda key: int(re.search(rf"^\s*{key}: (\d+)", battery, re.M).group(1))  # noqa: E731
        return {"batteryPercent": value("level"), "batteryCelsius": value("temperature") / 10,
                "thermalStatus": int(thermal.group(1)) if thermal else None}

    def front_app(self) -> str | None:
        top = re.search(r"topResumedActivity[=:]\s*\S*\{[^}]*?\s([\w.]+)/", self.shell("dumpsys", "activity", "activities"))
        return top.group(1) if top else None

    def awake(self) -> bool:
        return "mWakefulness=Awake" in self.shell("dumpsys", "power")

    def wait_for_device(self) -> dict:
        """Waits while someone else's app is in front, the screen is off or the device throttles."""
        deadline = time.time() + self.args.device_wait
        while True:
            top = self.front_app()
            state = self.device_state()
            busy = top is not None and "launcher" not in top.lower() and top not in ANDROID.values()
            asleep = not self.awake()
            if not busy and not asleep and not state["thermalStatus"]:
                return state
            if time.time() > deadline:
                raise BenchError(f"{top if busy else 'screen off' if asleep else 'throttling'}: the device {self.args.serial} stayed busy")
            time.sleep(10)

    def run_android(self, target: str, index: int) -> dict:
        out = self.work / "runs" / f"{index:02d}-{target}"
        out.mkdir(parents=True)
        package = ANDROID[target]
        self.shell("am", "force-stop", package)
        state = self.wait_for_device()
        time.sleep(self.args.cooldown)
        since = self.shell("date", "'+%m-%d %H:%M:%S.000'").strip()
        activity = self.shell("cmd", "package", "resolve-activity", "--brief", package).strip().splitlines()[-1]
        launched = self.shell("am", "start", "-W", "-n", activity)
        total = re.search(r"TotalTime: (\d+)", launched)
        deadline = time.time() + self.args.timeout
        interrupted = None
        while True:
            log = run([*self.adb, "logcat", "-d", "-v", "epoch", "-T", since], timeout=60).stdout
            records = parse_lines(log)
            if any(r.get("kind") in ("done", "failed") for r in records):
                break
            # A game that was in the background or behind a dark screen did not measure the device.
            front = self.front_app()
            interrupted = front if front != package else None if self.awake() else "screen off"
            if interrupted or time.time() > deadline:
                break
            time.sleep(3)
        if interrupted:
            self.shell("am", "force-stop", package)
            raise Interrupted(f"{target} run {index}: {interrupted}")
        write(out / "game.log", "\n".join(line for line in log.splitlines() if "MONOBENCH" in line or package in line) + "\n")
        if not any(r.get("kind") == "done" for r in records):
            write(out / "logcat.log", log)
            raise BenchError(f"{target} run {index} did not finish; see {out / 'logcat.log'}")
        self.shell("am", "force-stop", package)
        return {"target": target, "index": index, "records": records, "device": state,
                "activityDisplayedMs": int(total.group(1)) if total else None}

    # ---------------------------------------------------------------- report
    def environment(self, exports: dict) -> dict:
        env = {"date": time.strftime("%Y-%m-%d %H:%M"), "host": platform.platform(), "python": platform.python_version(),
               "config": self.args.config, "rounds": self.args.rounds,
               "sourceCommit": web_lane.git(REPO, "rev-parse", "HEAD"),
               "workingTreeDirty": bool(web_lane.git(REPO, "status", "--porcelain")),
               "buildSeconds": self.build_seconds,
               "frameworkBytes": {t: sum(f.stat().st_size for f in (p.parent / "_framework").rglob("*") if f.is_file())
                                  for t, p in exports.items() if t in WEB},
               "exportBytes": {t: sum(f.stat().st_size for f in p.parent.rglob("*") if f.is_file()) for t, p in exports.items()}}
        if os.name == "nt":
            query = ("$c=Get-CimInstance Win32_Processor|Select-Object -First 1;"
                     "$m=(Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory;"
                     "$g=(Get-CimInstance Win32_VideoController|ForEach-Object Name) -join '; ';"
                     "$o=Get-CimInstance Win32_OperatingSystem;"
                     "@{cpu=$c.Name.Trim();cores=$c.NumberOfCores;threads=$c.NumberOfLogicalProcessors;"
                     "maxMHz=$c.MaxClockSpeed;ramBytes=$m;gpus=$g;os=$o.Caption+' '+$o.Version}|ConvertTo-Json -Compress")
            result = run(["powershell", "-NoProfile", "-Command", query], timeout=60)
            if result.returncode == 0:
                env["hardware"] = json.loads(result.stdout)
        if any(t in ANDROID for t in exports):
            env["device"] = {name: self.shell("getprop", prop).strip() for name, prop in (
                ("model", "ro.product.model"), ("soc", "ro.soc.model"), ("android", "ro.build.version.release"),
                ("abi", "ro.product.cpu.abi"), ("build", "ro.build.display.id"), ("locale", "persist.sys.locale"))}
            env["device"]["memTotal"] = self.shell("head", "-1", "/proc/meminfo").strip()
        if any(t in WEB for t in exports):
            env["node"] = run(["node", "--version"], timeout=30).stdout.strip()
        return env

    def main(self) -> int:
        self.work.mkdir(parents=True, exist_ok=self.args.resume)
        self.build_seconds: dict = {}
        targets = self.args.target
        exports: dict = {}
        if self.args.desktop_exe:
            exports["desktop"] = self.args.desktop_exe.resolve()
        if any(t in ANDROID for t in targets):
            self.adb = [self.args.adb or self.find_adb(), "-s", self.args.serial]
            if run([*self.adb, "get-state"], timeout=30).stdout.strip() != "device":
                raise BenchError(f"device {self.args.serial} is not connected")
        if self.args.web_entry:
            exports["web"] = self.args.web_entry.resolve()
        if self.args.resume:
            for target in targets:
                if target not in exports and (existing := self.existing_export(target)):
                    exports[target] = existing
        missing = [t for t in targets if t not in exports]
        if missing:
            project = self.project()
            for target in missing:
                exports[target] = self.export(project, target)

        phones = [t for t in targets if t in ANDROID]
        try:
            for target in phones:
                self.install(target, exports[target])
            return self.measure(targets, exports)
        finally:
            for target in phones:
                run([*self.adb, "uninstall", ANDROID[target]], timeout=60, log=self.log)

    def measure(self, targets: list, exports: dict) -> int:
        saved = sorted((self.work / "runs").glob("*/run.json"))
        runs = [json.loads(path.read_text(encoding="utf-8")) for path in saved]
        done = {target: sum(1 for r in runs if r["target"] == target) for target in ANDROID.keys() | set(targets) | set(WEB)}
        index = max((r["index"] for r in runs), default=0)
        for round_number in range(self.args.rounds):
            order = targets if round_number % 2 == 0 else list(reversed(targets))
            for target in order:
                if done[target] > round_number:
                    continue
                while True:
                    index += 1
                    print(f"Round {round_number + 1}/{self.args.rounds}: {target} ...", flush=True)
                    shutil.rmtree(self.work / "runs" / f"{index:02d}-{target}", ignore_errors=True)
                    try:
                        result = self.run_desktop(exports[target], index) if target == "desktop" \
                            else self.run_android(target, index) if target in ANDROID else self.run_web(target, exports[target], index)
                        break
                    except Interrupted as reason:
                        print(f"  repeated, interrupted by {reason}", flush=True)
                runs.append(result)
                # Kept per run, so --resume continues after a stop.
                write(self.work / "runs" / f"{index:02d}-{target}" / "run.json", json.dumps(result) + "\n")

        summary = {"task": "QAL-021", "environment": self.environment(exports), "runs": runs,
                   "statistics": summarize(runs), "culture": culture_table(runs)}
        write(self.work / "summary.json", json.dumps(summary, indent=2) + "\n")
        write(self.work / "summary.md", markdown(summary))
        print((self.work / "summary.md").read_text(encoding="utf-8"))
        failed = [c for c in summary["culture"] if c["expected"] is not None and not c["consistent"]]
        if not self.args.keep_exports:
            shutil.rmtree(self.work / "exports", ignore_errors=True)
            shutil.rmtree(self.work / "project", ignore_errors=True)
        if failed:
            print("Culture checks failed: " + ", ".join(c["key"] for c in failed), file=sys.stderr)
            return 1
        return 0


# -------------------------------------------------------------------- statistics
def describe(values: list[float]) -> dict | None:
    if not values:
        return None
    ordered = sorted(values)
    quart = statistics.quantiles(ordered, n=4) if len(ordered) >= 4 else [ordered[0], statistics.median(ordered), ordered[-1]]
    return {"n": len(ordered), "min": ordered[0], "p25": round(quart[0], 4), "median": round(statistics.median(ordered), 4),
            "p75": round(quart[2], 4), "max": ordered[-1]}


def per_run(values_by_run: list[list[float]]) -> dict | None:
    """Spread between runs: the median of each run, then min/median/max of those medians."""
    medians = [statistics.median(v) for v in values_by_run if v]
    if not medians:
        return None
    return {"runs": len(medians), "min": round(min(medians), 4), "median": round(statistics.median(medians), 4),
            "max": round(max(medians), 4)}


def summarize(runs: list[dict]) -> dict:
    stats: dict = {}
    for target in sorted({r["target"] for r in runs}):
        mine = [r for r in runs if r["target"] == target]
        by = lambda kind: [[x for x in r["records"] if x.get("kind") == kind] for r in mine]  # noqa: E731
        entry: dict = {"runs": len(mine), "workloads": {}, "dispatch": {}}
        for name in ("compute", "interop", "alloc", "json", "savedata"):
            rows = [next(x for x in recs if x["name"] == name) for recs in by("workload")]
            entry["workloads"][name] = {
                "size": rows[0]["size"], "allocatedBytes": rows[-1]["allocatedBytes"],
                "wallMs": describe([v for row in rows for v in row["wallMs"]]),
                "wallMsPerRun": per_run([row["wallMs"] for row in rows]),
                "cpuMs": describe([v for row in rows for v in (row["cpuMs"] or [])]),
                "firstMs": describe([row["firstMs"] for row in rows]),
            }
        for name in ("update-empty", "update-transform"):
            rows = [next(x for x in recs if x["name"] == name) for recs in by("dispatch")]
            entry["dispatch"][name] = {"entities": rows[0]["entities"],
                                       "usPerEntity": describe([v for row in rows for v in row["usPerEntity"]]),
                                       "usPerEntityPerRun": per_run([row["usPerEntity"] for row in rows]),
                                       "discarded": sum(row["discarded"] for row in rows)}
        entry["spawnMs"] = describe([recs[0]["ms"] for recs in by("spawn")])
        starts = [recs[0] for recs in by("start")]
        entry["runtime"] = {k: starts[0].get(k) for k in ("framework", "os", "arch", "mono", "dynamicCodeCompiled",
                                                          "processors", "stopwatchHz", "platform")}
        memory = [recs[0] for recs in by("memory")]
        entry["memory"] = {k: describe([m[k] for m in memory if m.get(k) is not None])
                           for k in ("gcHeapBytes", "gcHeapAfterCollectBytes", "peakWorkingSetBytes", "privateBytes",
                                     "gc0", "gc1", "gc2", "frames", "processCpuMs")}
        if target == "desktop":
            entry["coldStartMs"] = describe([s["processStartToFirstUpdateMs"] for s in starts])
            entry["processSeconds"] = describe([r["processSeconds"] for r in mine])
        elif target in ANDROID:
            entry["coldStartMs"] = describe([s["processStartToFirstUpdateMs"] for s in starts if s["processStartToFirstUpdateMs"] > 0])
            entry["batteryCelsius"] = describe([r["device"]["batteryCelsius"] for r in mine])
        else:
            entry["coldStartMs"] = describe([r["metrics"]["markerSeenMs"].get(START_MARKER) for r in mine
                                             if r["metrics"]["markerSeenMs"].get(START_MARKER) is not None])
            entry["navigationToDoneMs"] = describe([r["metrics"]["markerSeenMs"].get(DONE_MARKER) for r in mine
                                                    if r["metrics"]["markerSeenMs"].get(DONE_MARKER) is not None])
            entry["memory"]["wasmMemoryBytes"] = describe([r["metrics"]["page"]["wasmMemoryBytes"] for r in mine
                                                           if r["metrics"]["page"].get("wasmMemoryBytes")])
            entry["memory"]["jsHeapUsedBytes"] = describe([r["metrics"]["page"]["jsHeapUsedBytes"] for r in mine
                                                           if r["metrics"]["page"].get("jsHeapUsedBytes")])
            # CPU seconds of the page's renderer process and of the GPU process from navigation to the end.
            entry["rendererCpuSeconds"] = describe([r["metrics"]["cdp"]["ProcessTime"] for r in mine
                                                    if "ProcessTime" in r["metrics"].get("cdp", {})])
            entry["gpuProcessCpuSeconds"] = describe([p["cpuTime"] for r in mine for p in r["metrics"].get("processes") or []
                                                      if p.get("type") == "GPU"])
            entry["browser"] = mine[0]["runtime"].get("browser")
            entry["webgpuAdapter"] = mine[0]["runtime"].get("webgpuAdapter")
            entry["adapterClass"] = sorted({r["adapterClass"] for r in mine})
            entry["engineAdapter"] = mine[0]["engineAdapter"]
            entry["crossOriginIsolated"] = mine[0]["metrics"]["page"].get("crossOriginIsolated")
        stats[target] = entry
    return stats


def culture_table(runs: list[dict]) -> list[dict]:
    rows: dict = {}
    for run_ in runs:
        for record in run_["records"]:
            if record.get("kind") != "culture":
                continue
            row = rows.setdefault(record["key"], {"key": record["key"], "expected": record["expected"], "values": {}})
            row["values"].setdefault(run_["target"], set()).add(record["value"])
    table = []
    for row in rows.values():
        values = {t: sorted(v) for t, v in row["values"].items()}
        consistent = all(len(v) == 1 for v in values.values())
        if row["expected"] is not None:
            consistent = consistent and all(v == [row["expected"]] for v in values.values())
        table.append({"key": row["key"], "expected": row["expected"], "values": values, "consistent": consistent})
    return table


def markdown(summary: dict) -> str:
    stats = summary["statistics"]
    env = summary["environment"]
    targets = list(stats)
    lines = [f"# MonoBench {env['date']} ({env['config']}, {env['rounds']} rounds)", "",
             f"Commit {env['sourceCommit'][:10]}{' (dirty tree)' if env['workingTreeDirty'] else ''}; "
             f"host {env.get('hardware', {}).get('cpu', env['host'])}", ""]
    fmt = lambda d, k="median": "-" if not d else f"{d[k]:.4g}"  # noqa: E731
    lines += ["| Workload | " + " | ".join(f"{t} median ms (p25-p75) [run medians min-max]" for t in targets) + " | ratio to desktop |",
              "|---|" + "---|" * (len(targets) + 1)]
    for name in ("compute", "interop", "alloc", "json", "savedata"):
        cells = []
        for t in targets:
            w = stats[t]["workloads"][name]
            cells.append(f"{fmt(w['wallMs'])} ({fmt(w['wallMs'], 'p25')}-{fmt(w['wallMs'], 'p75')}) "
                         f"[{fmt(w['wallMsPerRun'], 'min')}-{fmt(w['wallMsPerRun'], 'max')}]")
        base = stats["desktop"]["workloads"][name]["wallMs"]["median"] if "desktop" in stats else 0
        ratio = ", ".join(f"{t} {stats[t]['workloads'][name]['wallMs']['median'] / base:.1f}x"
                          for t in targets if t != "desktop") if base else ""
        lines.append(f"| {name} | " + " | ".join(cells) + f" | {ratio or '-'} |")
    lines += ["", "| Per entity update (us) | " + " | ".join(targets) + " |", "|---|" + "---|" * len(targets)]
    for name in ("update-empty", "update-transform"):
        lines.append(f"| {name} | " + " | ".join(
            f"{fmt(stats[t]['dispatch'][name]['usPerEntity'])} ({fmt(stats[t]['dispatch'][name]['usPerEntity'], 'p25')}-"
            f"{fmt(stats[t]['dispatch'][name]['usPerEntity'], 'p75')})" for t in targets) + " |")
    lines += ["", "| First call ms | " + " | ".join(targets) + " |", "|---|" + "---|" * len(targets)]
    for name in ("compute", "interop", "alloc", "json", "savedata"):
        lines.append(f"| {name} | " + " | ".join(
            f"{fmt(stats[t]['workloads'][name]['firstMs'])} ({fmt(stats[t]['workloads'][name]['firstMs'], 'min')}-"
            f"{fmt(stats[t]['workloads'][name]['firstMs'], 'max')})" for t in targets) + " |")
    lines += ["", "| Start and memory | " + " | ".join(targets) + " |", "|---|" + "---|" * len(targets)]
    lines.append("| cold start ms (median, min-max) | " + " | ".join(
        f"{fmt(stats[t]['coldStartMs'])} ({fmt(stats[t]['coldStartMs'], 'min')}-{fmt(stats[t]['coldStartMs'], 'max')})"
        for t in targets) + " |")
    def cpu_seconds(t: str) -> str:
        if t not in WEB:
            ms = stats[t]["memory"].get("processCpuMs")
            return "-" if not ms else f"{ms['median'] / 1000:.3g}"
        return fmt(stats[t].get("rendererCpuSeconds"))
    lines.append("| process CPU s until done (web: renderer process) | " +
                 " | ".join(cpu_seconds(t) for t in targets) + " |")
    lines.append("| spawn 1000 scripted entities ms | " + " | ".join(fmt(stats[t]["spawnMs"]) for t in targets) + " |")
    for key in ("gcHeapBytes", "gcHeapAfterCollectBytes", "peakWorkingSetBytes", "wasmMemoryBytes", "jsHeapUsedBytes"):
        lines.append(f"| {key} MB | " + " | ".join(
            "-" if not stats[t]["memory"].get(key) else f"{stats[t]['memory'][key]['median'] / 1048576:.1f}"
            for t in targets) + " |")
    lines += ["", "| Culture check | expected | " + " | ".join(targets) + " | consistent |",
              "|---|---|" + "---|" * (len(targets) + 1)]
    cell = lambda text: "`" + text.replace("|", "\\|").replace("\r", "\\r").replace("\n", "\\n") + "`"  # noqa: E731
    for row in summary["culture"]:
        lines.append(f"| {row['key']} | {cell(row['expected']) if row['expected'] is not None else '(observed)'} | " +
                     " | ".join(" / ".join(cell(v) for v in row["values"].get(t, ["-"])) for t in targets) +
                     f" | {'yes' if row['consistent'] else 'NO'} |")
    return "\n".join(lines) + "\n"


def main(argv=None) -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work-dir", type=Path, required=True, help="New directory for the project, exports and results.")
    parser.add_argument("--funke", type=Path, default=web_lane.default_funke())
    parser.add_argument("--target", action="append", choices=("desktop", *WEB, *ANDROID),
                        help="Target to measure; repeatable (default: desktop and web).")
    parser.add_argument("--rounds", type=int, default=5, help="Runs per target, alternating the order every round.")
    parser.add_argument("--config", choices=("release", "development"), default="release")
    parser.add_argument("--adapter", choices=("hardware", "software"), default="hardware")
    parser.add_argument("--browser-channel", choices=("chrome", "msedge", "chromium"), default="chrome")
    parser.add_argument("--node-path", type=Path, help="NODE_PATH with playwright or playwright-core.")
    parser.add_argument("--timeout", type=float, default=180, help="Seconds per run.")
    parser.add_argument("--desktop-exe", type=Path, help="Reuse an existing desktop export instead of building one.")
    parser.add_argument("--web-entry", type=Path, help="Reuse an existing Web export (its index.html).")
    parser.add_argument("--serial", help="Android: exact serial from `adb devices`; never chosen implicitly.")
    parser.add_argument("--adb", help="Android: adb to use (default: the SDK the Android builder finds).")
    parser.add_argument("--cooldown", type=float, default=10, help="Android: idle seconds before every run.")
    parser.add_argument("--device-wait", type=float, default=3600,
                        help="Android: seconds to wait while the device is in use, dark or throttling.")
    parser.add_argument("--keep-exports", action="store_true")
    parser.add_argument("--resume", action="store_true",
                        help="Continue in an existing --work-dir: its exports and finished runs are reused.")
    args = parser.parse_args(argv)
    args.target = args.target or ["desktop", "web"]
    if "desktop" in args.target and platform.system() != "Windows" and not args.desktop_exe:
        parser.error("The desktop target is exported for Windows; pass --desktop-exe on other hosts.")
    if any(t in ANDROID for t in args.target) and not args.serial:
        parser.error("The Android targets need --serial.")
    if args.work_dir.exists() and not args.resume:
        parser.error(f"--work-dir must not exist yet: {args.work_dir}")
    try:
        return Bench(args).main()
    except (BenchError, subprocess.TimeoutExpired) as error:
        print(f"MonoBench lane failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
