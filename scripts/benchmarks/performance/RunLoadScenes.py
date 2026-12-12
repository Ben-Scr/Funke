"""PRF-002: three deterministic Runtime load scenes with FunkeBench v1 reports.

Generates a project with three scenes (many sprites, lit static 3D, animated skinned characters) at three
load stages each, runs every stage in its own Runtime process with warmup and several repetitions in
alternating order, validates the visible workload and exports the unchanged FunkeBench CSV plus the v1
metadata sidecar. A run whose scene is empty or misconfigured fails the capture instead of producing a number.
"""
from __future__ import annotations

import argparse
import csv
import datetime as dt
import hashlib
import importlib.util
import json
import math
import os
from pathlib import Path
import re
import shutil
import statistics
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("material_benchmark", ROOT / "scripts/benchmarks/material-batching/Run.py")
common = importlib.util.module_from_spec(spec)
spec.loader.exec_module(common)

FIXTURE_VERSION = 1
STAGES = {"Sprites2D": (1000, 10000, 40000), "Lit3D": (250, 1000, 4000), "Animated3D": (16, 64, 256)}
CUBE_TRIANGLES = 12
WIDTH, HEIGHT = 1280, 720
POINT_LIGHTS = 8
GPU_COUNTERS = {"GPU.QueueSubmits", "GPU.TextureUploadBytes", "GPU.PassRequests", "GPU.PassUnavailable"}
CPU_BOUNDARY = ("work_ms of the opt-in frame trace: main-thread work from frame begin until trace consumption, "
                "including scene update, culling, command recording and queue submission; excludes the wait before "
                "the next frame begins.")
GPU_BOUNDARY = ("Sum of GPU timestamp results published in the frame for every traced pass (2D sprite timer and "
                "GPU.<pass> labels). Results are read asynchronously and may belong to an earlier submitted frame; "
                "presentation, clears without a traced pass and ImGui are excluded. Needs an engine that disables Dawn's "
                "timestamp_quantization (before 2026-12-11 results moved in 65.536 us steps).")
FRAME_BOUNDARY = "interval_ms of the frame trace: begin-to-next-begin wall time with vsync off (Immediate present)."


def stage_id(scene: str, count: int) -> str:
    return f"{scene}-{count}"


def glb_triangles(path: Path) -> int:
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20 + length])
    total = 0
    for mesh in gltf["meshes"]:
        for primitive in mesh["primitives"]:
            if primitive.get("mode", 4) != 4:
                raise ValueError("Only triangle lists are supported")
            accessor = primitive.get("indices")
            count = gltf["accessors"][accessor]["count"] if accessor is not None else \
                gltf["accessors"][primitive["attributes"]["POSITION"]]["count"]
            total += count // 3
    return total


# ---------------------------------------------------------------- project generation

def write_json(path: Path, value) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def grid(count: int, aspect: float):
    cols = math.ceil(math.sqrt(count * aspect))
    rows = math.ceil(count / cols)
    return cols, rows


def lights_3d(uuid) -> list[dict]:
    entities = [{"name": "Sun", "uuid": uuid(), "Transform3D": {"posX": 0, "posY": 20, "posZ": 0, "rotX": -50, "rotY": 30, "rotZ": 0,
                 "scaleX": 1, "scaleY": 1, "scaleZ": 1},
                 "DirectionalLight": {"color": {"r": 1, "g": .97, "b": .9, "a": 1}, "intensity": 1.6,
                                      "ambient": {"r": .2, "g": .2, "b": .24, "a": 1}, "castShadows": True}}]
    for i in range(POINT_LIGHTS):
        angle = 2 * math.pi * i / POINT_LIGHTS
        entities.append({"name": f"Point{i}", "uuid": uuid(),
                         "Transform3D": {"posX": round(14 * math.cos(angle), 4), "posY": 3, "posZ": round(14 * math.sin(angle), 4)},
                         "PointLight": {"colorR": 1, "colorG": .6 + .05 * i, "colorB": .5, "intensity": 3, "range": 14}})
    return entities


