#!/usr/bin/env python3
"""Run an exported Funke game on an explicitly selected device or real browser."""

from __future__ import annotations

import argparse
import functools
import hashlib
import http.server
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path


ERROR_PATTERN = re.compile(
    r"\[(?:error|critical)\]|FATAL EXCEPTION|Fatal signal|Unhandled exception|Exception in "
    r"|interop mismatch|Failed to initialize the .NET runtime|Aborted\(", re.I)
IDENTIFIER = re.compile(r"[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+")


class UnavailableToolError(RuntimeError):
    pass


def run(command: list[str], *, timeout: float = 30, check: bool = True, **kwargs) -> subprocess.CompletedProcess:
    options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace",
                            timeout=timeout, **options, **kwargs)
    if check and result.returncode:
        raise RuntimeError(f"Command failed ({result.returncode}): {command}\n{result.stdout}\n{result.stderr}")
    return result


def require_tool(name: str) -> str:
    found = shutil.which(name)
    if not found:
        raise UnavailableToolError(f"Required tool is unavailable: {name}")
    return found


def identifier(value: str) -> str:
    if not IDENTIFIER.fullmatch(value):
        raise argparse.ArgumentTypeError("Use a dotted application identifier, for example dev.funke.exportsmoke.")
    return value


def pixel(value: str) -> tuple[float, float, int, int, int]:
    try:
        x, y, red, green, blue = value.split(",")
        result = (float(x), float(y), int(red), int(green), int(blue))
        if not (0 <= result[0] <= 1 and 0 <= result[1] <= 1 and all(0 <= c <= 255 for c in result[2:])):
            raise ValueError()
        return result
    except ValueError as error:
        raise argparse.ArgumentTypeError("Expected normalized x,y and byte RGB: 0.5,0.5,255,0,255") from error


def point(value: str) -> tuple[float, float]:
    try:
        x, y = (float(part) for part in value.split(","))
        if not (0 <= x <= 1 and 0 <= y <= 1):
            raise ValueError()
        return x, y
    except ValueError as error:
        raise argparse.ArgumentTypeError("Expected a normalized point: 0.5,0.25") from error


