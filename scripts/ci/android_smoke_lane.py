#!/usr/bin/env python3
"""QAL-014: export Tests/AndroidSmoke as a real APK and run it on an explicitly selected Android device.

Builds real Development APKs of the versioned fixture with `funke build --platform Android --development` and runs
scripts/ci/platform_export_smoke.py on them:

  pass                                        must pass: start, C# updates, PNG texture and audio asset loaded,
                                              silent one-shot playing, touch (marker turns cyan), Home + resume in
                                              the same process, Back -> Application.Quit with a non-crash exit
                                              reason, relaunch that loads the PlayerPrefs value and file the first
                                              run saved
  physics-on, physics-off                     must pass (PM-24): the C# physics calls of the web lane's probe with
                                              Funke.Physics2D/3D, and as documented no-ops in an APK without them
  wrong-pixel, missing-marker, script-exception   must fail

--build-evidence (QAL-023) stages the "ok" export's build request instead of building it through funke, runs the
production Android builder on it through build_export_evidence.py --builder-request (clean checkout required,
--source-root, for example a detached worktree with the vendor patches applied), and adds bound-pass,
foreign-artifact, wrong-commit, wrong-target, command-receipt and mock-receipt cases: only the APK the receipt names,
at the expected commit, from the production builder, passes. The rejected receipts fail before anything is
installed.

The test package (com.funkesmoke.androidsmoke) is uninstalled before each case so every run starts without save
data, and uninstalled again at the end. Never point --serial at a device whose data matters for that package.

Needs funke (scripts/dev/Build.ps1 CLI), the Android toolchain the builder finds (SDK, NDK, JDK 17+, CMake),
adb, Python with Pillow, and an authorized arm64 device.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FIXTURE = REPO / "Tests" / "AndroidSmoke"
SMOKE = REPO / "scripts" / "ci" / "platform_export_smoke.py"
EVIDENCE = REPO / "scripts" / "ci" / "build_export_evidence.py"
STAGE_ENV = "FUNKE_PLATFORM_STAGE_REQUEST"
PHYSICS_PROBE = REPO / "Tests" / "WebSmoke" / "Variants" / "Physics" / "PhysicsProbe.cs"
THROWER = REPO / "Tests" / "WebSmoke" / "Variants" / "ScriptException" / "Thrower.cs"
PACKAGE = "com.funkesmoke.androidsmoke"

# Camera2D orthoSize 5 shows 10 world units vertically in either orientation: world y=+2.5 is at 25 % of the
# height, y=-2.5 at 75 %. The centre stays background. Both markers are 3 units wide around x=0.
MAGENTA = "0.5,0.25,255,0,255"
CYAN = "0.5,0.25,0,255,255"
GREEN = "0.5,0.75,0,255,0"
PIXELS = ["--expect-pixel", MAGENTA, "--expect-pixel", GREEN]
READY = ["--expect-log", "ANDROIDSMOKE ready run=1 save=fresh frames=30 texture=8x8 audio=playing platform=Android"]
LIFECYCLE = ["--tap", "0.5,0.25", "--expect-after-tap", "ANDROIDSMOKE touch phase=", "--expect-pixel-after-tap", CYAN,
             "--expect-pixel-after-tap", GREEN,
             "--expect-after-resume", "ANDROIDSMOKE paused run=1",
             "--expect-after-resume", "ANDROIDSMOKE resumed run=1 updates=30",
             "--expect-on-exit", "ANDROIDSMOKE back pressed", "--expect-on-exit", "ANDROIDSMOKE quit run=1",
             "--expect-after-relaunch", "ANDROIDSMOKE ready run=2 save=ok frames=30 texture=8x8 audio=playing"]

# One contract for both platforms.
sys.path.insert(0, str(REPO / "scripts" / "ci"))
from web_smoke_lane import PHYSICS_OFF, PHYSICS_OFF_ERRORS, PHYSICS_ON  # noqa: E402


class LaneError(RuntimeError):
    pass


def run(command: list, *, env: dict | None = None, timeout: float = 3600, log: Path | None = None) -> subprocess.CompletedProcess:
    options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, encoding="utf-8",
                            errors="replace", env=env, timeout=timeout, **options)
    if log:
        with log.open("a", encoding="utf-8") as stream:
            stream.write(f"$ {' '.join(map(str, command))}\n{result.stdout}{result.stderr}\n[exit {result.returncode}]\n")
    return result


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode("utf-8"))


def git_in(root: Path, *args: str) -> str:
    result = run(["git", "-C", root, *args])
    return result.stdout.strip() if result.returncode == 0 else ""


def git(*args: str) -> str:
    return git_in(REPO, *args)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def resolve_toolchain(root: Path):
    """The AndroidToolchain the builder in `root` resolves (SDK, NDK, JDK, build-tools, platform, Ninja)."""
    sys.path[:0] = [str(root / "scripts" / "platform"), str(root / "platforms" / "Funke.Platform.Android" / "Builder")]
    import android_toolchain  # noqa: E402

    found, issues = android_toolchain.resolve()
    if not found:
        raise LaneError("Android toolchain incomplete: " + "; ".join(i["message"] for i in issues))
    return found


def receipt_tools(root: Path) -> tuple[list[str], dict]:
    """name=executable for build_export_evidence.py (every compiler and packager the production builder runs), and
    the environment that runs them with the builder's JDK: d8 and apksigner otherwise start the first java on PATH."""
    found = resolve_toolchain(root)
    from funke_platform_sdk import find_cmake  # noqa: E402

    exe = ".exe" if os.name == "nt" else ""
    script = ".bat" if os.name == "nt" else ""
    clang = next(iter(sorted((found.ndk / "toolchains" / "llvm" / "prebuilt").glob(f"*/bin/clang{exe}"))), None)
    ninja = found.ninja or (Path(shutil.which("ninja")) if shutil.which("ninja") else None)
    if not clang or not ninja:
        raise LaneError(f"NDK clang or Ninja not found (clang {clang}, ninja {ninja})")
    return [f"clang={clang}", f"cmake={find_cmake(root)}", f"ninja={ninja}", f"javac={found.jdk / 'bin' / ('javac' + exe)}",
            f"d8={found.build_tools / ('d8' + script)}", f"apksigner={found.build_tools / ('apksigner' + script)}",
            f"python={sys.executable}"], \
        {**os.environ, "JAVA_HOME": str(found.jdk),
         "PATH": os.pathsep.join([str(found.jdk / "bin"), os.environ.get("PATH", "")])}