def scene_entities(scene: str, count: int) -> list[dict]:
    next_id = iter(range(7_700_000_000_000_000_001, 7_800_000_000_000_000_000))
    uuid = lambda: str(next(next_id))
    entities = []
    if scene == "Sprites2D":
        entities.append({"name": "Camera", "uuid": uuid(), "Transform2D": {}, "Camera2D": {"orthoSize": 5, "zoom": 1}})
        view_w, view_h = 10 * WIDTH / HEIGHT, 10.0
        cols, rows = grid(count, view_w / view_h)
        cell_w, cell_h = view_w / cols, view_h / rows
        for i in range(count):
            x, y = i % cols, i // cols
            entities.append({"name": f"Load{i}", "uuid": uuid(),
                             "Transform2D": {"posX": round(-view_w / 2 + (x + .5) * cell_w, 5), "posY": round(view_h / 2 - (y + .5) * cell_h, 5),
                                             "scaleX": round(cell_w * .9, 5), "scaleY": round(cell_h * .9, 5)},
                             "SpriteRenderer": {"r": 1, "g": 1, "b": 1, "a": .8, "sortOrder": i,
                                                "materialAsset": str(8_100_000_000_000_000_100 + i % 10)}})
    else:
        entities.append({"name": "Camera", "uuid": uuid(),
                         "Transform3D": {"posX": 0, "posY": 34, "posZ": 30, "rotX": -48, "rotY": 0, "rotZ": 0, "scaleX": 1, "scaleY": 1, "scaleZ": 1},
                         "Camera3D": {"projection": 0, "fov": 60, "near": .1, "far": 400, "background": 0}})
        entities.extend(lights_3d(uuid))
        entities.append({"name": "Ground", "uuid": uuid(),
                         "Transform3D": {"posX": 0, "posY": 0, "posZ": 0, "rotX": 0, "rotY": 0, "rotZ": 0, "scaleX": 60, "scaleY": 1, "scaleZ": 60},
                         "MeshRenderer": {"mesh": 2, "color": {"r": .35, "g": .45, "b": .32, "a": 1}, "lit": True, "castShadows": False}})
        cols, rows = grid(count, 1.0)
        spacing = 36.0 / cols
        for i in range(count):
            x, z = i % cols, i // cols
            position = {"posX": round(-18 + (x + .5) * spacing, 4), "posY": 0, "posZ": round(-18 + (z + .5) * spacing, 4)}
            if scene == "Lit3D":
                size = round(spacing * .6, 4)
                position["posY"] = round(size / 2, 4)
                entities.append({"name": f"Load{i}", "uuid": uuid(),
                                 "Transform3D": {**position, "scaleX": size, "scaleY": size, "scaleZ": size},
                                 "MeshRenderer": {"mesh": 0, "lit": True, "castShadows": True,
                                                  "color": {"r": .4 + .05 * (i % 5), "g": .65, "b": .9, "a": 1}}})
            else:
                scale = round(min(1.0, spacing / 2.2), 4)
                position["posY"] = .3
                entities.append({"name": f"Load{i}", "uuid": uuid(),
                                 "Transform3D": {**position, "rotX": 0, "rotY": (i * 37) % 360, "rotZ": 0, "scaleX": scale, "scaleY": scale, "scaleZ": scale},
                                 "SkinnedMeshRenderer": {"model": "7300000000000000501", "color": {"r": .85, "g": .55, "b": .45, "a": 1},
                                                         "lit": True, "castShadows": True, "clip": "Wiggle", "speed": .8,
                                                         "loop": True, "playOnAwake": True, "previewInEditMode": False}})
    return entities


def engine_version() -> str:
    text = (ROOT / "Funke-Engine/src/Core/BuildMetadata.generated.hpp").read_text(encoding="utf-8")
    return re.search(r'#define FNK_VERSION "([^"]+)"', text).group(1)


