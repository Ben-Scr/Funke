"""Build the engine with every combination of C# and Bolt, audit what each one compiles, and run its tests."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess

from physics_module_matrix import ROOT, run

LANGUAGES = {language["language"]: language
             for language in json.loads((ROOT / "Funke-Engine/EngineModules.json").read_text(encoding="utf-8"))["scripting"]}
VARIANTS = {
    "full": (True, True),
    "v2-all-nobolt": (True, False),
    "v2-all-nocsharp": (False, True),
    "v2-all-nocsharp-nobolt": (False, False),
}


def source_names(language):
    """File names of the C++ sources that belong to one language host."""
    names = set()
    for pattern in language["sources"]:
        names |= {path.name for path in (ROOT / "Funke-Engine").glob(pattern) if path.suffix == ".cpp"}
    return names


def audit(project, enabled):
    """No source of a missing host may be in the project, and every source of a present one must be."""
    compiled = {Path(name.replace("\\", "/")).stem for name in re.findall(r"[\w./\\-]+\.(?:cpp|o)\b", project.read_text(encoding="utf-8"))}
    for (name, language), active in zip(LANGUAGES.items(), enabled):
        for source in source_names(language):
            assert (Path(source).stem in compiled) == active, f"{project}: {source} with {name}={'on' if active else 'off'}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant", action="append", choices=VARIANTS, help="Only these combinations; repeatable")
    parser.add_argument("--no-build", action="store_true", help="Generate and audit the projects only")
    parser.add_argument("--output", type=Path, default=ROOT / "bin-int/_agent/script-host-matrix")
    parser.add_argument("--msbuild", type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    windows = os.name == "nt"
    msbuild = args.msbuild
    if windows and not msbuild and not args.no_build:
        vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
        msbuild = Path(subprocess.check_output([str(vswhere), "-version", "[17.0,18.0)", "-products", "*", "-find",
                                                "MSBuild/Current/Bin/MSBuild.exe"], text=True).strip().splitlines()[0])
    system = "windows" if windows else "macosx" if platform.system() == "Darwin" else "linux"
    arch = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "x86_64"
    evidence = {"completed": False, "variants": []}
    try:
        for variant in args.variant or VARIANTS:
            enabled = VARIANTS[variant]
            flags = [f"--without-{name}" for name, active in zip(LANGUAGES, enabled) if not active]
            run([ROOT / ("vendor/bin/premake5.exe" if windows else "vendor/bin/premake5"), "--module-validation", *flags,
                 "vs2022" if windows else "gmake"], output / f"{variant}-generate.log")
            workspace = ROOT if variant == "full" else ROOT / f"premake/generated/variant-{variant}"
            audit(workspace / "Funke-Engine" / ("Funke-Engine.vcxproj" if windows else "Makefile"), enabled)
            record = {"id": variant, "languages": [name for name, active in zip(LANGUAGES, enabled) if active], "tested": False}
            evidence["variants"].append(record)
            print(f"[script-host-matrix] {variant}: sources match", flush=True)
            if args.no_build:
                continue
            tests = workspace / ("Tests/Funke-Module-Tests" if variant == "full" else "Funke-Module-Tests") / "Funke-Module-Tests.vcxproj"
            run([msbuild, tests, "/t:Build", "/p:Configuration=Release", "/p:Platform=x64", "/m:4", "/nologo", "/v:minimal"]
                if windows else [shutil.which("gmake") or "make", "-C", workspace, "config=release", "-j4", "Funke-Module-Tests"],
                output / f"{variant}-build.log")
            folder = ROOT / "bin" / (f"Release-{system}-{arch}" + ("" if variant == "full" else f"-{variant}")) / "Funke-Module-Tests"
            library = {"windows": "Funke-Engine.dll", "linux": "libFunke-Engine.so", "macosx": "libFunke-Engine.dylib"}[system]
            record["engineBytes"] = (folder / library).stat().st_size
            run([folder / ("Funke-Module-Tests.exe" if windows else "Funke-Module-Tests")], output / f"{variant}-tests.log")
            record["tested"] = True
            print(f"[script-host-matrix] {variant}: tests passed, engine {record['engineBytes'] / 1e6:.2f} MB", flush=True)
        evidence["completed"] = True
    finally:
        (output / "evidence.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