def artifact_identity(args: argparse.Namespace) -> dict:
    source = {"web": getattr(args, "entry", None), "android": getattr(args, "apk", None),
              "ios": getattr(args, "app", None)}[args.platform].resolve()
    if not source.exists():
        raise FileNotFoundError(source)
    root = source.parent if args.platform == "web" else source
    if args.output.resolve().is_relative_to(root):
        raise ValueError("Evidence output must be outside the exported artifact.")
    # Sort portable path strings: Windows Path ordering otherwise ignores case.
    paths = sorted(root.rglob("*"), key=lambda p: p.relative_to(root).as_posix()) if root.is_dir() else [root]
    files = []
    for path in paths:
        if path.is_symlink():
            raise ValueError(f"Artifact evidence requires regular files, found a link: {path}")
        if not path.is_file():
            continue
        digest = hashlib.sha256()
        with path.open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                digest.update(chunk)
        files.append({"path": path.relative_to(root).as_posix() if root.is_dir() else path.name,
                      "bytes": path.stat().st_size, "sha256": digest.hexdigest()})
    if not files:
        raise ValueError("The exported artifact is empty.")
    inventory = json.dumps(files, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return {"root": str(root), "entry": str(source), "algorithm": "sha256-file-inventory-v1",
            "sha256": hashlib.sha256(inventory).hexdigest(), "files": files}


def evidence_result(args: argparse.Namespace) -> dict:
    target = {"web": {"kind": "browser", "channel": getattr(args, "browser_channel", None),
                      "executable": str(getattr(args, "browser_executable", None)),
                      "arguments": getattr(args, "browser_arg", []),
                      "expectedAdapter": getattr(args, "expect_adapter", "any")},
              "android": {"kind": "device-or-emulator", "serial": getattr(args, "serial", None)},
              "ios": {"kind": "simulator", "udid": getattr(args, "device", None)}}[args.platform]
    return {"formatVersion": 2, "platform": args.platform, "passed": False, "markers": args.expect_log,
            "pixels": args.expect_pixel, "screenshot": "game.png", "target": target,
            "sourceCommit": None, "buildToolchain": None, "qualification": "unverified",
            "evidenceLevels": {
                "unit_mock": {"status": "unverified", "reason": "Builder tests are a separate check."},
                "real_build": {"status": "unverified", "reason": "This harness does not run or attest the compiler."},
                "real_runtime": {"status": "unverified", "reason": "Runtime checks have not completed."},
                "physical_device": {"status": "unverified", "reason": "Physical hardware is not attested by this harness."}}}


def build_provenance(args: argparse.Namespace, artifact: dict) -> dict | None:
    """Bind a trusted build-job receipt to this exact export; never infer a build from pixels."""
    if args.build_evidence is None:
        return None
    raw = args.build_evidence.read_bytes()
    receipt = json.loads(raw)
    if (not isinstance(receipt, dict) or receipt.get("formatVersion") != 1
            or receipt.get("platform") != args.platform
            or receipt.get("sourceCommit") != args.expected_commit
            or receipt.get("artifactSha256") != artifact["sha256"]
            or receipt.get("evidenceLevel") != "real_build" or receipt.get("passed") is not True):
        raise ValueError("Build evidence does not attest this commit, platform and exported artifact.")
    toolchain = receipt.get("buildToolchain")
    if (not isinstance(toolchain, dict) or not toolchain
            or any(not isinstance(k, str) or not k.strip() or not isinstance(v, str) or not v.strip()
                   for k, v in toolchain.items())):
        raise ValueError("Build evidence requires compiler/toolchain names and versions.")
    builder = receipt.get("builder")
    target = builder.get("target") if isinstance(builder, dict) else None
    if target is not None and (not isinstance(target, dict) or target.get("platform") != args.platform):
        raise ValueError("Build evidence names a different build target than this runtime check.")
    if getattr(args, "require_builder_request", False) and (
            not isinstance(builder, dict) or builder.get("mode") != "builder-request" or not target
            or not re.fullmatch(r"[0-9a-f]{64}", str(builder.get("builderSha256", "")))):
        raise ValueError("Build evidence must come from the production platform builder (--builder-request).")
    return {"sourceCommit": args.expected_commit, "buildToolchain": toolchain,
            "receiptSha256": hashlib.sha256(raw).hexdigest(),
            "buildTarget": target, "builder": builder if isinstance(builder, dict) else None}


def check_log(log: str, markers: list[str]) -> bool:
    failure = ERROR_PATTERN.search(log)
    if failure:
        line_start = log.rfind("\n", 0, failure.start()) + 1
        line_end = log.find("\n", failure.end())
        raise RuntimeError("Game reported an error: " + log[line_start:line_end if line_end >= 0 else None])
    return all(marker in log for marker in markers)


def check_pixels(screenshot: Path, probes: list[tuple[float, float, int, int, int]], tolerance: int) -> None:
    from PIL import Image

    with Image.open(screenshot) as source:
        image = source.convert("RGB")
        if image.width < 2 or image.height < 2:
            raise RuntimeError("The game screenshot has no usable render surface.")
        for x, y, *expected in probes:
            actual = image.getpixel((round(x * (image.width - 1)), round(y * (image.height - 1))))
            if any(abs(a - e) > tolerance for a, e in zip(actual, expected)):
                raise RuntimeError(f"Rendered pixel at ({x}, {y}) is {actual}; expected {tuple(expected)} ±{tolerance}.")


SOFTWARE_ADAPTER = re.compile(r"swiftshader|llvmpipe|lavapipe|softpipe|\bwarp\b|basic render|software", re.I)
ENGINE_ADAPTER = re.compile(r"WebGPU initialized .*?adapter='([^']*)' vendor='([^']*)'")


def classify_adapter(info) -> str:
    """software | hardware | unknown | none. A fallback/CPU adapter never counts as hardware."""
    if not isinstance(info, dict):
        return "none"
    text = " ".join(str(info.get(key) or "") for key in ("vendor", "architecture", "device", "description"))
    if info.get("isFallbackAdapter") is True or SOFTWARE_ADAPTER.search(text):
        return "software"
    return "hardware" if str(info.get("vendor") or "").strip() else "unknown"


def record_adapter(output: Path) -> dict:
    """Classify the browser's WebGPU adapter and the one the engine reported; stored in runtime.json."""
    runtime_path = output / "runtime.json"
    runtime = json.loads(runtime_path.read_text(encoding="utf-8")) if runtime_path.is_file() else {}
    log_path = output / "game.log"
    engine = ENGINE_ADAPTER.search(log_path.read_text(encoding="utf-8")) if log_path.is_file() else None
    adapter = {"browser": runtime.get("webgpuAdapter"), "class": classify_adapter(runtime.get("webgpuAdapter")),
               "engine": {"adapter": engine.group(1), "vendor": engine.group(2)} if engine else None}
    adapter["hardwareCompatibilityEvidence"] = adapter["class"] == "hardware"
    if runtime_path.is_file():
        runtime["webgpuAdapterClass"] = adapter["class"]
        runtime_path.write_text(json.dumps(runtime, indent=2), encoding="utf-8")
    return adapter


def check_adapter(adapter: dict, expected: str) -> None:
    browser = adapter.get("browser") or {}
    engine = adapter.get("engine") or {}
    if engine.get("vendor") and browser.get("vendor") and engine["vendor"].lower() != str(browser["vendor"]).lower():
        raise RuntimeError(f"The engine used adapter vendor '{engine['vendor']}', the browser offered "
                           f"'{browser['vendor']}'; the adapter class cannot be attributed.")
    if expected != "any" and adapter["class"] != expected:
        raise RuntimeError(f"Expected a {expected} WebGPU adapter, the browser provided a {adapter['class']} one: "
                           + json.dumps(browser))


class WebHandler(http.server.SimpleHTTPRequestHandler):
    # Reuse connections across the game's parallel asset downloads.
    protocol_version = "HTTP/1.1"
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm"}

    def end_headers(self) -> None:
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def log_message(self, *_args) -> None:
        pass


def web(args: argparse.Namespace, output: Path) -> None:
    entry = args.entry.resolve()
    if not entry.is_file():
        raise FileNotFoundError(entry)
    node = require_tool(args.node)
    handler = functools.partial(WebHandler, directory=str(entry.parent))
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            from urllib.parse import quote

            options = {"url": f"http://127.0.0.1:{server.server_port}/{quote(entry.name)}",
                       "output": str(output), "timeout": args.timeout, "settle": args.settle,
                       "markers": args.expect_log, "allowErrors": args.allow_error,
                       "executable": str(args.browser_executable) if args.browser_executable else None,
                       "channel": args.browser_channel, "headed": args.headed, "reload": args.reload,
                       "browserArgs": args.browser_arg, "width": args.width, "height": args.height}
            result = run([node, str(Path(__file__).with_suffix(".cjs"))], input=json.dumps(options),
                         timeout=(args.timeout + args.settle) * (2 if args.reload else 1) + 30, check=False)
            (output / "browser-driver.log").write_text(result.stdout + result.stderr, encoding="utf-8")
            adapter = record_adapter(output)
            if result.returncode:
                raise RuntimeError("Browser execution failed: " + result.stderr.strip())
            check_adapter(adapter, args.expect_adapter)
            if not check_log((output / "game.log").read_text(encoding="utf-8"), args.expect_log):
                raise RuntimeError("The browser did not report every required script marker.")
        finally:
            server.shutdown()
            thread.join(timeout=5)


# SDLActivity's log line once the game's main() returned (Application.Quit or a finished activity).
ANDROID_MAIN_RETURNED = "Finished main function"
ANDROID_CRASH_EXITS = {"CRASH", "CRASH_NATIVE", "ANR", "SIGNALED", "LOW_MEMORY", "INITIALIZATION_FAILURE",
                       "EXCESSIVE_RESOURCE_USAGE", "DEPENDENCY_DIED"}


def android_device(adb: list[str]) -> dict:
    """Identity of the selected device; the GPU driver line comes from SurfaceFlinger, not from the game."""
    def prop(name: str) -> str:
        return run(adb + ["shell", "getprop", name]).stdout.strip()

    flinger = run(adb + ["shell", "dumpsys", "SurfaceFlinger"], check=False, timeout=30).stdout
    gles = re.search(r"^GLES: (.+)$", flinger, re.M)
    # Newer releases render with Vulkan (SkiaVk/Graphite) and list the device instead of a GLES line.
    vulkan = re.search(r"Vulkan device initialized.*?^\s*Name: (.+?)\s*$.*?^\s*Driver version: (\d+)", flinger, re.M | re.S)
    emulated = bool(prop("ro.kernel.qemu")) or prop("ro.hardware") in ("ranchu", "goldfish", "cutf_cvm")
    return {"adb": run([adb[0], "version"]).stdout.strip(), "serial": adb[-1],
            "manufacturer": prop("ro.product.manufacturer"), "model": prop("ro.product.model"),
            "device": prop("ro.product.device"), "soc": f"{prop('ro.soc.manufacturer')} {prop('ro.soc.model')}".strip(),
            "android": prop("ro.build.version.release"), "sdk": prop("ro.build.version.sdk"),
            "fingerprint": prop("ro.build.fingerprint"), "abis": prop("ro.product.cpu.abilist"),
            "gles": gles.group(1).strip() if gles else None,
            "vulkanDevice": {"name": vulkan.group(1), "driverVersion": int(vulkan.group(2))} if vulkan else None,
            "gpuDriverProperties": {"egl": prop("ro.hardware.egl"), "vulkan": prop("ro.hardware.vulkan")},
            "emulator": emulated}


class AndroidGame:
    """One launched process of the game under test; every wait fails on a crash, restart or engine error."""

    def __init__(self, args: argparse.Namespace, adb: list[str], activity: str, output: Path):
        self.args, self.adb, self.activity, self.output = args, adb, activity, output
        self.pid = ""
        self.log = ""
        self.since = ""
        self.first_since = ""
        self.launches = 0

    def shell(self, *command: str, check: bool = True, timeout: float = 30) -> str:
        return run(self.adb + ["shell", *command], check=check, timeout=timeout).stdout

    def pids(self) -> list[str]:
        return self.shell("pidof", self.args.package, check=False).split()

    def launch(self, previous: str = "") -> None:
        """Start the activity and wait for its process; `previous` is a finished process that may linger."""
        self.since = self.shell("date", "+%s").strip() + ".000"
        self.first_since = self.first_since or self.since
        self.launches += 1
        launched = run(self.adb + ["shell", "am", "start", "-W", "-n", self.activity])
        (self.output / f"launch-{self.launches}.log").write_text(launched.stdout + launched.stderr, encoding="utf-8")
        self.log = ""
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            fresh = [pid for pid in self.pids() if pid != previous]
            if fresh:
                self.pid = fresh[0]
                return
            time.sleep(0.25)
        raise RuntimeError("The exported Android game did not start a process.")

    def read_log(self) -> str:
        if self.pid:
            text = run(self.adb + ["logcat", "-d", "-v", "brief", "-T", self.since, "--pid=" + self.pid]).stdout
            # logcat keeps its buffer after the process ended; never shrink what was already seen.
            if len(text) >= len(self.log):
                self.log = text
            suffix = "" if self.launches == 1 else f"-{self.launches}"
            (self.output / f"game{suffix}.log").write_text(self.log, encoding="utf-8")
        return self.log

    def wait(self, markers: list[str], after: int, what: str, *, alive: bool = True) -> None:
        """Wait until every marker appears in the log after offset `after`, then keep checking for --settle."""
        deadline = time.monotonic() + self.args.timeout
        ready_since = None
        while time.monotonic() < deadline:
            current = self.pids()
            if alive and self.pid not in current:
                self.read_log()
                raise RuntimeError(f"The exported Android game {'restarted' if current else 'exited'} "
                                   f"while waiting for {what}.")
            log = self.read_log()
            check_log(log, [])
            if all(marker in log[after:] for marker in markers):
                ready_since = ready_since or time.monotonic()
                if time.monotonic() - ready_since >= (self.args.settle if alive else 0):
                    return
            time.sleep(0.25)
        raise RuntimeError(f"Timed out waiting for {what}: {markers!r}")

    def screenshot(self, name: str) -> Path:
        options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
        shot = subprocess.run(self.adb + ["exec-out", "screencap", "-p"], capture_output=True, timeout=15, **options)
        if shot.returncode or not shot.stdout.startswith(b"\x89PNG"):
            raise RuntimeError("Android screenshot capture failed.")
        path = self.output / name
        path.write_bytes(shot.stdout)
        return path

    def tap(self, screenshot: Path, x: float, y: float) -> None:
        # Screenshot pixels are display pixels in the current rotation, the same space `input tap` uses.
        from PIL import Image

        with Image.open(screenshot) as image:
            width, height = image.size
        self.shell("input", "tap", str(round(x * (width - 1))), str(round(y * (height - 1))))

    def resumed_activity(self) -> str:
        text = self.shell("dumpsys", "activity", "activities", check=False, timeout=30)
        found = re.search(r"^\s*topResumedActivity=(.*)$", text, re.M) or re.search(r"^\s*ResumedActivity: (.*)$", text, re.M)
        return found.group(1) if found else ""

    def exit_info(self, pid: str) -> dict:
        text = self.shell("dumpsys", "activity", "exit-info", self.args.package, check=False, timeout=30)
        (self.output / "exit-info.txt").write_text(text, encoding="utf-8")
        for record in re.split(r"\n(?=\s*ApplicationExitInfo )", text):
            if re.search(rf"\bpid={pid}\b", record):
                reason = re.search(r"reason=\d+ \((\w+)\)", record)
                status = re.search(r"status=(-?\d+)", record)
                return {"reason": reason.group(1) if reason else None, "status": int(status.group(1)) if status else None}
        return {"reason": None, "status": None}


def android(args: argparse.Namespace, output: Path) -> None:
    if not args.apk.is_file():
        raise FileNotFoundError(args.apk)
    adb = [require_tool(args.adb), "-s", args.serial]
    if run(adb + ["get-state"]).stdout.strip() != "device":
        raise UnavailableToolError("The selected Android device is not authorized and online.")
    runtime = android_device(adb)
    (output / "runtime.json").write_text(json.dumps(runtime, indent=2), encoding="utf-8")
    existing = run(adb + ["shell", "pm", "path", args.package], check=False)
    if "package:" in existing.stdout and not args.replace:
        raise RuntimeError("This package is already installed. Use a dedicated test package or explicitly pass --replace.")
    installed = run(adb + ["install"] + (["-r"] if args.replace else []) + [str(args.apk.resolve())], timeout=120)
    if "Success" not in installed.stdout:
        raise RuntimeError("APK installation did not report Success: " + installed.stdout + installed.stderr)
    activity = run(adb + ["shell", "cmd", "package", "resolve-activity", "--brief", args.package]).stdout.strip().splitlines()[-1]
    if not re.fullmatch(re.escape(args.package) + r"/[A-Za-z0-9_.$]+", activity):
        raise RuntimeError("The APK does not provide a launchable activity for " + args.package)
    package_dump = run(adb + ["shell", "pm", "dump", args.package], check=False, timeout=30).stdout
    abi = re.search(r"primaryCpuAbi=(\S+)", package_dump)
    runtime["packageAbi"] = abi.group(1) if abi else None
    run(adb + ["shell", "am", "force-stop", args.package])
    game = AndroidGame(args, adb, activity, output)
    steps: list[str] = []
    try:
        game.launch()
        game.wait(args.expect_log, 0, "the startup markers")
        steps.append("start")
        game.screenshot("game.png")
        engine = ENGINE_ADAPTER.search(game.log)
        runtime["engineAdapter"] = {"adapter": engine.group(1), "vendor": engine.group(2)} if engine else None

        if args.tap:
            check_pixels(output / "game.png", args.expect_pixel, args.tolerance)
            mark = len(game.log)
            game.tap(output / "game.png", *args.tap)
            game.wait(args.expect_after_tap, mark, "the touch markers")
            # The frame after the script reacted may not be presented yet.
            time.sleep(0.5)
            check_pixels(game.screenshot("game-after-tap.png"), args.expect_pixel_after_tap, args.tolerance)
            steps.append("touch")

        if args.expect_after_resume:
            pid = game.pid
            mark = len(game.log)
            game.shell("input", "keyevent", "KEYCODE_HOME")
            time.sleep(2)
            if pid not in game.pids():
                raise RuntimeError("The game process did not survive being sent to the background.")
            run(adb + ["shell", "am", "start", "-n", activity])
            game.wait(args.expect_after_resume, mark, "the resume markers")
            steps.append("background-foreground")

        quit_pid = ""
        if args.expect_on_exit:
            quit_pid = game.pid
            mark = len(game.log)
            game.shell("input", "keyevent", "KEYCODE_BACK")
            # SDL logs when the game's main() returned; the process itself may stay cached until the OS reclaims
            # it or the next launch ends it (SDLActivity.onCreate exits a process whose main() finished).
            game.wait(args.expect_on_exit + [ANDROID_MAIN_RETURNED], mark, "the exit markers", alive=False)
            deadline = time.monotonic() + args.timeout
            while args.package in game.resumed_activity() and time.monotonic() < deadline:
                time.sleep(0.25)
            if args.package in game.resumed_activity():
                raise RuntimeError("The game's activity stayed in the foreground after main() returned.")
            check_log(game.read_log(), [])
            steps.append("exit")

        if args.expect_after_relaunch:
            game.launch(previous=quit_pid)
            game.wait(args.expect_after_relaunch, 0, "the relaunch markers")
            steps.append("relaunch")
        if quit_pid:
            exit_info = {"reason": None}
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline and quit_pid not in game.pids():
                exit_info = game.exit_info(quit_pid)
                if exit_info["reason"]:
                    break
                time.sleep(0.5)
            runtime["exit"] = exit_info | {"pid": quit_pid}
            if exit_info["reason"] in ANDROID_CRASH_EXITS:
                raise RuntimeError(f"Android recorded the quit game's exit as {exit_info['reason']}.")
            if args.expect_after_relaunch and exit_info["reason"] != "EXIT_SELF":
                raise RuntimeError(f"The quit game process did not exit cleanly on relaunch: {exit_info}")
        crashes = run(adb + ["logcat", "-d", "-b", "crash", "-v", "brief", "-T", game.first_since], check=False).stdout
        if args.package in crashes:
            (output / "crash.log").write_text(crashes, encoding="utf-8")
            raise RuntimeError("The crash buffer recorded a crash of " + args.package)
    finally:
        runtime["steps"] = steps
        (output / "runtime.json").write_text(json.dumps(runtime, indent=2), encoding="utf-8")
        run(adb + ["shell", "am", "force-stop", args.package], check=False)


def ios(args: argparse.Namespace, output: Path) -> None:
    xcrun = require_tool("xcrun")
    info = args.app / "Info.plist"
    if not info.is_file():
        raise FileNotFoundError(info)
    with info.open("rb") as stream:
        if plistlib.load(stream).get("CFBundleIdentifier") != args.bundle_id:
            raise RuntimeError("The app's bundle identifier does not match --bundle-id.")
    devices = json.loads(run([xcrun, "simctl", "list", "devices", "booted", "--json"]).stdout)["devices"]
    if not any(device["udid"] == args.device for group in devices.values() for device in group):
        raise UnavailableToolError("Select an already booted simulator by its exact UDID.")
    runtime = {"xcode": run([xcrun, "xcodebuild", "-version"]).stdout.strip(),
               "simulator": next({"runtime": name, **device} for name, group in devices.items()
                                 for device in group if device["udid"] == args.device)}
    (output / "runtime.json").write_text(json.dumps(runtime, indent=2), encoding="utf-8")
    existing = run([xcrun, "simctl", "get_app_container", args.device, args.bundle_id], check=False)
    if existing.returncode == 0 and not args.replace:
        raise RuntimeError("This app is already installed. Use a dedicated test bundle or explicitly pass --replace.")
    run([xcrun, "simctl", "install", args.device, str(args.app.resolve())], timeout=120)
    log_path = output / "game.log"
    with log_path.open("wb") as log_file:
        process = subprocess.Popen([xcrun, "simctl", "launch", "--terminate-running-process", "--console",
                                    args.device, args.bundle_id], stdout=log_file, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + args.timeout
            ready_since = None
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    raise RuntimeError("The iOS simulator game exited before validation completed.")
                log = log_path.read_text(encoding="utf-8", errors="replace")
                if check_log(log, args.expect_log):
                    ready_since = ready_since or time.monotonic()
                    if time.monotonic() - ready_since >= args.settle:
                        break
                time.sleep(0.25)
            else:
                raise RuntimeError("Timed out waiting for iOS script markers: " + repr(args.expect_log))
            run([xcrun, "simctl", "io", args.device, "screenshot", str(output / "game.png")])
        finally:
            run([xcrun, "simctl", "terminate", args.device, args.bundle_id], check=False)
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=10)


def parse_args(argv=None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="New evidence directory (must not exist).")
    parser.add_argument("--expect-log", action="append", required=True, help="Marker emitted by game code after successful startup; repeatable.")
    parser.add_argument("--expect-pixel", type=pixel, action="append", required=True, help="Render assertion: normalized x,y,R,G,B; repeatable.")
    parser.add_argument("--allow-error", action="append", default=[],
                        help="Web: text of an error line the game is expected to log; such lines do not fail the run. Repeatable.")
    parser.add_argument("--tolerance", type=int, default=12)
    parser.add_argument("--timeout", type=float, default=90)
    parser.add_argument("--settle", type=float, default=2, help="Keep checking for failures after the markers appear.")
    parser.add_argument("--build-evidence", type=Path, help="Trusted real-build job receipt for this export.")
    parser.add_argument("--expected-commit", help="Full source commit from the calling build job, not the receipt.")
    parser.add_argument("--require-builder-request", action="store_true",
                        help="Accept only build evidence from the production platform builder (--builder-request).")
    parser.add_argument("--expect-adapter", choices=("any", "software", "hardware"), default="any",
                        help="Web: require this WebGPU adapter class. A software pass is never hardware evidence.")
    commands = parser.add_subparsers(dest="platform", required=True)
    browser = commands.add_parser("web")
    browser.add_argument("--entry", type=Path, required=True)
    browser.add_argument("--node", default="node")
    browser.add_argument("--browser-executable", type=Path)
    browser.add_argument("--browser-channel", choices=["chrome", "msedge", "chromium"])
    browser.add_argument("--browser-arg", action="append", default=[])
    browser.add_argument("--headed", action="store_true")
    browser.add_argument("--reload", action="store_true", help="After the first pass reload the page, expect the markers and pixels again, then leave it.")
    browser.add_argument("--width", type=int, default=960)
    browser.add_argument("--height", type=int, default=540)
    device = commands.add_parser("android")
    device.add_argument("--apk", type=Path, required=True)
    device.add_argument("--adb", default="adb")
    device.add_argument("--serial", required=True)
    device.add_argument("--package", type=identifier, required=True)
    device.add_argument("--replace", action="store_true")
    device.add_argument("--tap", type=point, help="After startup: tap this normalized display point (x,y).")
    device.add_argument("--expect-after-tap", action="append", default=[], help="Marker the game logs after the tap.")
    device.add_argument("--expect-pixel-after-tap", type=pixel, action="append", default=[],
                        help="Render assertion on a screenshot taken after the tap; repeatable.")
    device.add_argument("--expect-after-resume", action="append", default=[],
                        help="Press Home, bring the game back and require this marker from the same process.")
    device.add_argument("--expect-on-exit", action="append", default=[],
                        help="Press Back and require this marker, a process exit and no crash exit reason.")
    device.add_argument("--expect-after-relaunch", action="append", default=[],
                        help="After the exit step: launch again and require this marker (for example loaded save data).")
    simulator = commands.add_parser("ios")
    simulator.add_argument("--app", type=Path, required=True)
    simulator.add_argument("--device", required=True, help="Exact UDID of an already booted simulator.")
    simulator.add_argument("--bundle-id", type=identifier, required=True)
    simulator.add_argument("--replace", action="store_true")
    args = parser.parse_args(argv)
    if bool(args.build_evidence) != bool(args.expected_commit):
        parser.error("--build-evidence and --expected-commit must be provided together.")
    if args.require_builder_request and not args.build_evidence:
        parser.error("--require-builder-request needs --build-evidence.")
    if args.expect_adapter != "any" and args.platform != "web":
        parser.error("--expect-adapter applies to the web platform only.")
    if args.expected_commit and not re.fullmatch(r"[0-9a-f]{40}", args.expected_commit):
        parser.error("--expected-commit must be a full lowercase Git commit hash.")
    if args.timeout <= 0 or args.settle < 0 or not 0 <= args.tolerance <= 255:
        parser.error("timeout must be positive, settle nonnegative, and tolerance between 0 and 255.")
    if any(not marker.strip() for marker in args.expect_log):
        parser.error("Log markers must not be empty.")
    if args.platform == "web" and (args.width < 2 or args.height < 2):
        parser.error("Browser dimensions must be at least 2 pixels.")
    if args.platform == "android":
        if bool(args.tap) != bool(args.expect_after_tap) or bool(args.tap) != bool(args.expect_pixel_after_tap):
            parser.error("--tap needs --expect-after-tap and --expect-pixel-after-tap, and they need --tap.")
        if args.expect_after_relaunch and not args.expect_on_exit:
            parser.error("--expect-after-relaunch needs the exit step (--expect-on-exit).")
        if any(not marker.strip() for marker in args.expect_after_tap + args.expect_after_resume
               + args.expect_on_exit + args.expect_after_relaunch):
            parser.error("Log markers must not be empty.")
    return args


def main(argv=None) -> int:
    args = parse_args(argv)
    output = args.output.resolve()
    try:
        output.mkdir(parents=True, exist_ok=False)
    except OSError as error:
        print(f"Cannot create a new evidence directory: {error}", file=sys.stderr)
        return 2
    result = evidence_result(args)
    try:
        # Provenance first: a receipt for another export fails even where Pillow is missing.
        result["artifact"] = artifact_identity(args)
        provenance = build_provenance(args, result["artifact"])
        try:
            from PIL import Image  # noqa: F401
        except ImportError as error:
            raise UnavailableToolError("Pixel validation requires Pillow: python -m pip install Pillow") from error
        if provenance is not None:
            result.update(provenance)
            result["evidenceLevels"]["real_build"] = {
                "status": "passed", "reason": "Bound trusted build-job receipt; compiler not rerun by this harness.",
                "receiptSha256": provenance["receiptSha256"]}
        try:
            {"web": web, "android": android, "ios": ios}[args.platform](args, output)
        finally:
            runtime = output / "runtime.json"
            if runtime.is_file():
                if args.platform == "web":
                    result["gpu"] = record_adapter(output)
                result["runtime"] = json.loads(runtime.read_text(encoding="utf-8"))
        check_pixels(output / "game.png", args.expect_pixel, args.tolerance)
        if artifact_identity(args) != result["artifact"]:
            raise RuntimeError("The exported artifact changed during runtime validation.")
        result["passed"] = True
        reason = ("Runtime checks and build provenance verified." if provenance is not None else
                  "Runtime smoke passed, but no trusted build provenance was supplied.")
        gpu_class = (result.get("gpu") or {}).get("class") if args.platform == "web" else None
        if gpu_class and gpu_class != "hardware":
            reason += f" Ran on a {gpu_class} WebGPU adapter: not evidence of hardware GPU compatibility."
        result["evidenceLevels"]["real_runtime"] = {
            "status": "passed" if provenance is not None else "unverified", "reason": reason,
            "artifactSha256": result["artifact"]["sha256"]}
        if gpu_class:
            result["evidenceLevels"]["real_runtime"]["webgpuAdapterClass"] = gpu_class
        device = result.get("runtime") or {}
        if args.platform == "android" and device.get("emulator") is False:
            result["evidenceLevels"]["physical_device"] = {
                "status": "passed", "reason": "Ran on the selected physical device (no emulator properties).",
                "device": f"{device.get('manufacturer')} {device.get('model')} ({device.get('fingerprint')})",
                "steps": device.get("steps"), "artifactSha256": result["artifact"]["sha256"]}
        print(f"Runtime smoke passed{f' on a {gpu_class} WebGPU adapter' if gpu_class else ''}; "
              f"platform qualification remains unverified. Evidence: {output}")
        return 0
    except Exception as error:
        result["error"] = str(error)
        result["evidenceLevels"]["real_runtime"] = {
            "status": "blocked" if isinstance(error, UnavailableToolError) else "failed", "reason": str(error)}
        print(f"Export smoke failed: {error}\nEvidence: {output}", file=sys.stderr)
        return 1
    finally:
        (output / "result.json").write_text(json.dumps(result, indent=2), encoding="utf-8")


if __name__ == "__main__":
    sys.exit(main())
