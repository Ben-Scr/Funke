#!/usr/bin/env python3
"""QAL-018/QAL-023/PM-24: export Tests/WebSmoke for the Web for real and run it in a browser.

Builds real Web exports of the versioned fixture with `funke build --platform Web --development` and runs
scripts/ci/platform_export_smoke.py on them in headless Chrome/Edge/Chromium:

  pass, async-loading, physics-off, physics-on         must pass (pass also reloads the page, then leaves it)
  wrong-pixel, missing-marker, broken-artifact, no-webgpu, script-exception, no-script-runtime,
  adapter-mismatch                                      must fail

--adapter software forces Chrome's SwiftShader WebGPU adapter (no GPU needed; the CI lane) and requires every
passing case to report a software adapter; --adapter hardware requires a hardware adapter (the separate
release check). A software pass is recorded as such and never as hardware compatibility evidence.

--build-evidence (QAL-023) stages the "ok" export's build request instead of building it through funke, runs
the production Web builder on it through build_export_evidence.py --builder-request (clean checkout required),
and adds bound-pass, foreign-artifact, wrong-commit, wrong-target, command-receipt and mock-receipt cases: only
the export the receipt names, at the expected commit, from the production builder, passes. A --source-root other
than this checkout builds with its own platform cache (--bound-platform-cache): Emscripten wipes a cache that
another SDK path last used.

The physics cases (PM-24) export the probe with and without Funke.Physics2D/3D and compare the C# physics
results and the out-parameters the native bindings wrote with the module contract.

Needs funke (scripts/dev/Build.ps1 CLI), the Web platform (.NET 11 + wasm-tools, Ninja, CMake), Node with
playwright-core on NODE_PATH, Python with Pillow, and a Chromium-based browser.
"""

from __future__ import annotations

import argparse
import contextlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FIXTURE = REPO / "Tests" / "WebSmoke"
SMOKE = REPO / "scripts" / "ci" / "platform_export_smoke.py"
EVIDENCE = REPO / "scripts" / "ci" / "build_export_evidence.py"
STAGE_ENV = "FUNKE_PLATFORM_STAGE_REQUEST"

# Linux Chrome needs ANGLE on Vulkan to composite the SwiftShader canvas in headless screenshots.
# Keep the existing surface setting on other hosts, where forcing Vulkan can hide the adapter.
SOFTWARE_ARGS = ["--enable-unsafe-webgpu", "--enable-features=Vulkan", "--use-vulkan=swiftshader",
                 "--use-webgpu-adapter=swiftshader", "--enable-unsafe-swiftshader",
                 "--use-angle=vulkan" if platform.system() == "Linux" else "--disable-vulkan-surface"]
HARDWARE_ARGS = {"Linux": ["--enable-unsafe-webgpu", "--enable-features=Vulkan"]}
NO_WEBGPU_ARGS = ["--disable-features=WebGPU,Vulkan", "--disable-gpu"]

MARKER = ["--expect-log", "WEBSMOKE ready frames=60 texts=3"]
PIXELS = ["--expect-pixel", "0.16,0.85,255,0,255", "--expect-pixel", "0.5,0.05,27,27,27"]

# PM-24 contract (Engine-Modules.md): without the module every call is a no-op that returns empty values and
# zero-initialises its out-parameters, and the first call per module logs one error naming the module.
PHYSICS_OFF = [
    "WEBPHYS2D add=rb=null,box=null gravity=0.00,0.00 ray=miss:-:0.00 overlapAll=0 overlap=- fell=no velocity=none",
    "WEBPHYS3D gravity=0.00,0.00,0.00 ray=miss:-:0.00 sphere=False",
    "WEBPHYSRAW gravity2d=0.00,0.00 ray2d=0:0:0.00,0.00,0.00,0.00,0.00 velocity2d=0.00,0.00 "
    "gravity3d=0.00,0.00,0.00 ray3d=0:0:0.00,0.00,0.00,0.00,0.00,0.00,0.00",
    "WEBPHYS done",
]
PHYSICS_OFF_ERRORS = ["A script used the Funke.Physics2D API, but this build was compiled without the Funke.Physics2D module",
                      "A script used the Funke.Physics3D API, but this build was compiled without the Funke.Physics3D module"]