def prepare_project(project: Path, runtime: Path, model: Path) -> dict:
    project.mkdir(parents=True)
    names = [stage_id(scene, count) for scene, counts in STAGES.items() for count in counts]
    write_json(project / "project.json", {
        "projectFormatVersion": 1, "name": "LoadScenes", "engineVersion": engine_version(), "startupScene": names[0], "lastOpenedScene": names[0],
        "buildWidth": WIDTH, "buildHeight": HEIGHT, "buildFullscreen": False, "buildResizable": False,
        "buildRunInBackground": True, "buildVsync": False, "uiReferenceWidth": WIDTH, "uiReferenceHeight": HEIGHT,
        "modules": ["Funke.2D", "Funke.3D"], "buildScenes": names, "packages": [],
        "profiler": {"enableInRuntime": True, "trackInBackground": True, "samplingHz": 60},
        "splashScreen": {"enabled": False}})
    shutil.copy2(ROOT / "global.json", project / "global.json")
    csproj = (ROOT / "scripts/benchmarks/performance/load-scenes/LoadScenes.csproj")
    shutil.copy2(csproj, project / "LoadScenes.csproj")
    scripts = project / "Assets/Scripts"
    scripts.mkdir(parents=True)
    shutil.copy2(HERE / "load-scenes/LoadBench.cs", scripts / "LoadBench.cs")
    core = project / "Packages/Funke-ScriptCore"
    core.mkdir(parents=True)
    for file in runtime.glob("Funke-ScriptCore.*"):
        shutil.copy2(file, core / file.name)
    shader = project / "Assets/Materials/Probe.wgsl"
    shader.parent.mkdir(parents=True)
    shader.write_text("// @name Load probe\n// @target Sprite2D\n// @blend Alpha\n// @property vec4 tint = (0.25, 0.75, 0.5, 1)\n"
                      "fn surface(in: SurfaceInput) -> SurfaceOutput { var out: SurfaceOutput; out.color = material.tint * in.texColor * in.color; return out; }\n",
                      encoding="utf-8")
    write_json(Path(str(shader) + ".meta"), {"AssetGUID": "8100000000000000001", "kind": "Shader"})
    for i in range(10):
        material = project / f"Assets/Materials/Material{i}.material"
        write_json(material, {"type": "Material", "version": 1, "shader": "8100000000000000001",
                              "properties": {"tint": [round(.2 + i * .06, 3), .7, .3, 1]}})
        write_json(Path(str(material) + ".meta"), {"AssetGUID": str(8_100_000_000_000_000_100 + i), "kind": "Material"})
    meshes = project / "Assets/Meshes"
    meshes.mkdir(parents=True)
    shutil.copy2(model, meshes / "Worm.glb")
    write_json(meshes / "Worm.glb.meta", {"AssetGUID": "7300000000000000501", "uuid": "7300000000000000501", "kind": "Mesh"})
    for index, name in enumerate(names):
        scene, count = name.rsplit("-", 1)
        path = project / f"Assets/Scenes/{name}.scene"
        write_json(path, {"version": 1, "name": name, "systems": ["LoadBench"], "entities": scene_entities(scene, int(count))})
        write_json(Path(str(path) + ".meta"), {"AssetGUID": str(8_300_000_000_000_000_001 + index), "kind": "Scene"})
    with (project / "build.log").open("w", encoding="utf-8") as log:
        result = subprocess.run(["dotnet", "build", str(project / "LoadScenes.csproj"), "-c", "Release", "-nologo"],
                                stdout=log, stderr=subprocess.STDOUT, timeout=300)
    if result.returncode:
        raise RuntimeError(f"Fixture script build failed; see {project / 'build.log'}")
    return {str(f.relative_to(project)).replace("\\", "/"): common.digest(f) for f in sorted(project.rglob("*"))
            if f.is_file() and not any(part in ("obj", ".funke") for part in f.relative_to(project).parts) and f.name != "build.log"}


def tree_fingerprint(root: Path) -> str:
    digest = hashlib.sha256()
    for file in sorted(f for f in root.rglob("*") if f.is_file()):
        digest.update(str(file.relative_to(root)).replace("\\", "/").encode() + b"\0" + bytes.fromhex(common.digest(file)))
    return digest.hexdigest()


def project_fingerprint(inputs: dict) -> str:
    """Sources only: the compiled script DLL embeds its output path, so it is hashed separately (projectInputs)."""
    sources = {name: sha for name, sha in inputs.items() if not name.startswith("bin/")}
    return hashlib.sha256(json.dumps(sources, sort_keys=True).encode()).hexdigest()


def freeze_runtime(source: Path, target: Path, assets_cache: Path) -> tuple[dict, str]:
    """Copy the player binaries; FunkeAssets is frozen once per content hash and linked, to spare disk space."""
    target.mkdir(parents=True)
    for file in source.iterdir():
        if file.is_file() and (file.suffix.lower() in (".dll", ".json") or file.name == "Funke-Runtime.exe"):
            shutil.copy2(file, target / file.name)
    fingerprint = tree_fingerprint(source / "FunkeAssets")
    frozen = assets_cache / fingerprint[:16]
    if not frozen.exists():
        shutil.copytree(source / "FunkeAssets", frozen.with_suffix(".partial"))
        frozen.with_suffix(".partial").rename(frozen)
    if tree_fingerprint(frozen) != fingerprint:
        raise RuntimeError(f"Frozen FunkeAssets {frozen} does not match its fingerprint")
    subprocess.run(["cmd", "/c", "mklink", "/J", str(target / "FunkeAssets"), str(frozen)], check=True, capture_output=True)
    return {f.name: common.digest(f) for f in sorted(target.iterdir()) if f.is_file()}, fingerprint


# ---------------------------------------------------------------- one run