def toolchain() -> dict:
    """SDK, NDK, build-tools and JDK the Android builder resolves, with their versions."""
    found = resolve_toolchain(REPO)

    def revision(folder: Path) -> str | None:
        properties = folder / "source.properties"
        match = re.search(r"^Pkg\.Revision\s*=\s*(\S+)", properties.read_text(encoding="utf-8"), re.M) \
            if properties.is_file() else None
        return match.group(1) if match else None

    java = found.jdk / "bin" / ("java.exe" if os.name == "nt" else "java")
    jdk = run([java, "-version"], timeout=60)
    return {"sdk": str(found.sdk), "ndk": str(found.ndk), "ndkRevision": revision(found.ndk),
            "buildTools": found.build_tools.name, "platform": found.platform_jar.parent.name,
            "jdk": str(found.jdk), "jdkVersion": (jdk.stderr or jdk.stdout).splitlines()[0] if (jdk.stderr or jdk.stdout) else None}


class Lane:
    def __init__(self, args: argparse.Namespace):
        self.args = args
        self.work = args.work_dir.resolve()
        self.log = self.work / "lane.log"
        self.funke = args.funke.resolve()
        self.adb: list[str] = []

    def funke_cmd(self, *arguments: str, env: dict | None = None, check: bool = True) -> subprocess.CompletedProcess:
        result = run([self.funke, *arguments], env=env, log=self.log)
        if check and result.returncode:
            tail = "\n".join((result.stdout + result.stderr).splitlines()[-20:])
            raise LaneError(f"funke {arguments[0]} failed ({result.returncode}):\n{tail}")
        return result

    def edit_scene(self, project: Path, old: str, new: str) -> None:
        scene = project / "Assets" / "Scenes" / "SampleScene.scene"
        text = scene.read_text(encoding="utf-8")
        if text.count(old) != 1:
            raise LaneError(f"SampleScene.scene no longer holds exactly one {old.strip()!r}")
        write(scene, text.replace(old, new))

    def scene_add_script(self, project: Path, script: str) -> None:
        probe = '{ "className": "AndroidProbe", "type": "Managed" }'
        self.edit_scene(project, probe + " ]", probe + ', { "className": "%s", "type": "Managed" } ]' % script)

    def project(self, variant: str) -> Path:
        parent = self.work / "projects" / variant
        parent.mkdir(parents=True)
        self.funke_cmd("create", "AndroidSmoke", "--path", str(parent), "--no-git", "--no-register", "--no-compile")
        project = parent / "AndroidSmoke"
        shutil.copytree(FIXTURE / "Assets", project / "Assets", dirs_exist_ok=True)
        write(project / "BuildProfiles" / "Android.build", '{\n  "name": "Android",\n  "platform": "Android",\n  "renderBackend": "Vulkan"\n}\n')
        data = json.loads((project / "project.json").read_text(encoding="utf-8"))
        data["buildCompany"] = "FunkeSmoke"  # application id com.funkesmoke.androidsmoke
        write(project / "project.json", json.dumps(data, indent=2) + "\n")
        if variant == "exception":
            shutil.copy2(THROWER, project / "Assets" / "Scripts")
            self.scene_add_script(project, "Thrower")
        elif variant.startswith("physics-"):
            shutil.copy2(PHYSICS_PROBE, project / "Assets" / "Scripts")
            self.scene_add_script(project, "PhysicsProbe")
            if variant == "physics-on":
                for module in ("Funke.Physics2D", "Funke.Physics3D"):
                    self.funke_cmd("package", "add", module, "--project", str(project))
                # Tells the probe to build its 3D floor; the physics-off project has no Funke.3D.
                self.edit_scene(project, '  "entities": [\n', '  "entities": [\n    { "name": "Physics3DWanted", '
                                '"Transform2D": { "posX": 60, "posY": 60, "rotation": 0, "scaleX": 1, "scaleY": 1 } },\n')
        return project

    def export(self, variant: str) -> Path:
        project = self.project(variant)
        output = self.work / "exports" / variant
        print(f"Exporting {variant} ...", flush=True)
        self.funke_cmd("build", "--project", str(project), "--platform", "Android", "--development", "--output", str(output))
        apks = sorted(output.rglob("*.apk"))
        if len(apks) != 1:
            raise LaneError(f"{variant}: expected one APK in {output}, found {len(apks)}")
        return apks[0]

    def bound_export(self) -> tuple[Path, Path, str]:
        """QAL-023: stage the ok export's request, then build it with the production builder under evidence."""
        project = self.project("ok")
        staged = self.work / "staged" / "ok"
        print("Staging the ok build request ...", flush=True)
        result = self.funke_cmd("build", "--project", str(project), "--platform", "Android", "--development",
                                "--output", str(self.work / "exports" / "ok-staging"),
                                env={**os.environ, STAGE_ENV: str(staged)}, check=False)
        request = staged / "request.json"
        if not request.is_file():
            raise LaneError(f"funke build did not stage a request (exit {result.returncode}); see {self.log}")
        data = json.loads(request.read_text(encoding="utf-8"))
        if self.args.source_root != REPO:
            self.script_core_from_source_root(Path(data["contentDir"]))
        data["engineRoot"] = str(self.args.source_root)
        data["outputDir"] = str(self.work / "exports" / "ok")
        write(request, json.dumps(data, indent=2, ensure_ascii=False) + "\n")
        artifact = Path(data["outputDir"]) / (re.sub(r"[^A-Za-z0-9._-]", "_", data.get("appName") or data["projectName"]) + ".apk")
        proof = self.work / "build-proof"
        tools, env = receipt_tools(self.args.source_root)
        print("Building ok with the production Android builder under build_export_evidence.py ...", flush=True)
        built = run([sys.executable, EVIDENCE, "--platform", "android", "--source-root", self.args.source_root,
                     "--expected-commit", self.args.expected_commit, "--artifact", artifact, "--output", proof,
                     *[item for tool in tools for item in ("--tool", tool)],
                     "--builder-request", request], env=env, timeout=7200, log=self.log)
        receipt = proof / "build-evidence.json"
        if built.returncode or not receipt.is_file():
            detail = json.loads(receipt.read_text(encoding="utf-8")).get("error") if receipt.is_file() else built.stderr
            raise LaneError(f"Bound build failed: {detail}")
        return artifact, receipt, json.loads(receipt.read_text(encoding="utf-8"))["artifactSha256"]

    def script_core_from_source_root(self, content: Path) -> None:
        """funke stages ScriptCore from its own checkout; the bound build's engine needs the source root's, or the
        runtime refuses the mixed interop layout."""
        out = self.work / "scriptcore"
        print(f"Building Funke-ScriptCore from {self.args.source_root} for the staged content ...", flush=True)
        built = run(["dotnet", "build", self.args.source_root / "Funke-ScriptCore" / "Funke-ScriptCore.csproj",
                     "-c", "Release", "-p:Platform=x64", "--nologo", "-v", "q", f"-p:OutputPath={out}{os.sep}",
                     f"-p:IntermediateOutputPath={self.work / 'scriptcore-obj'}{os.sep}"], log=self.log)
        staged = sorted(content.rglob("Funke-ScriptCore.dll"))
        if built.returncode or not (out / "Funke-ScriptCore.dll").is_file() or not staged:
            raise LaneError(f"Funke-ScriptCore from {self.args.source_root} could not replace the staged one; see {self.log}")
        for path in staged:
            shutil.copy2(out / "Funke-ScriptCore.dll", path)

    def uninstall(self) -> None:
        run(self.adb + ["uninstall", PACKAGE], timeout=60, log=self.log)

    def wait_for_idle_device(self, limit: float = 900) -> None:
        """A shared test device: wait while another app (another lane's test) is in front instead of fighting it."""
        deadline = time.time() + limit
        while True:
            activities = run(self.adb + ["shell", "dumpsys", "activity", "activities"], timeout=60).stdout
            top = re.search(r"(?:topResumedActivity|mResumedActivity)[=:]\s*\S*\{[^}]*?\s([\w.]+)/", activities)
            if not top or "launcher" in top.group(1).lower() or top.group(1) == PACKAGE:
                return
            if time.time() > deadline:
                raise LaneError(f"{top.group(1)} stayed in front of {self.args.serial}; the device is busy (blocked)")
            print(f"Device busy: {top.group(1)} is in front; waiting ...", flush=True)
            time.sleep(15)

    def cases(self, apks: dict, bound: tuple | None = None) -> dict:
        device = ["android", "--adb", self.adb[0], "--serial", self.args.serial, "--package", PACKAGE]
        cases = {
            "pass": (0, ["--timeout", "60"] + READY + PIXELS + device + ["--apk", str(apks["ok"])] + LIFECYCLE),
            "wrong-pixel": (1, READY + ["--expect-pixel", "0.5,0.25,0,255,0"] + device + ["--apk", str(apks["ok"])]),
            "missing-marker": (1, ["--timeout", "25", "--expect-log", "ANDROIDSMOKE never"] + PIXELS
                               + device + ["--apk", str(apks["ok"])]),
            "script-exception": (1, ["--timeout", "40"] + READY + PIXELS + device + ["--apk", str(apks["exception"])]),
        }
        for name, lines, errors in (("physics-on", PHYSICS_ON, []), ("physics-off", PHYSICS_OFF, PHYSICS_OFF_ERRORS)):
            if name not in apks:
                continue
            cases[name] = (0, ["--timeout", "90"] + READY + [a for line in lines for a in ("--expect-log", line)]
                           + [a for text in errors for a in ("--allow-error", text)] + PIXELS + device
                           + ["--apk", str(apks[name])])
        if bound:
            artifact, receipt, _ = bound
            commit = self.args.expected_commit
            other_commit = ("0" if commit[0] != "0" else "1") + commit[1:]
            proof = ["--build-evidence", str(receipt), "--expected-commit", commit, "--require-builder-request"]
            fake = self.work / "receipts"
            fake.mkdir(exist_ok=True)
            data = json.loads(receipt.read_text(encoding="utf-8"))
            receipts = {
                "command": data | {"builder": {"mode": "command"}},
                "target": data | {"builder": data["builder"] | {"target": data["builder"]["target"] | {"platform": "web"}}},
                "mock": data | {"evidenceLevel": "unit_mock"},  # what a builder unit test with substituted compilers attests
            }
            for name, value in receipts.items():
                write(fake / f"{name}.json", json.dumps(value, indent=2))
            ok = ["--apk", str(artifact)]
            cases.update({
                "bound-pass": (0, proof + ["--timeout", "60"] + READY + PIXELS + device + ok + LIFECYCLE),
                # The ok APK's receipt presented for another real APK: rejected before anything is installed.
                "foreign-artifact": (1, proof + READY + PIXELS + device + ["--apk", str(apks["exception"])]),
                "wrong-commit": (1, ["--build-evidence", str(receipt), "--expected-commit", other_commit,
                                     "--require-builder-request"] + READY + PIXELS + device + ok),
                "wrong-target": (1, ["--build-evidence", str(fake / "target.json"), "--expected-commit", commit]
                                 + READY + PIXELS + device + ok),
                "command-receipt": (1, ["--build-evidence", str(fake / "command.json"), "--expected-commit", commit,
                                        "--require-builder-request"] + READY + PIXELS + device + ok),
                "mock-receipt": (1, ["--build-evidence", str(fake / "mock.json"), "--expected-commit", commit,
                                     "--require-builder-request"] + READY + PIXELS + device + ok),
            })
        if self.args.case:
            unknown = set(self.args.case) - set(cases)
            if unknown:
                raise LaneError("Unknown case(s): " + ", ".join(sorted(unknown)))
            cases = {name: value for name, value in cases.items() if name in self.args.case}
        return cases

    def main(self) -> int:
        self.work.mkdir(parents=True)
        started = time.time()
        tools = toolchain()
        # The adb of the SDK the builder uses, unless one is given.
        adb = self.args.adb or str(Path(tools["sdk"]) / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb"))
        self.adb = [adb, "-s", self.args.serial]
        tools["adb"] = run([adb, "version"], timeout=30).stdout.splitlines()[:2]
        state = run(self.adb + ["get-state"], timeout=30)
        if state.stdout.strip() != "device":
            raise LaneError(f"Device {self.args.serial} is not online and authorized: {state.stdout}{state.stderr}")
        wanted = set(self.args.case or [])
        apks = {name: Path("not-built") for name in ("ok", "exception", "physics-on", "physics-off")}
        bound = None
        if self.args.build_evidence:
            bound = self.bound_export()
            apks["ok"] = bound[0]
        elif not wanted or wanted - {"script-exception", "physics-on", "physics-off"}:
            apks["ok"] = self.export("ok")
        if not wanted or wanted & {"script-exception", "foreign-artifact"}:
            apks["exception"] = self.export("exception")
        for name in ("physics-on", "physics-off"):
            if not wanted or name in wanted:
                apks[name] = self.export(name)
        results = []
        try:
            for name, (expected, arguments) in self.cases(apks, bound).items():
                self.wait_for_idle_device()
                self.uninstall()
                out = self.work / "runs" / name
                completed = run([sys.executable, SMOKE, "--output", out, *arguments], timeout=900, log=self.log)
                result_path = out / "result.json"
                result = json.loads(result_path.read_text(encoding="utf-8")) if result_path.is_file() else {}
                runtime = result.get("runtime") or {}
                levels = result.get("evidenceLevels") or {}
                row = {"case": name, "expectedExit": expected, "exit": completed.returncode,
                       "asExpected": completed.returncode == expected, "error": result.get("error"),
                       "artifactSha256": (result.get("artifact") or {}).get("sha256"),
                       "steps": runtime.get("steps"), "exit_info": runtime.get("exit"),
                       "engineAdapter": runtime.get("engineAdapter"),
                       "physicalDevice": levels.get("physical_device", {}).get("status"),
                       "realRuntime": levels.get("real_runtime", {}).get("status"),
                       "realBuild": levels.get("real_build", {}).get("status"),
                       "sourceCommit": result.get("sourceCommit"), "builder": result.get("builder")}
                results.append(row)
                detail = re.sub(r"\s+", " ", row["error"] or "passed")[:140]
                print(f"{'ok  ' if row['asExpected'] else 'FAIL'} {name:<18} exit {completed.returncode}  {detail}", flush=True)
        finally:
            self.uninstall()
        device = {}
        for row in results:
            path = self.work / "runs" / row["case"] / "result.json"
            if path.is_file():
                device = json.loads(path.read_text(encoding="utf-8")).get("runtime") or device
                if device:
                    break
        summary = {
            "task": "QAL-014", "date": time.strftime("%Y-%m-%d"), "seconds": round(time.time() - started),
            "sourceCommit": git("rev-parse", "HEAD"), "workingTreeDirty": bool(git("status", "--porcelain")),
            "toolchain": tools,
            "device": {key: device.get(key) for key in ("manufacturer", "model", "device", "soc", "android", "sdk",
                                                         "fingerprint", "abis", "packageAbi", "gles", "vulkanDevice",
                                                         "gpuDriverProperties", "engineAdapter", "emulator")},
            "apks": {name: {"path": str(path), "bytes": path.stat().st_size, "sha256": sha256(path)}
                     for name, path in apks.items() if path.is_file()},
            "boundBuild": {"sourceRoot": str(self.args.source_root), "expectedCommit": self.args.expected_commit,
                           "receipt": str(bound[1]), "artifactSha256": bound[2],
                           "buildToolchain": json.loads(bound[1].read_text(encoding="utf-8")).get("buildToolchain")}
                          if bound else None,
            "cases": results, "passed": all(r["asExpected"] for r in results),
        }
        write(self.work / "summary.json", json.dumps(summary, indent=2) + "\n")
        print(f"Summary: {self.work / 'summary.json'} ({sum(r['asExpected'] for r in results)}/{len(results)} as expected)")
        return 0 if summary["passed"] else 1


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work-dir", type=Path, required=True, help="New directory for projects, APKs and evidence.")
    parser.add_argument("--serial", required=True, help="Exact serial from `adb devices`; never chosen implicitly.")
    parser.add_argument("--adb", help="adb to use (default: platform-tools of the SDK the Android builder finds).")
    parser.add_argument("--funke", type=Path, default=REPO / "bin" / "Release-windows-x86_64" / "Funke-CLI" / "funke.exe")
    parser.add_argument("--case", action="append", help="Run only this case; repeatable.")
    parser.add_argument("--build-evidence", action="store_true",
                        help="QAL-023: build the ok APK with the production builder under build_export_evidence.py.")
    parser.add_argument("--source-root", type=Path, default=REPO, help="Clean checkout the bound build uses.")
    parser.add_argument("--expected-commit", help="Full commit of --source-root (default: its HEAD).")
    args = parser.parse_args(argv)
    if args.work_dir.exists():
        parser.error(f"--work-dir must not exist yet: {args.work_dir}")
    if not args.funke.is_file():
        parser.error(f"funke not found: {args.funke} (scripts/dev/Build.ps1 CLI)")
    args.source_root = args.source_root.resolve()
    args.expected_commit = args.expected_commit or git_in(args.source_root, "rev-parse", "HEAD")
    if args.build_evidence and not re.fullmatch(r"[0-9a-f]{40}", args.expected_commit or ""):
        parser.error("--build-evidence needs a full commit (--expected-commit or a Git checkout).")
    try:
        return Lane(args).main()
    except LaneError as error:
        print(f"Android smoke lane failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