PHYSICS_ON = [
    "WEBPHYS2D add=rb=ok,box=ok gravity=0.00,-9.80 ray=hit:PhysGround:9.50 overlapAll=1 overlap=PhysGround fell=yes velocity=falling",
    "WEBPHYS3D gravity=0.00,-9.81,0.00 ray=hit:PhysGround3D:9.50 sphere=True",
    "WEBPHYSRAW gravity2d=0.00,-9.80 ray2d=1:entity:40.00,-19.50,0.00,1.00,9.50",
    "gravity3d=0.00,-9.81,0.00 ray3d=1:entity:40.00,-19.50,0.00,0.00,1.00,0.00,9.50",
    "WEBPHYS done",
]


class LaneError(RuntimeError):
    pass


def run(command: list[str], *, env: dict | None = None, timeout: float = 3600, log: Path | None = None,
        cwd: Path | None = None) -> subprocess.CompletedProcess:
    options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, encoding="utf-8",
                            errors="replace", env=env, timeout=timeout, cwd=cwd, **options)
    if log:
        with log.open("a", encoding="utf-8") as stream:
            stream.write(f"$ {' '.join(map(str, command))}\n{result.stdout}{result.stderr}\n[exit {result.returncode}]\n")
    return result


def default_funke() -> Path:
    system = platform.system()
    folder = {"Windows": "windows", "Linux": "linux", "Darwin": "macosx"}.get(system, system.lower())
    machine = "ARM64" if platform.machine().lower() in ("arm64", "aarch64") else "x86_64"
    exe = "funke.exe" if system == "Windows" else "funke"
    return REPO / "bin" / f"Release-{folder}-{machine}" / "Funke-CLI" / exe


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode("utf-8"))


def replace_in(path: Path, old: str, new: str) -> None:
    text = path.read_text(encoding="utf-8")
    if old not in text:
        raise LaneError(f"{path.name}: '{old}' not found")
    path.write_bytes(text.replace(old, new).encode("utf-8"))