def run_stage(native: Path, project: Path, out: Path, scene: str, count: int, warmup: int, frames: int, timeout: int) -> dict:
    out.mkdir(parents=True, exist_ok=False)
    end = warmup + frames
    shot = end + 5
    env = os.environ.copy()
    env.update(FUNKE_FRAME_TRACE=str(out / "frames.csv"), FUNKE_FRAME_TRACE_FRAMES=str(end + 1),
               FUNKE_LOADBENCH_SCENE=scene, FUNKE_LOADBENCH_COUNT=str(count), FUNKE_LOADBENCH_END_FRAME=str(end),
               FUNKE_LOADBENCH_OUTPUT=str(out))
    command = [str(native / "Funke-Runtime.exe"), f"--project={project}", f"--scene={stage_id(scene, count)}",
               "--background", "--mute", f"--quit-at={shot + 10}f", "--prefs-profile=prf002-loadscenes",
               f"--screenshot-dir={out}", f"--screenshot-at={shot}f"]
    context = {"scene": scene, "count": count, "warmupFrames": warmup, "measuredFrames": frames, "command": command,
               "environment": {k: v for k, v in env.items() if k.startswith("FUNKE_")},
               "startedAt": dt.datetime.now(dt.timezone.utc).isoformat(), "timeoutSeconds": timeout}
    started = time.perf_counter()
    with (out / "process.log").open("w", encoding="utf-8", errors="replace") as log:
        try:
            result = subprocess.run(command, cwd=native, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=timeout)
            context["exitCode"] = result.returncode
        except subprocess.TimeoutExpired:
            context["timedOut"] = True
    context["wallDurationSeconds"] = time.perf_counter() - started
    common.write_json(out / "context.json", context)
    return context


def screenshot_spread(path: Path) -> float | None:
    try:
        from PIL import Image, ImageStat
    except ImportError:
        return None
    with Image.open(path) as image:
        return max(ImageStat.Stat(image.convert("L")).stddev)


def validate_run(out: Path, context: dict, expected: dict) -> tuple[list[dict], dict, list[str]]:
    """Return measured rows, checks and the list of problems. Any problem fails the capture."""
    problems = []
    if context.get("timedOut"):
        problems.append("process timed out")
    elif context.get("exitCode") != 0:
        problems.append(f"exit code {context.get('exitCode')}")
    log = (out / "process.log").read_text(encoding="utf-8", errors="replace") if (out / "process.log").exists() else ""
    errors = [line for line in log.splitlines() if "[error]" in line.lower() or "[critical]" in line.lower()]
    if errors:
        problems.append("log errors: " + " | ".join(errors[:3]))
    checks = json.loads((out / "checks.json").read_text(encoding="utf-8-sig")) if (out / "checks.json").exists() else {}
    if not checks:
        problems.append("fixture wrote no checkpoint (scene system missing or run ended early)")
    else:
        if checks.get("scene") != expected["scene"] or checks.get("instances") != expected["count"]:
            problems.append(f"enabled instances {checks.get('instances')} != expected {expected['count']}")
        if (checks.get("width"), checks.get("height")) != (WIDTH, HEIGHT):
            problems.append(f"presentation size {checks.get('width')}x{checks.get('height')}")
        if expected["scene"] != "Sprites2D":
            if checks.get("pointLights") != POINT_LIGHTS or checks.get("shadowQuality") != "Medium":
                problems.append("light or shadow configuration differs")
        # Scene triangles after culling: every instance plus the two-triangle ground (3D) must be drawn.
        want = expected["count"] * expected["trianglesPerInstance"] + (0 if expected["scene"] == "Sprites2D" else 2)
        if checks.get("triangles") != want:
            problems.append(f"drawn triangles {checks.get('triangles')} != {want}: instances culled, missing or extra")
        if expected["scene"] == "Animated3D" and checks.get("animationsPlaying") != expected["count"]:
            problems.append(f"playing animations {checks.get('animationsPlaying')} != {expected['count']}")
    rows = []
    if (out / "frames.csv").exists():
        with (out / "frames.csv").open(newline="", encoding="utf-8") as file:
            rows = [r for r in csv.DictReader(file) if r["interval_ms"]]
    warmup, frames = expected["warmup"], expected["frames"]
    measured = [r for r in rows if warmup < int(r["frame"]) <= warmup + frames]
    if len(measured) != frames:
        problems.append(f"{len(measured)} measured trace rows instead of {frames}")
    if expected["scene"] == "Sprites2D":
        drawn = {float(r.get("Rendered Sprites.sum") or 0) for r in measured}
        if drawn != {float(expected["count"])}:
            problems.append(f"rendered sprites per frame {sorted(drawn)[:3]} != {expected['count']}")
    elif measured:
        drawn = {float(r.get("Triangles.sum") or 0) for r in measured}
        if len(drawn) != 1:
            problems.append(f"drawn triangles vary inside the window: {sorted(drawn)[:3]}")
    shots = sorted(out.glob("*.png"))
    if not shots:
        problems.append("no screenshot")
    else:
        spread = screenshot_spread(shots[0])
        if spread is not None and spread < 2:
            problems.append(f"screenshot is uniform (stddev {spread:.2f})")
    return measured, checks, problems


