"""Run the script host probes (Tests/Fixtures/ScriptHosts) and compare every logged callback with the expected order.

One project per language, each with lifecycle, scene and global systems, 2D and 3D contacts. Fixed-step runs, about
ten seconds each and independent of each other.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import difflib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[2]
FIXTURES = REPO / "Tests/Fixtures/ScriptHosts"
LANGUAGES = {
    "csharp": {"modules": ["Funke.Scripting.CSharp"], "files": ["HostProbe.cs"]},
    "bolt": {"modules": ["Funke.Scripting.Bolt"], "files": ["HostProbe.bolt", "HostDriver.bolt"]},
    "native": {"modules": [], "files": ["HostProbe.cpp"]},
}
BOLT_GUIDS = {"HostProbe": "7411000000000001", "HostDriver": "7411000000000002"}
SUFFIX = ".exe" if os.name == "nt" else ""
DEFAULT_BIN = REPO / "bin/Release-windows-x86_64"


def attach(language, name, label=None):
    """The entity keys that attach one probe script, with its Label field set."""
    if language == "bolt":
        class_name, kind = BOLT_GUIDS[name], "Bolt"
    else:
        class_name, kind = ("Native" + name, "Native") if language == "native" else (name, "Managed")
    keys = {"Scripts": [{"className": class_name, "type": kind}]}
    if label:
        keys["ScriptFields"] = {class_name: [{"name": "Label", "type": "string", "value": label}]}
    return keys


def scene(language):
    # Jolt reports bodies that touch in the same step in any order, so each body lands in a step of its own.
    title = language.capitalize()
    flat, solid = (lambda **k: {"Transform2D": k}), (lambda **k: {"Transform3D": k})
    probe = lambda label: attach(language, "HostProbe", label)
    body2d = {"Rigidbody2D": {"bodyType": 2}, "BoxCollider2D": {"registerContacts": True}}
    entities = [
        {"name": "Camera", **flat(posX=0, posY=0), "Camera2D": {"orthoSize": 5}},
        {"name": f"{title} Placed", **flat(posX=0, posY=0), **probe("placed")},
        {"name": f"{title} Victim", **flat(posX=0, posY=0), **probe("victim")},
        {"name": f"{title} Asleep", "disabled": True, **flat(posX=0, posY=0), **probe("asleep")},
        {"name": f"{title} Template", **flat(posX=0, posY=0), **probe("template")},
        {"name": "Floor2D", **flat(posX=10, posY=0), "BoxCollider2D": {"registerContacts": True}},
        {"name": "Zone2D", **flat(posX=20, posY=0), "BoxCollider2D": {"isTrigger": True, "sensor": True, "registerContacts": True}},
        {"name": "Falling2D", **flat(posX=10, posY=2), **body2d, **probe("falling2d")},
        {"name": "Passing2D", **flat(posX=20, posY=2.5), **body2d, **probe("passing2d")},
        {"name": "Floor3D", **solid(posX=10, posY=0), "BoxCollider3D": {}},
        {"name": "Zone3D", **solid(posX=20, posY=0), "BoxCollider3D": {"isTrigger": True}},
        {"name": "Falling3D", **solid(posX=10, posY=2), "Rigidbody3D": {}, "BoxCollider3D": {}, **probe("falling3d")},
        {"name": "Passing3D", **solid(posX=20, posY=3), "Rigidbody3D": {}, "BoxCollider3D": {}, **probe("passing3d")},
        {"name": "Driver", **flat(posX=0, posY=0), **attach(language, "HostDriver")},
    ]
    for index, entity in enumerate(entities):
        entity["uuid"] = str(9100 + index)
    systems = {"csharp": ["HostSceneSystem"], "native": ["cpp:scene:NativeHostSystem"], "bolt": []}[language]
    return {"version": 1, "name": "SampleScene", "systems": systems, "entities": entities}


def run(command, log, cwd=None, env=None):
    result = subprocess.run([str(part) for part in command], cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding="utf-8", errors="replace", timeout=300)
    log.write_text(result.stdout, encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"{Path(str(command[0])).name} failed ({result.returncode}), see {log}\n{result.stdout[-3000:]}")
    return result.stdout


def stage(language, args):
    """The project with its compiled scripts; no user or launcher state is touched."""
    root = args.output / language
    shutil.rmtree(root, ignore_errors=True)
    root.mkdir(parents=True)
    run([args.cli, "create", "Probe", "--path", root, "--no-register", "--no-git", "--no-agent-files", "--no-compile"], root / "create.log")
    project = root / "Probe"
    for name in LANGUAGES[language]["files"]:
        target = project / "Assets" / name
        shutil.copyfile(FIXTURES / name, target)
        if target.suffix == ".bolt":
            # The scene names a Bolt script by the GUID of its file.
            target.with_name(target.name + ".meta").write_text(json.dumps(
                {"AssetGUID": BOLT_GUIDS[target.stem], "uuid": BOLT_GUIDS[target.stem], "kind": "Script"}), encoding="utf-8")
    manifest = json.loads((project / "project.json").read_text(encoding="utf-8"))
    manifest["modules"] = ["Funke.2D", "Funke.3D", "Funke.Physics2D", "Funke.Physics3D", *LANGUAGES[language]["modules"]]
    manifest["splashScreen"]["enabled"] = False
    manifest["globalSystems"] = [{"className": "HostGlobalSystem", "active": True}] if language == "csharp" else []
    (project / "project.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    (project / "Assets/Scenes/SampleScene.scene").write_text(json.dumps(scene(language), indent=2), encoding="utf-8")
    if language == "csharp":
        # Compile against the player's own ScriptCore: it refuses a game built against another one.
        for source in args.runtime.parent.glob("Funke-ScriptCore.*"):
            if (project / "Packages/Funke-ScriptCore" / source.name).exists():
                shutil.copyfile(source, project / "Packages/Funke-ScriptCore" / source.name)
        run(["dotnet", "build", project / "Probe.csproj", "-c", "Release", "--nologo", "-v", "q", "-nodeReuse:false",
             "-p:UseSharedCompilation=false"], root / "build.log")
    if language == "native":
        build = project / "NativeScripts/build"
        generator = ["-G", "Visual Studio 17 2022", "-A", "x64"] if os.name == "nt" else []
        run(["cmake", "-S", project / "NativeScripts", "-B", build, *generator, f"-DFUNKE_DIR={args.sdk.as_posix()}",
             "-DCMAKE_BUILD_TYPE=Release"], root / "configure.log")
        run(["cmake", "--build", build, "--config", "Release"], root / "build.log")
    return project


def normalize(text):
    """The probe lines without time stamps, source positions and anything else a run may change."""
    lines = []
    for line in text.splitlines():
        match = re.search(r"\[Probe\] (.*?)\s*$", line)
        if match:
            lines.append(match[1])
    return lines


def probe(language, args):
    project = stage(language, args)
    log = args.output / language / "runtime.log"
    env = {**os.environ, "FUNKE_LOG_FILE": str(log)}
    run([args.runtime, f"--project={project}", "--background", "--mute", "--fixed-step", "60", "--quit-at", "2s",
         "--prefs-profile", "script-hosts"], args.output / language / "runtime.out", env=env)
    text = log.read_text(encoding="utf-8", errors="replace")
    lines = normalize(text)
    if not lines:
        raise RuntimeError(f"{language}: no probe ran, see {log}")
    problems = [line for line in text.splitlines() if re.search(r"\[(error|critical)\]", line)]
    expected = FIXTURES / "expected" / f"{language}.log"
    if args.update:
        expected.parent.mkdir(exist_ok=True)
        expected.write_bytes(("\n".join(lines) + "\n").encode())
    wanted = expected.read_text(encoding="utf-8").splitlines()
    return language, lines, list(difflib.unified_diff(wanted, lines, "expected", "actual", lineterm="")), problems


def build_parser(description):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--runtime", type=Path, default=DEFAULT_BIN / f"Funke-Runtime/Funke-Runtime{SUFFIX}")
    parser.add_argument("--cli", type=Path, default=DEFAULT_BIN / f"Funke-CLI/funke{SUFFIX}")
    parser.add_argument("--sdk", type=Path, default=REPO, help="Headers and libraries for the native scripts (default: this checkout)")
    parser.add_argument("--output", type=Path, default=REPO / "bin-int/_agent/script-hosts")
    parser.add_argument("--language", action="append", choices=LANGUAGES)
    return parser


def resolve_paths(args):
    args.runtime, args.cli, args.sdk, args.output = (p.resolve() for p in (args.runtime, args.cli, args.sdk, args.output))
    return args


def main():
    parser = build_parser(__doc__)
    parser.add_argument("--update", action="store_true", help="Record the current logs as the expected ones")
    args = resolve_paths(parser.parse_args())
    failed = False
    with concurrent.futures.ThreadPoolExecutor() as pool:
        for future in [pool.submit(probe, language, args) for language in args.language or LANGUAGES]:
            try:
                language, lines, difference, problems = future.result()
            except Exception as error:  # report every language, not only the first that failed
                print(error, file=sys.stderr)
                failed = True
                continue
            print(f"[script-hosts] {language}: {len(lines)} callbacks, {'identical' if not difference else 'DIFFERENT'}, {len(problems)} errors")
            for line in [*difference, *problems[:10]]:
                print("   ", line)
            failed |= bool(difference or problems)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