class Lane:
    def __init__(self, args: argparse.Namespace):
        self.args = args
        self.work = args.work_dir.resolve()
        self.log = self.work / "lane.log"
        self.funke = args.funke.resolve()

    def funke_cmd(self, *arguments: str, env: dict | None = None, check: bool = True) -> subprocess.CompletedProcess:
        result = run([self.funke, *arguments], env=env, log=self.log)
        if check and result.returncode:
            tail = "\n".join((result.stdout + result.stderr).splitlines()[-20:])
            raise LaneError(f"funke {arguments[0]} failed ({result.returncode}):\n{tail}")
        return result

    def scene_add_script(self, project: Path, script: str) -> None:
        replace_in(project / "Assets" / "Scenes" / "SampleScene.scene", '{ "className": "WebProbe", "type": "Managed" } ]',
                   '{ "className": "WebProbe", "type": "Managed" }, { "className": "%s", "type": "Managed" } ]' % script)

    def project(self, variant: str) -> Path:
        parent = self.work / "projects" / variant
        parent.mkdir(parents=True)
        self.funke_cmd("create", "WebSmoke", "--path", str(parent), "--no-git", "--no-register", "--no-compile")
        project = parent / "WebSmoke"
        shutil.copytree(FIXTURE / "Assets", project / "Assets", dirs_exist_ok=True)
        fonts = project / "Assets" / "Fonts"
        fonts.mkdir(parents=True, exist_ok=True)
        shutil.copy2(REPO / "Funke-Runtime" / "FunkeAssets" / "Fonts" / "Rubik-Variable.ttf", fonts / "Rubik.ttf")
        write(fonts / "Rubik.ttf.meta", '{ "AssetGUID": "7500000000000000301", "uuid": "7500000000000000301", "kind": "Font" }')
        write(project / "BuildProfiles" / "Web.build", '{\n  "name": "Web",\n  "platform": "Web"\n}\n')
        if variant == "exception":
            shutil.copy2(FIXTURE / "Variants" / "ScriptException" / "Thrower.cs", project / "Assets" / "Scripts")
            self.scene_add_script(project, "Thrower")
        elif variant == "loading":
            self.loading_variant(project)
        elif variant in ("rendering", "native-rendering", "comparison"):
            self.rendering_variant(project, native=variant == "native-rendering")
            if variant == "comparison":
                self.comparison_scenes(project)
        elif variant == "no-runtime":
            # The builder looks for <name>.csproj: renamed, it finds none and links no script runtime.
            replace_in(project / "project.json", '"name": "WebSmoke"', '"name": "WebSmokeNoRuntime"')
        elif variant.startswith("physics-"):
            shutil.copy2(FIXTURE / "Variants" / "Physics" / "PhysicsProbe.cs", project / "Assets" / "Scripts")
            self.scene_add_script(project, "PhysicsProbe")
            if variant == "physics-on":
                for module in ("Funke.Physics2D", "Funke.Physics3D"):
                    self.funke_cmd("package", "add", module, "--project", str(project))
                # Tells the probe to build its 3D floor; the physics-off project has no Funke.3D.
                replace_in(project / "Assets" / "Scenes" / "SampleScene.scene", '  "entities": [\n',
                           '  "entities": [\n    { "name": "Physics3DWanted", "Transform2D": { "posX": 60, "posY": 60, '
                           '"rotation": 0, "scaleX": 1, "scaleY": 1 } },\n')
        return project

    def rendering_variant(self, project: Path, *, native: bool) -> None:
        source = FIXTURE / "Variants" / ("NativeRendering" if native else "Rendering")
        assets = project / "Assets"
        shutil.copy2(source / "SampleScene.scene", assets / "Scenes" / "SampleScene.scene")
        if native:
            for script in assets.rglob("*.cs"):
                script.unlink()  # Keep the generated test project on the native Web player.
            shutil.copy2(source / "WebSceneProbe.cpp", assets / "Scripts")
            files = ("Shaders/Moved.wgsl", "Materials/Moved.material", "Materials/Wall.material", "Models/face.glb")
        else:
            shutil.copy2(source / "WebRenderingProbe.cs", assets / "Scripts")
            files = ("Shaders/Write.wgsl", "Shaders/Read.wgsl", "Materials/Output.material", "Shaders/Limits.wgsl")
        models = REPO / "Tests" / "Funke-Engine-Tests" / "fixtures" / "models"
        for guid, name in enumerate(files, start=7500000000000000601 if native else 7500000000000000501):
            target = assets / name
            target.parent.mkdir(exist_ok=True)
            shutil.copy2((models if target.suffix == ".glb" else source) / target.name, target)
            kind = {".material": "Material", ".wgsl": "Shader", ".glb": "Mesh"}[target.suffix]
            write(Path(str(target) + ".meta"), json.dumps({"AssetGUID": str(guid), "uuid": str(guid), "kind": kind}))
        data = json.loads((project / "project.json").read_text(encoding="utf-8"))
        data["modules"] = ["Funke.2D", "Funke.3D"]
        if not native:
            data["modules"].append("Funke.Scripting.CSharp")
        data["splashScreen"] = {"enabled": False}
        write(project / "project.json", json.dumps(data, indent=2) + "\n")

    def comparison_scenes(self, project: Path) -> None:
        source = FIXTURE / "Variants" / "Comparison"
        assets = project / "Assets"
        kinds = {".wgsl": "Shader", ".material": "Material", ".scene": "Scene"}
        settings = project / "project.json"
        data = json.loads(settings.read_text(encoding="utf-8"))
        for name, guid in json.loads((source / "guids.json").read_text(encoding="utf-8")).items():
            path = assets / name
            shutil.copy2(source / name, path)
            write(Path(str(path) + ".meta"), json.dumps({"AssetGUID": guid, "uuid": guid, "kind": kinds[path.suffix]}))
            if path.suffix == ".scene":
                data["buildScenes"].append(path.stem)
        shutil.copy2(source / "Scenes/Water.lightprobes", assets / "Scenes")
        write(settings, json.dumps(data, indent=2) + "\n")
        # All comparison cases use the same content manifest and change one browser response at a time.
        write(project / "BuildProfiles/Web.build", json.dumps({
            "name": "Web", "platform": "Web", "platformOptions": {"onDemandAssets": "false"}
        }))

    def loading_variant(self, project: Path) -> None:
        # EDT-024: asynchronous loading without threads. A 300-entity scene, a second scene and a texture to load.
        shutil.copy2(FIXTURE / "Variants" / "AsyncLoading" / "LoadProbe.cs", project / "Assets" / "Scripts")
        self.scene_add_script(project, "LoadProbe")
        textures = project / "Assets" / "Textures"
        textures.mkdir(parents=True, exist_ok=True)
        shutil.copy2(REPO / "Funke-Runtime" / "FunkeAssets" / "Textures" / "icon_256.png", textures / "Probe.png")
        write(textures / "Probe.png.meta", '{ "AssetGUID": "7500000000000000401", "uuid": "7500000000000000401", "kind": "Texture" }')
        guid = 7500000000000000410
        for name, count in (("Big", 300), ("Other", 3)):
            entities = [f'    {{ "name": "{name}_{i}", "Transform2D": {{ "posX": {(i % 20) - 10}, "posY": 30, "rotation": 0, '
                        f'"scaleX": 0.2, "scaleY": 0.2 }}, "SpriteRenderer": {{ "textureAsset": "7500000000000000401", '
                        f'"sortOrder": 0, "sortLayer": 0, "r": 1, "g": 1, "b": 1, "a": 1 }} }}' for i in range(count)]
            scene = project / "Assets" / "Scenes" / f"{name}.scene"
            write(scene, '{\n  "version": 1,\n  "name": "%s",\n  "systems": [],\n  "entities": [\n%s\n  ]\n}\n'
                  % (name, ",\n".join(entities)))
            write(scene.with_name(scene.name + ".meta"), f'{{ "AssetGUID": "{guid}", "uuid": "{guid}", "kind": "Scene" }}')
            guid += 1
        data = json.loads((project / "project.json").read_text(encoding="utf-8"))
        data["buildScenes"] = ["SampleScene", "Big", "Other"]
        write(project / "project.json", json.dumps(data, indent=2) + "\n")

    def export(self, variant: str) -> Path:
        project = self.project(variant)
        output = self.work / "exports" / variant
        print(f"Exporting {variant} ...", flush=True)
        self.funke_cmd("build", "--project", str(project), "--platform", "Web", "--development", "--output", str(output))
        entries = sorted(output.rglob("index.html"))
        if len(entries) != 1:
            raise LaneError(f"{variant}: expected one index.html in {output}, found {len(entries)}")
        return entries[0]

    def bound_export(self) -> tuple[Path, Path, str]:
        """QAL-023: stage the ok export's request, then build it with the production builder under evidence."""
        project = self.project("ok")
        staged = self.work / "staged" / "ok"
        print("Staging the ok build request ...", flush=True)
        result = self.funke_cmd("build", "--project", str(project), "--platform", "Web", "--development",
                                "--output", str(self.work / "exports" / "ok-staging"),
                                env={**os.environ, STAGE_ENV: str(staged)}, check=False)
        request = staged / "request.json"
        if not request.is_file():
            raise LaneError(f"funke build did not stage a request (exit {result.returncode}); see {self.log}")
        if self.args.source_root != REPO:
            self.script_core_from_source_root(Path(json.loads(request.read_text(encoding="utf-8"))["contentDir"]))
        data = json.loads(request.read_text(encoding="utf-8"))
        data["engineRoot"] = str(self.args.source_root)
        data["outputDir"] = str(self.work / "exports" / "ok")
        write(request, json.dumps(data, indent=2, ensure_ascii=False) + "\n")
        artifact = Path(data["outputDir"]) / re.sub(r"[^A-Za-z0-9._-]", "_", data.get("appName") or data["projectName"]) / "index.html"
        with bound_platform_cache(self.args.bound_platform_cache):
            tools, env = self.toolchain()
        proof = self.work / "build-proof"
        print("Building ok with the production Web builder under build_export_evidence.py ...", flush=True)
        built = run([sys.executable, EVIDENCE, "--platform", "web", "--source-root", self.args.source_root,
                     "--expected-commit", self.args.expected_commit, "--artifact", artifact, "--output", proof,
                     *[item for tool in tools for item in ("--tool", tool)], "--builder-request", request],
                    env=env, timeout=7200, log=self.log)
        receipt = proof / "build-evidence.json"
        if built.returncode or not receipt.is_file():
            detail = json.loads(receipt.read_text(encoding="utf-8")).get("error") if receipt.is_file() else built.stderr
            raise LaneError(f"Bound build failed: {detail}")
        return artifact, receipt, json.loads(receipt.read_text(encoding="utf-8"))["artifactSha256"]

    def script_core_from_source_root(self, content: Path) -> None:
        """funke stages ScriptCore from its own checkout; a bound build of another checkout needs that one's, or
        the runtime refuses the mixed interop layout."""
        out = self.work / "scriptcore"
        print(f"Building Funke-ScriptCore from {self.args.source_root} for the staged content ...", flush=True)
        built = run(["dotnet", "build", self.args.source_root / "Funke-ScriptCore" / "Funke-ScriptCore.csproj",
                     "-c", "Release", "-p:Platform=x64", "--nologo", "-v", "q", f"-p:OutputPath={out}{os.sep}",
                     f"-p:IntermediateOutputPath={self.work / 'scriptcore-obj'}{os.sep}"],
                    log=self.log, cwd=self.args.source_root)
        if built.returncode or not (out / "Funke-ScriptCore.dll").is_file():
            raise LaneError(f"Funke-ScriptCore build from {self.args.source_root} failed; see {self.log}")
        shutil.copy2(out / "Funke-ScriptCore.dll", content / "Funke-ScriptCore.dll")

    def toolchain(self) -> tuple[list[str], dict]:
        sys.path[:0] = [str(self.args.source_root / "scripts" / "platform"),
                        str(self.args.source_root / "platforms" / "Funke.ScriptRuntime.Mono" / "Builder")]
        import dotnet_wasm  # noqa: E402
        from funke_platform_sdk import find_cmake  # noqa: E402
        sdk = dotnet_wasm.find_dotnet_wasm_sdk(self.args.source_root)
        if not sdk:
            raise LaneError("No .NET 11 SDK with wasm-tools: " + dotnet_wasm.missing_sdk_fix())
        emcc = sdk.emscripten_tools / "emscripten" / ("emcc.bat" if os.name == "nt" else "emcc")
        ninja = shutil.which("ninja")
        if not ninja:
            sys.path.insert(0, str(self.args.source_root / "platforms" / "Funke.Platform.Web" / "Builder"))
            from build import find_ninja  # noqa: E402
            ninja = find_ninja()
        tools = [f"dotnet={sdk.dotnet}", f"emcc={emcc}", f"cmake={find_cmake(self.args.source_root)}",
                 f"ninja={ninja}", f"python={sys.executable}"]
        # emcc --version needs the workload's Emscripten environment, the same the builder sets for itself.
        return tools, {**os.environ, **sdk.emscripten_env()}

    def browser_args(self) -> list[str]:
        args = ["--browser-executable", str(self.args.browser_executable)] if self.args.browser_executable \
            else ["--browser-channel", self.args.browser_channel]
        flags = SOFTWARE_ARGS if self.args.adapter == "software" else HARDWARE_ARGS.get(platform.system(), [])
        return args + [f"--browser-arg={flag}" for flag in flags + self.args.browser_arg]

    def cases(self, entries: dict, bound: tuple | None) -> dict:
        entries = {**{name: Path("not-built") for name in ("ok", "broken", "exception", "no-runtime", "loading",
                                                          "physics-off", "physics-on")}, **entries}
        web = lambda entry, browser=None: ["web", "--entry", str(entry)] + (browser or self.browser_args())
        adapter = ["--expect-adapter", self.args.adapter]
        other = "hardware" if self.args.adapter == "software" else "software"
        no_gpu = (["--browser-executable", str(self.args.browser_executable)] if self.args.browser_executable
                  else ["--browser-channel", self.args.browser_channel]) + [f"--browser-arg={f}" for f in NO_WEBGPU_ARGS]
        physics_off = [a for line in PHYSICS_OFF for a in ("--expect-log", line)] + \
            [a for text in PHYSICS_OFF_ERRORS for a in ("--allow-error", text)]
        physics_on = [a for line in PHYSICS_ON for a in ("--expect-log", line)]
        cases = {
            "pass": (0, adapter + MARKER + PIXELS + web(entries["ok"]) + ["--reload"]),
            "adapter-mismatch": (1, ["--expect-adapter", other] + MARKER + PIXELS + web(entries["ok"])),
            "wrong-pixel": (1, MARKER + ["--expect-pixel", "0.16,0.85,0,255,0"] + web(entries["ok"])),
            "missing-marker": (1, ["--timeout", "25", "--expect-log", "WEBSMOKE never"] + PIXELS + web(entries["ok"])),
            "broken-artifact": (1, ["--timeout", "40"] + MARKER + PIXELS + web(entries["broken"])),
            "no-webgpu": (1, ["--timeout", "25"] + MARKER + PIXELS + web(entries["ok"], no_gpu)),
            "script-exception": (1, ["--timeout", "40"] + MARKER + PIXELS + web(entries["exception"])),
            "no-script-runtime": (1, ["--timeout", "40"] + MARKER + PIXELS + web(entries["no-runtime"])),
            # EDT-024: scene, texture, missing scene, cancel and preload through the async APIs, without threads.
            "async-loading": (0, adapter + ["--timeout", "90", "--expect-log", "WEBLOAD ok", "--allow-error",
                                            "no scene file resolves for 'NoSuchScene'"] + MARKER + PIXELS + web(entries["loading"])),
            "physics-off": (0, adapter + ["--timeout", "90"] + MARKER + physics_off + PIXELS + web(entries["physics-off"])),
            "physics-on": (0, adapter + ["--timeout", "90"] + MARKER + physics_on + PIXELS + web(entries["physics-on"])),
        }
        if bound:
            artifact, receipt, _ = bound
            commit = self.args.expected_commit
            other_commit = ("0" if commit[0] != "0" else "1") + commit[1:]
            proof = ["--build-evidence", str(receipt), "--expected-commit", commit, "--require-builder-request"]
            fake = self.work / "receipts"
            fake.mkdir(exist_ok=True)
            data = json.loads(receipt.read_text(encoding="utf-8"))
            command = data | {"builder": {"mode": "command"}}
            target = data | {"builder": data["builder"] | {"target": data["builder"]["target"] | {"platform": "android"}}}
            mock = data | {"evidenceLevel": "unit_mock"}  # what a builder unit test with substituted compilers attests
            write(fake / "command.json", json.dumps(command, indent=2))
            write(fake / "target.json", json.dumps(target, indent=2))
            write(fake / "mock.json", json.dumps(mock, indent=2))
            cases.update({
                "bound-pass": (0, adapter + proof + MARKER + PIXELS + web(artifact) + ["--reload"]),
                # Receipt of the ok export presented for another real export: rejected before the browser starts.
                "foreign-artifact": (1, adapter + proof + MARKER + PIXELS + web(entries["exception"])),
                "wrong-commit": (1, adapter + ["--build-evidence", str(receipt), "--expected-commit", other_commit,
                                               "--require-builder-request"] + MARKER + PIXELS + web(artifact)),
                "wrong-target": (1, adapter + ["--build-evidence", str(fake / "target.json"), "--expected-commit", commit]
                                 + MARKER + PIXELS + web(artifact)),
                "command-receipt": (1, adapter + ["--build-evidence", str(fake / "command.json"), "--expected-commit",
                                                  commit, "--require-builder-request"] + MARKER + PIXELS + web(artifact)),
                "mock-receipt": (1, adapter + ["--build-evidence", str(fake / "mock.json"), "--expected-commit",
                                               commit, "--require-builder-request"] + MARKER + PIXELS + web(artifact)),
            })
        if self.args.case:
            unknown = set(self.args.case) - set(cases)
            if unknown:
                raise LaneError("Unknown case(s): " + ", ".join(sorted(unknown)))
            cases = {name: value for name, value in cases.items() if name in self.args.case}
        return cases

    def needed_variants(self) -> list[str]:
        wanted = set(self.args.case or [])
        uses = {"exception": {"script-exception", "foreign-artifact"}, "no-runtime": {"no-script-runtime"},
                "loading": {"async-loading"}, "physics-off": {"physics-off"}, "physics-on": {"physics-on"}}
        variants = [] if self.args.build_evidence else ["ok"]  # the bound build provides ok
        for variant, cases in uses.items():
            if not wanted or wanted & cases:
                variants.append(variant)
        return variants

    def main(self) -> int:
        self.work.mkdir(parents=True)
        started = time.time()
        entries, bound = {}, None
        if self.args.build_evidence:
            bound = self.bound_export()
            entries["ok"] = bound[0]
        for variant in self.needed_variants():
            entries[variant] = self.export(variant)
        broken = self.work / "exports" / "broken-artifact"
        shutil.copytree(entries["ok"].parent, broken)
        for wasm in (broken / "_framework").glob("WebSmoke*.wasm"):
            wasm.unlink()
        entries["broken"] = broken / "index.html"

        env = {**os.environ}
        if self.args.node_path:
            env["NODE_PATH"] = str(self.args.node_path)
        results = []
        for name, (expected, arguments) in self.cases(entries, bound).items():
            out = self.work / "runs" / name
            completed = run([sys.executable, SMOKE, "--output", out, *arguments], env=env, timeout=600, log=self.log)
            result_path = out / "result.json"
            result = json.loads(result_path.read_text(encoding="utf-8")) if result_path.is_file() else {}
            gpu = result.get("gpu") or {}
            row = {"case": name, "expectedExit": expected, "exit": completed.returncode,
                   "asExpected": completed.returncode == expected, "error": result.get("error"),
                   "artifactSha256": (result.get("artifact") or {}).get("sha256"),
                   "browser": (result.get("runtime") or {}).get("browser"),
                   "adapterClass": gpu.get("class"), "adapter": gpu.get("browser"), "engineAdapter": gpu.get("engine"),
                   "realRuntime": (result.get("evidenceLevels") or {}).get("real_runtime", {}).get("status"),
                   "sourceCommit": result.get("sourceCommit")}
            results.append(row)
            detail = re.sub(r"\s+", " ", row["error"] or "passed")[:140]
            print(f"{'ok  ' if row['asExpected'] else 'FAIL'} {name:<18} exit {completed.returncode}  {detail}", flush=True)
        passing = [r for r in results if r["expectedExit"] == 0]
        summary = {
            "task": "QAL-018/QAL-023/PM-24", "date": time.strftime("%Y-%m-%d"), "seconds": round(time.time() - started),
            "adapterMode": self.args.adapter,
            "hardwareCompatibilityEvidence": self.args.adapter == "hardware" and bool(passing)
                                             and all(r["adapterClass"] == "hardware" for r in passing),
            "browserArguments": self.browser_args(), "sourceCommit": git(REPO, "rev-parse", "HEAD"),
            "workingTreeDirty": bool(git(REPO, "status", "--porcelain")),
            "boundBuild": {"sourceRoot": str(self.args.source_root), "expectedCommit": self.args.expected_commit,
                           "receipt": str(bound[1]), "artifactSha256": bound[2],
                           "platformCache": str(self.args.bound_platform_cache or "") or None} if bound else None,
            "cases": results, "passed": all(r["asExpected"] for r in results),
        }
        write(self.work / "summary.json", json.dumps(summary, indent=2) + "\n")
        print(f"Summary: {self.work / 'summary.json'} ({sum(r['asExpected'] for r in results)}/{len(results)} as expected, "
              f"{self.args.adapter} adapter)")
        return 0 if summary["passed"] else 1