def gpu_sample(row: dict, labels: list[str]) -> float | None:
    if not labels:
        return None
    return sum(float(row.get(f"{label}.sum") or 0) for label in labels)


def gpu_labels(rows: list[dict]) -> list[str]:
    labels = []
    for key in rows[0] if rows else ():
        if key.endswith(".sum"):
            name = key[:-4]
            if (name == "GPU" or name.startswith("GPU.")) and name not in GPU_COUNTERS and any(float(r.get(f"{name}.calls") or 0) for r in rows):
                labels.append(name)
    return labels


def limit(frame: float, gpu: float | None, present: float | None) -> str:
    """work_ms includes the present call, so the GPU timestamps and the SwapBuffers wait decide the limit."""
    if gpu is None or present is None:
        return "unknown (no GPU timestamps)"
    if gpu >= .85 * frame or present >= .5 * frame:
        return "GPU / presentation"
    if gpu <= .5 * frame and present <= .25 * frame:
        return "CPU (main thread)"
    return "mixed"


# ---------------------------------------------------------------- export

def adapter(log: str) -> tuple[str | None, str | None]:
    match = re.search(r"adapter='([^']+)'.*?backend=(\w+)", log)
    return (" ".join(match.group(1).split()), match.group(2)) if match else (None, None)


def export(output: Path, context: dict) -> dict:
    runs, csv_rows, unavailable, failures = [], [], {}, []
    host = dict(context["host"])
    candidates = host.pop("gpuCandidates", [])
    gpu_name = backend = None
    engine_version = None
    for index, run in enumerate(context["runs"]):
        out = output / run["dir"]
        log = (out / "process.log").read_text(encoding="utf-8", errors="replace")
        gpu_name, backend = adapter(log) if adapter(log)[0] else (gpu_name, backend)
        version = re.search(r"Funke Engine (\S+)", log)
        engine_version = version.group(1) if version else engine_version
        measured, checks, problems = validate_run(out, run["context"], run["expected"])
        if problems:
            failures.append({"run": run["runId"], "problems": problems})
            continue
        labels = gpu_labels(measured)
        samples = out / f"{run['runId']}.samples.csv"
        with samples.open("w", newline="", encoding="utf-8") as file:
            writer = csv.writer(file)
            writer.writerow(["sample", "frame", "frame_ms", "cpu_ms", "gpu_ms"])
            for i, row in enumerate(measured):
                gpu = gpu_sample(row, labels)
                writer.writerow([i, row["frame"], row["interval_ms"], row["work_ms"], "" if gpu is None else repr(gpu)])
        frame = common.distribution([float(r["interval_ms"]) for r in measured], FRAME_BOUNDARY)
        cpu = common.distribution([float(r["work_ms"]) for r in measured], CPU_BOUNDARY)
        gpu = common.distribution([gpu_sample(r, labels) for r in measured], GPU_BOUNDARY + " Labels: " + ", ".join(labels)) if labels else None
        present = common.distribution([float(r.get("SwapBuffers.sum") or 0) for r in measured],
                                      "SwapBuffers scope: the present call including any wait for a free swapchain image") \
            if any(float(r.get("SwapBuffers.calls") or 0) for r in measured) else None
        if gpu is None:
            unavailable[f"runs[{len(runs)}].timings.gpu"] = "No GPU timestamp results were published"
        scene, count = run["expected"]["scene"], run["expected"]["count"]
        rel = lambda p: str(p.relative_to(output)).replace("\\", "/")
        entry = {
            "csvRow": len(runs), "runId": run["runId"], "repeat": run["repeat"], "order": index,
            "startedAt": run["context"]["startedAt"], "wallDurationSeconds": run["context"]["wallDurationSeconds"],
            "workload": {"projectSourceFingerprint": project_fingerprint(context["projectInputs"]), "scene": stage_id(scene, count),
                         "sceneSha256": context["projectInputs"][f"Assets/Scenes/{stage_id(scene, count)}.scene"],
                         "configuration": {"fixtureVersion": FIXTURE_VERSION, "scene": scene, "instances": count,
                                           "layout": "regular grid filling the same view; all instances on screen",
                                           "materials": 10 if scene == "Sprites2D" else 1,
                                           "pointLights": 0 if scene == "Sprites2D" else POINT_LIGHTS,
                                           "directionalShadows": None if scene == "Sprites2D" else "Medium",
                                           "animation": "Wiggle loop, AlwaysAnimate" if scene == "Animated3D" else None,
                                           "modelSha256": context["modelSha256"] if scene == "Animated3D" else None},
                         "seed": None, "entities": count, "materials": 10 if scene == "Sprites2D" else 1,
                         "lights": 0 if scene == "Sprites2D" else POINT_LIGHTS + 1,
                         "bones": context["modelBones"] * count if scene == "Animated3D" else None,
                         "visibleEntities": count},
            "presentation": {"widthPixels": checks["width"], "heightPixels": checks["height"], "vsync": False,
                             "targetFps": 10000, "renderScale": 1, "windowMode": "windowed, background (not focused)"},
            "warmup": {"iterations": run["expected"]["warmup"], "seconds": None},
            "timings": {"cpuWork": cpu, "gpu": gpu, "frameInterval": frame, "setup": None, "commandRecording": None, "commandPlayback": None},
            "memory": {"native": {"bytes": checks["privateCommitBytes"], "statistic": "sample at the last measured frame",
                                  "source": "DebugStats.ProcessPrivateCommitBytes", "meaning": "process private commit (Windows), not GPU memory"},
                       "managed": {"bytes": checks["managedHeapBytes"], "statistic": "sample at the last measured frame",
                                   "source": "GC.GetTotalMemory(false)", "meaning": "live managed heap estimate"},
                       "gpu": None},
            "memoryExtra": {"workingSetBytes": checks["workingSetBytes"], "textureEstimateBytes": checks["textureMemoryBytes"],
                            "managedAllocatedInRunBytes": checks["managedAllocatedInRunBytes"], "gcPauseInRunMs": checks["gcPauseInRunMs"]},
            "visibility": {"triangles": checks["triangles"], "shadowTriangles": checks["shadowTriangles"],
                           "animationsPlaying": checks["animationsPlaying"], "screenshot": rel(sorted(out.glob("*.png"))[0])},
            "timingsExtra": {"presentCall": present},
            "limit": limit(frame["median"], gpu["median"] if gpu else None, present["median"] if present else None),
            "rawSamples": [{"file": rel(samples), "sha256": common.digest(samples), "timingScope": scope, "unit": "ms"}
                           for scope in ("frameInterval", "cpuWork", "gpu")][:3 if gpu else 2],
            "frameTrace": {"file": rel(out / "frames.csv"), "sha256": common.digest(out / "frames.csv")},
        }
        unavailable.setdefault("runs[].timings.setup", "Scene load is not part of the steady window; the frame trace starts after startup")
        unavailable.setdefault("runs[].timings.commandRecording", "Not separated by the Runtime frame trace")
        unavailable.setdefault("runs[].memory.gpu", "No device-memory query; textureEstimateBytes in memoryExtra is a pixel-storage estimate")
        unavailable.setdefault("runs[].warmup.seconds", "Warmup is frame-count based")
        runs.append(entry)
        csv_rows.append({"timestamp": entry["startedAt"], "benchmark": f"PRF002.{scene}", "entities": count, "jobs": "false",
                         "animate": "true" if scene == "Animated3D" else "false", "samples": frame["count"],
                         "mean_ms": f"{frame['mean']:.6f}", "median_ms": f"{frame['median']:.6f}", "p95_ms": f"{frame['p95']:.6f}",
                         "min_ms": f"{frame['min']:.6f}", "max_ms": f"{frame['max']:.6f}", "fps": f"{1000 / frame['mean']:.3f}",
                         "entities_per_second": 0, "setup_ms": 0, "recording_mean_ms": 0, "playback_mean_ms": 0, "workers": 0,
                         "width": checks["width"], "height": checks["height"], "vsync": "false", "target_fps": 10000,
                         "engine": f"Funke {engine_version}", "engine_configuration": "Release", "scripts_configuration": "Release",
                         "graphics_api": f"WebGPU/{backend}", "renderer": gpu_name, "warmup_iterations": run["expected"]["warmup"],
                         "warmup_seconds": 0, "requested_seconds": 0, "captured_seconds": f"{sum(float(r['interval_ms']) for r in measured) / 1000:.6f}",
                         "timing_scope": "Runtime frame interval, vsync off; P99, CPU work and GPU passes in metadata"})
    with (output / "results.csv").open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=common.HEADER)
        writer.writeheader()
        writer.writerows(csv_rows)
    host.update(gpu=gpu_name, graphicsBackend=backend, gpuDriver=None)
    normalize = lambda value: " ".join((value or "").lower().split())
    drivers = [g["DriverVersion"] for g in candidates if normalize(g["Name"]) == normalize(gpu_name)]
    if len(drivers) == 1:
        host["gpuDriver"] = drivers[0]
    else:
        unavailable["host.gpuDriver"] = "Adapter name did not match exactly one Win32_VideoController entry"
    manifest = context.get("buildManifest")
    build = {key: context["source"][key] for key in ("engineCommit", "dirty", "sourceFingerprint")}
    build.update(engineVersion=engine_version, nativeConfiguration="Release", managedConfiguration="Release",
                 moduleProfile="Runtime player, Funke.2D + Funke.3D, profiler compiled in, no packages",
                 compiler="MSVC v143 (VS2022)", architecture="x64", binaries=context["binaries"],
                 funkeAssetsFingerprint=context.get("funkeAssetsFingerprint"))
    complete = not failures and bool(manifest)
    if manifest:
        build.update(engineCommit=manifest["source"]["engineCommit"], dirty=manifest["source"]["dirty"],
                     sourceFingerprint=manifest["source"]["sourceFingerprint"], buildManifest=context["buildManifestFile"])
    else:
        unavailable["build.sourceFingerprint"] = "No build-time manifest; capture-time checkout identity does not identify the compiled binaries"
    metadata = {"schemaVersion": 1, "status": "complete" if complete else "incomplete",
                "csv": {"file": "results.csv", "sha256": common.digest(output / "results.csv")},
                "build": build, "host": host, "packages": [], "runs": runs, "unavailable": unavailable,
                "capture": {"fixtureVersion": FIXTURE_VERSION, "repeats": context["repeats"], "order": context["order"],
                            "failures": failures, "conditions": context.get("conditions")}}
    common.write_json(output / "results.metadata.json", metadata)
    return metadata


def report(output: Path, metadata: dict) -> None:
    groups = {}
    for run in metadata["runs"]:
        groups.setdefault(run["workload"]["scene"], []).append(run)
    lines = ["# PRF-002 load scenes", "",
             f"Status **{metadata['status']}**; host {metadata['host']['cpu']}, {metadata['host']['gpu']} "
             f"(driver {metadata['host']['gpuDriver']}, {metadata['host']['graphicsBackend']}), {metadata['host']['osVersion']}.",
             f"Build {metadata['build']['engineCommit'][:10]} dirty={metadata['build']['dirty']}.", "",
             "Medians of the per-repetition medians; ranges show the slowest/fastest repetition. Memory at the last measured frame.", "",
             "| Stage | Reps | Frame median ms (range) | P95 / P99 ms | CPU work ms | Present ms | GPU ms | Limit | Private MB | Managed MB |",
             "|---|---:|---|---|---:|---:|---:|---|---:|---:|"]
    for name, runs in groups.items():
        med = lambda scope, key="median": statistics.median(r["timings"][scope][key] for r in runs) if all(r["timings"][scope] for r in runs) else None
        frames = [r["timings"]["frameInterval"]["median"] for r in runs]
        gpu = med("gpu")
        limits = sorted({r["limit"] for r in runs})
        lines.append(f"| {name} | {len(runs)} | {med('frameInterval'):.3f} ({min(frames):.3f}–{max(frames):.3f}) | "
                     f"{med('frameInterval', 'p95'):.3f} / {med('frameInterval', 'p99'):.3f} | {med('cpuWork'):.3f} | "
                     f"{statistics.median(r['timingsExtra']['presentCall']['median'] for r in runs):.3f} | "
                     f"{'n/a' if gpu is None else f'{gpu:.3f}'} | {', '.join(limits)} | "
                     f"{statistics.median(r['memory']['native']['bytes'] for r in runs) / 2**20:.1f} | "
                     f"{statistics.median(r['memory']['managed']['bytes'] for r in runs) / 2**20:.1f} |")
    failures = metadata["capture"]["failures"]
    if failures:
        lines += ["", "## Failed runs", ""] + [f"- {f['run']}: {'; '.join(f['problems'])}" for f in failures]
    (output / "report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, default=ROOT / "bin/Release-windows-x86_64/Funke-Runtime")
    parser.add_argument("--model", type=Path, required=True, help="Animated GLB with a 'Wiggle' clip (the archived Worm.glb)")
    parser.add_argument("--build-manifest", type=Path, help="build.json from CaptureBuild.py for the Runtime and engine DLL")
    parser.add_argument("--assets-cache", type=Path, default=ROOT / "bin-int/_agent/prf002-funkeassets",
                        help="Shared frozen FunkeAssets copies, one per content hash")
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--warmup", type=int, default=120)
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--scene", choices=tuple(STAGES), action="append", help="Restrict to these scenes")
    parser.add_argument("--conditions", help="Free-text capture conditions recorded in the sidecar")
    parser.add_argument("--export-only", action="store_true", help="Revalidate and export an existing capture")
    args = parser.parse_args()
    output = args.output.resolve()
    if args.export_only:
        context = json.loads((output / "capture.json").read_text(encoding="utf-8"))
        metadata = export(output, context)
        report(output, metadata)
        print(metadata["status"])
        return 0 if metadata["status"] == "complete" else 1
    if args.repeats < 1 or args.frames < 30 or args.warmup < 1:
        parser.error("Need at least one repeat, 30 measured frames and one warmup frame")
    output.mkdir(parents=True, exist_ok=False)
    model = args.model.resolve()
    context = {"fixtureVersion": FIXTURE_VERSION, "source": common.identity(), "host": common.host_info(),
               "repeats": args.repeats, "warmup": args.warmup, "frames": args.frames, "conditions": args.conditions,
               "modelSha256": common.digest(model), "modelTriangles": glb_triangles(model)}
    gltf_len = struct.unpack_from("<I", model.read_bytes(), 12)[0]
    gltf = json.loads(model.read_bytes()[20:20 + gltf_len])
    context["modelBones"] = len(gltf["skins"][0]["joints"]) if gltf.get("skins") else 0
    context["binaries"], context["funkeAssetsFingerprint"] = freeze_runtime(args.runtime.resolve(), output / "native", args.assets_cache.resolve())
    if args.build_manifest:
        manifest = json.loads(args.build_manifest.read_text(encoding="utf-8-sig"))
        if manifest.get("status") != "complete":
            raise SystemExit("Build manifest is incomplete")
        # Later builds by others may have replaced the outputs: run the binaries the manifest froze.
        for name in manifest["binaries"]:
            shutil.copy2(args.build_manifest.parent / "binaries" / name, output / "native" / name)
        context["binaries"] = {f.name: common.digest(f) for f in sorted((output / "native").iterdir()) if f.is_file()}
        for name, sha in manifest["binaries"].items():
            if context["binaries"].get(name) != sha:
                raise SystemExit(f"Frozen {name} does not match the build manifest")
        context["buildManifest"] = manifest
        shutil.copy2(args.build_manifest, output / "build.json")
        context["buildManifestFile"] = {"file": "build.json", "sha256": common.digest(output / "build.json")}
    context["projectInputs"] = prepare_project(output / "project", output / "native", model)
    context["projectFingerprint"] = project_fingerprint(context["projectInputs"])
    stages = [(scene, count) for scene in (args.scene or STAGES) for count in STAGES[scene]]
    context["order"], context["runs"] = [], []
    common.write_json(output / "capture.json", context)
    for repeat in range(args.repeats):
        order = stages if repeat % 2 == 0 else list(reversed(stages))
        for scene, count in order:
            run_id = f"{stage_id(scene, count)}-r{repeat + 1}"
            expected = {"scene": scene, "count": count, "warmup": args.warmup, "frames": args.frames,
                        "trianglesPerInstance": {"Sprites2D": 2, "Lit3D": CUBE_TRIANGLES}.get(scene, context["modelTriangles"])}
            run_context = run_stage(output / "native", output / "project", output / "runs" / run_id, scene, count,
                                    args.warmup, args.frames, args.timeout)
            context["order"].append(run_id)
            context["runs"].append({"runId": run_id, "repeat": repeat + 1, "dir": f"runs/{run_id}",
                                    "expected": expected, "context": run_context})
            common.write_json(output / "capture.json", context)
            print(run_id, "exit", run_context.get("exitCode"), f"{run_context['wallDurationSeconds']:.1f}s", flush=True)
    context["binariesAfter"] = {f.name: common.digest(f) for f in sorted((output / "native").iterdir()) if f.is_file()}
    if context["binariesAfter"] != context["binaries"]:
        context["conditions"] = (context.get("conditions") or "") + " Frozen binaries changed during capture."
    common.write_json(output / "capture.json", context)
    metadata = export(output, context)
    report(output, metadata)
    print(output / "report.md", metadata["status"], len(metadata["capture"]["failures"]), "failed runs")
    return 0 if metadata["status"] == "complete" else 1


if __name__ == "__main__":
    sys.exit(main())