@contextlib.contextmanager
def bound_platform_cache(cache: Path | None):
    """FUNKE_PLATFORM_CACHE for the bound build only; the toolchain query computes EM_CACHE from it too."""
    previous = os.environ.get("FUNKE_PLATFORM_CACHE")
    if cache:
        os.environ["FUNKE_PLATFORM_CACHE"] = str(cache)
    try:
        yield
    finally:
        if cache:
            if previous is None:
                os.environ.pop("FUNKE_PLATFORM_CACHE", None)
            else:
                os.environ["FUNKE_PLATFORM_CACHE"] = previous


def git(root: Path, *args: str) -> str:
    result = run(["git", "-C", str(root), *args])
    return result.stdout.strip() if result.returncode == 0 else ""


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work-dir", type=Path, required=True, help="New directory for projects, exports and evidence.")
    parser.add_argument("--adapter", choices=("software", "hardware"), required=True,
                        help="software: SwiftShader, no GPU needed (CI). hardware: the separate release check.")
    parser.add_argument("--funke", type=Path, default=default_funke())
    parser.add_argument("--browser-channel", choices=("chrome", "msedge", "chromium"), default="chrome")
    parser.add_argument("--browser-executable", type=Path)
    parser.add_argument("--browser-arg", action="append", default=[], help="Extra browser flag; repeatable.")
    parser.add_argument("--node-path", type=Path, help="NODE_PATH with playwright or playwright-core.")
    parser.add_argument("--case", action="append", help="Run only this case; repeatable.")
    parser.add_argument("--build-evidence", action="store_true",
                        help="QAL-023: build the ok export with the production builder under build_export_evidence.py.")
    parser.add_argument("--source-root", type=Path, default=REPO, help="Clean checkout the bound build uses.")
    parser.add_argument("--expected-commit", help="Full commit of --source-root (default: its HEAD).")
    parser.add_argument("--bound-platform-cache", type=Path,
                        help="Platform cache of the bound build (default: <source-root>/../platform-cache when "
                             "--source-root is another checkout, else the normal cache).")
    args = parser.parse_args(argv)
    if args.work_dir.exists():
        parser.error(f"--work-dir must not exist yet: {args.work_dir}")
    if not args.funke.is_file():
        parser.error(f"funke not found: {args.funke} (scripts/dev/Build.ps1 CLI)")
    args.source_root = args.source_root.resolve()
    if args.bound_platform_cache is None and args.source_root != REPO:
        args.bound_platform_cache = args.source_root.parent / "platform-cache"
    args.expected_commit = args.expected_commit or git(args.source_root, "rev-parse", "HEAD")
    if args.build_evidence and not re.fullmatch(r"[0-9a-f]{40}", args.expected_commit or ""):
        parser.error("--build-evidence needs a full commit (--expected-commit or a Git checkout).")
    try:
        return Lane(args).main()
    except LaneError as error:
        print(f"Web smoke lane failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
