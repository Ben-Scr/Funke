#!/usr/bin/env python3
"""Check the agent skills in Skills/ against the engine they describe.

    python scripts/dev/CheckSkills.py            all checks
    python scripts/dev/CheckSkills.py --verbose  also list skipped blocks
    python scripts/dev/CheckSkills.py --skills <dir>   check another skills tree

Checks:
  frontmatter  every SKILL.md has `name` equal to its folder and a description; names are unique
  json         component keys in JSON examples are keys the engine reads (`funke schema scene`)
  csharp       complete C# examples (they declare a type) compile against the built Funke-ScriptCore;
               FNK analyzer warnings in them are listed, because skills must not teach what the analyzer flags
  wgsl         complete shaders (a `// @name` or `// @target` header) pass the engine's shader checks (funke validate)
  bolt         Bolt examples pass `bolt check` (skipped with a note when no Bolt SDK is installed)
  cpp          native game scripts (`#include <Funke/Scripting.hpp>`) build with the project's NativeScripts CMake
               (skipped with a note without CMake); engine-internal C++ fragments are not compiled
The wgsl, bolt and cpp checks share the project bin-int/_agent/SkillCheckProject (created on first use).

Needs a Release build of funke (scripts/dev/Build.ps1 CLI) and Funke-ScriptCore (Build.ps1 ScriptCore), and
the .NET SDK. Put `<!-- skill-check: skip -->` on the line above a code fence for a deliberately wrong example.
Exit code 1 when a check fails.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SKILLS = ROOT / "Skills"
BIN = ROOT / "bin" / "Release-windows-x86_64"
FUNKE = BIN / "Funke-CLI" / ("funke.exe" if os.name == "nt" else "funke")
SCRIPT_CORE = BIN / "Funke-ScriptCore" / "Funke-ScriptCore.dll"
ANALYZER = BIN / "Funke-ScriptCore" / "Funke-ScriptCore.Analyzers.dll"
WORK = ROOT / "bin-int" / "_agent" / "SkillCheck"

FENCE = re.compile(r"(?ms)^(?P<indent>[ \t]*)```(?P<lang>[\w#+-]*)[^\n]*\n(?P<body>.*?)^(?P=indent)```")
SKIP_MARK = "<!-- skill-check: skip -->"
USING_FUNKE = re.compile(r"(?m)^\s*using\s+(Funke[\w.]*)\s*;")
TYPE_DECL = re.compile(r"\b(class|struct|record|interface|enum)\s+[A-Za-z_]\w*")
SYNTAX_ERROR = re.compile(r"CS(1\\d{3}|0116|8124|8803|0106|7017)$")
CS_DIAG = re.compile(r"^(?P<file>.+?\.cs)\((?P<line>\d+),(?P<col>\d+)\): (?P<kind>error|warning) (?P<code>\w+): (?P<msg>.*?)(?: \[.*\])?$")

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass


class Block:
    def __init__(self, path: Path, line: int, lang: str, body: str, skip: bool):
        self.path, self.line, self.lang, self.body, self.skip = path, line, lang, body, skip

    def where(self, offset: int = 0) -> str:
        try:
            shown = self.path.relative_to(ROOT).as_posix()
        except ValueError:
            shown = self.path.as_posix()
        return f"{shown}:{self.line + offset}"


def skill_files() -> list[Path]:
    return sorted(p for p in SKILLS.rglob("*.md") if "templates" not in p.relative_to(SKILLS).parts)


def blocks(path: Path) -> list[Block]:
    text = path.read_text(encoding="utf-8-sig")
    found = []
    for m in FENCE.finditer(text):
        line = text.count("\n", 0, m.start()) + 2  # first line of the body
        before = text[:m.start()].rstrip().rsplit("\n", 1)[-1]
        indent = m.group("indent")
        body = "\n".join(l[len(indent):] if l.startswith(indent) else l for l in m.group("body").split("\n"))
        found.append(Block(path, line, m.group("lang").lower(), body, SKIP_MARK in before))
    return found


def check_frontmatter(problems: list[str]) -> int:
    names: dict[str, Path] = {}
    count = 0
    for skill in sorted(SKILLS.rglob("SKILL.md")):
        count += 1
        rel = skill.relative_to(SKILLS.parent).as_posix()
        text = skill.read_text(encoding="utf-8-sig")
        m = re.match(r"---\r?\n(.*?)\r?\n---", text, re.S)
        if not m:
            problems.append(f"{rel}: no frontmatter")
            continue
        fields = dict(re.findall(r"(?m)^(\w+):\s*(.*)$", m.group(1)))
        name = fields.get("name", "").strip().strip('"')
        if name != skill.parent.name:
            problems.append(f"{rel}: name '{name}' differs from its folder '{skill.parent.name}'")
        if len(fields.get("description", "").strip().strip('"')) < 20:
            problems.append(f"{rel}: missing or too short description")
        if name in names:
            problems.append(f"{rel}: name '{name}' also used by {names[name].relative_to(SKILLS.parent).as_posix()}")
        names[name] = skill
    return count


def load_schema() -> dict[str, set[str]]:
    out = subprocess.run([str(FUNKE), "schema", "scene"], capture_output=True, text=True, encoding="utf-8")
    if out.returncode != 0:
        sys.exit(f"funke schema scene failed: {out.stderr.strip()}")
    entity = json.loads(out.stdout)["$defs"]["entity"]["properties"]
    return {name: set(spec.get("properties", {})) for name, spec in entity.items()
            if isinstance(spec, dict) and spec.get("additionalProperties") is False}


def check_json(all_blocks: list[Block], problems: list[str]) -> tuple[int, int]:
    closed = load_schema()
    checked = unparsed = 0
    for block in all_blocks:
        if block.lang not in ("json", "jsonc") or block.skip:
            continue
        try:
            data = json.loads(block.body)
        except ValueError:
            unparsed += 1  # fragments with "…" or comments
            continue
        checked += 1
        stack = [data]
        while stack:
            item = stack.pop()
            if isinstance(item, dict):
                for key, value in item.items():
                    if key in closed and isinstance(value, dict):
                        unknown = sorted(k for k in value if k not in closed[key])
                        if unknown:
                            problems.append(f"{block.where()}: {key} has keys the engine never reads: {', '.join(unknown)}")
                    stack.append(value)
            elif isinstance(item, list):
                stack.extend(item)
    return checked, unparsed


def isolate(body: str, namespace: str) -> str:
    if re.search(r"(?m)^\s*namespace\s", body):
        return body
    lines = body.split("\n")
    last_using = -1
    for i, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith("using ") and stripped.endswith(";") and "(" not in stripped:
            last_using = i
        elif stripped and not stripped.startswith("//") and not stripped.startswith("#") and last_using >= 0:
            break
    lines.insert(last_using + 1, f"namespace {namespace};")
    return "\n".join(lines)


def core_namespaces() -> set[str]:
    found = set()
    for source in (ROOT / "Funke-ScriptCore" / "Source").rglob("*.cs"):
        found.update(re.findall(r"(?m)^\s*namespace\s+([\w.]+)", source.read_text(encoding="utf-8-sig", errors="replace")))
    return found


CORE_NAMESPACES: set[str] = set()


# Package C# sources: the registry clone next to this checkout (FUNKE_PACKAGE_REGISTRY overrides) and packages/.
PACKAGE_ROOTS = [Path(os.environ.get("FUNKE_PACKAGE_REGISTRY", ROOT.parent.parent / "Funke-PackageRegistry")) / "packages",
                 ROOT / "packages"]


def package_sources() -> list[Path]:
    skip = {"obj", "bin", "tests", "test", "examples", "example", "editor"}
    found = []
    for root in PACKAGE_ROOTS:
        if not root.is_dir():
            continue
        for source in root.rglob("*.cs"):
            if not skip.intersection(part.lower() for part in source.relative_to(root).parts[1:-1]):
                found.append(source)
    return sorted(found)


def uses_package(block: Block) -> bool:
    # Optional packages are not part of Funke-ScriptCore, so their examples cannot compile here.
    if "packages" in block.path.relative_to(SKILLS).parts:
        return True
    return any(ns not in CORE_NAMESPACES for ns in USING_FUNKE.findall(block.body))


def check_csharp(all_blocks: list[Block], problems: list[str], notes: list[str], verbose: bool) -> tuple[int, int]:
    CORE_NAMESPACES.update(core_namespaces())
    if not SCRIPT_CORE.is_file():
        sys.exit(f"{SCRIPT_CORE} is missing: run scripts\\dev\\Build.ps1 ScriptCore")
    shutil.rmtree(WORK, ignore_errors=True)
    (WORK / "Blocks").mkdir(parents=True)
    # Package examples compile together with the packages' own C# (their errors are not the skills' concern).
    packages = package_sources()
    for index, source in enumerate(packages):
        target = WORK / "Packages" / f"P{index:04d}_{source.name}"
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    # Their own project: the examples' global usings would make names ambiguous inside package code.
    if packages:
        (WORK / "Packages" / "SkillPackages.csproj").write_text(f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <Nullable>enable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <LangVersion>latest</LangVersion>
    <NoWarn>$(NoWarn);CS1591;CS8618;CS8600;CS8602;CS8603;CS8604;CS8625;CS0649;CS0169;CS0414;CS0067</NoWarn>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="Funke-ScriptCore"><HintPath>{SCRIPT_CORE}</HintPath></Reference>
  </ItemGroup>
</Project>
""", encoding="utf-8")
    files: dict[str, tuple[Block, int]] = {}
    compiled = skipped = 0
    for index, block in enumerate(all_blocks):
        if block.lang not in ("csharp", "cs", "c#"):
            continue
        reason = ("marked skip" if block.skip else
                  "fragment (no type declaration)" if not TYPE_DECL.search(block.body) else
                  "uses an optional package whose sources are not here" if uses_package(block) and not packages else None)
        if reason:
            skipped += 1
            if verbose:
                notes.append(f"{block.where()}: skipped, {reason}")
            continue
        name = f"Block{index:04d}.cs"
        files[name] = (block, 0)
        compiled += 1

    # One namespace per document, so examples can use each other's types; a block that redefines a type
    # from another block of the same document gets its own.
    doc_ids = {}
    own_namespace: set[str] = set()

    def write(name: str):
        block, _ = files[name]
        doc = doc_ids.setdefault(block.path, len(doc_ids))
        namespace = f"SkillDoc{doc}" + (f"_{name[5:9]}" if name in own_namespace else "")
        source = isolate(block.body, namespace)
        files[name] = (block, 1 if source != block.body else 0)
        (WORK / "Blocks" / name).write_text(source, encoding="utf-8")

    for name in files:
        write(name)
    (WORK / "Prelude.cs").write_text(
        "// Skills show snippets with these usings in mind, as games usually have them.\n"
        "global using System;\nglobal using System.Collections.Generic;\nglobal using Funke;\n", encoding="utf-8")

    analyzer = f'<Analyzer Include="{ANALYZER}" />' if ANALYZER.is_file() else ""
    (WORK / "SkillCheck.csproj").write_text(f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <OutputType>Library</OutputType>
    <Nullable>enable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <LangVersion>latest</LangVersion>
    <NoWarn>$(NoWarn);CS8618;CS0169;CS0414;CS0649;CS1591;CS8321;CS0067;CS8602;CS8604;CS8600;CS8625;CS0219;CS0168</NoWarn>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="Funke-ScriptCore"><HintPath>{SCRIPT_CORE}</HintPath></Reference>
    {analyzer}
    {'<ProjectReference Include="Packages/SkillPackages.csproj" />' if packages else ''}
    <Compile Remove="Packages/**" />
  </ItemGroup>
</Project>
""", encoding="utf-8")
    # A block that does not parse as a file (statements mixed with a type, "..." placeholders) is a fragment:
    # drop it and compile again, so the type checks of every other block still run.
    while True:
        out = subprocess.run(["dotnet", "build", str(WORK / "SkillCheck.csproj"), "-nologo", "-v", "q", "-clp:NoSummary"],
                             capture_output=True, text=True, encoding="utf-8", errors="replace")
        diagnostics = []
        for raw in (out.stdout + out.stderr).splitlines():
            m = CS_DIAG.match(raw.strip())
            if m and Path(m.group("file")).name in files:
                diagnostics.append(m)
        unparsable = {Path(m.group("file")).name for m in diagnostics
                      if m.group("kind") == "error" and SYNTAX_ERROR.match(m.group("code"))}
        duplicates = {Path(m.group("file")).name for m in diagnostics
                      if m.group("code") in ("CS0101", "CS0111", "CS0102", "CS0229", "CS0121", "CS0104")} - own_namespace - unparsable
        if not unparsable and not duplicates:
            break
        for name in duplicates:
            own_namespace.add(name)
            write(name)
        for name in unparsable:
            block, _ = files.pop(name)
            (WORK / "Blocks" / name).unlink()
            compiled -= 1
            skipped += 1
            if verbose:
                notes.append(f"{block.where()}: skipped, does not parse as a file (fragment)")

    seen = set()
    for m in diagnostics:
        block, offset = files[Path(m.group("file")).name]
        message = f"{block.where(int(m.group('line')) - 1 - offset)}: {m.group('code')} {m.group('msg')}"
        if message in seen:
            continue
        seen.add(message)
        if m.group("kind") == "error":
            problems.append(message)
        elif m.group("code").startswith("FNK"):
            notes.append(message)
    package_errors = sorted({raw.strip().split(" [")[0] for raw in (out.stdout + out.stderr).splitlines()
                             if " error " in raw and f"{os.sep}Packages{os.sep}" in raw})
    for raw in package_errors[:5]:
        notes.append(f"package source does not compile against this ScriptCore: {raw[raw.rfind(os.sep) + 1:]}")
    if out.returncode != 0 and not diagnostics and not package_errors:
        problems.append("dotnet build failed without a block diagnostic:\n" + (out.stdout + out.stderr)[-2000:])
    return compiled, skipped


CHECK_PROJECT = ROOT / "bin-int" / "_agent" / "SkillCheckProject"
MSVC_DIAG = re.compile(r"^(?P<file>[^()]+?\.cpp)\((?P<line>\d+)(?:,\d+)?\): (?P<kind>error|warning) (?P<code>\w+): (?P<msg>.*?)(?: \[.*\])?$")
BOLT_DIAG = re.compile(r"^(?P<file>.+?\.bolt):(?P<line>\d+):(?P<col>\d+): (?P<kind>error|warning) (?P<code>\w+)[^:]*: (?P<msg>.*)$")


def check_project() -> Path:
    if not (CHECK_PROJECT / "project.json").is_file():
        out = subprocess.run([str(FUNKE), "create", CHECK_PROJECT.name, "--path", str(CHECK_PROJECT.parent),
                              "--no-register", "--no-git", "--no-agent-files"], capture_output=True, text=True, encoding="utf-8", errors="replace")
        if out.returncode != 0:
            sys.exit(f"could not create {CHECK_PROJECT}: {out.stdout[-500:]}{out.stderr[-500:]}")
    return CHECK_PROJECT


def lang_blocks(all_blocks: list[Block], langs: tuple[str, ...]) -> list[Block]:
    return [b for b in all_blocks if b.lang in langs and not b.skip]


def write_blocks(folder: Path, prefix: str, ext: str, chosen: list[Block]) -> dict[str, Block]:
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.glob(f"{prefix}*{ext}"):
        old.unlink()
    for meta in folder.glob(f"{prefix}*{ext}.meta"):
        meta.unlink()
    files = {}
    for index, block in enumerate(chosen):
        name = f"{prefix}{index:03d}{ext}"
        (folder / name).write_text(block.body, encoding="utf-8")
        files[name] = block
    return files


def check_wgsl(all_blocks: list[Block], problems: list[str]) -> tuple[int, int]:
    candidates = lang_blocks(all_blocks, ("wgsl",))
    chosen = [b for b in candidates if re.search(r"(?m)^\s*//\s*@(name|target)\b", b.body)]
    project = check_project()
    files = write_blocks(project / "Assets" / "SkillCheck", "SkillShader", ".wgsl", chosen)
    if files:
        subprocess.run([str(FUNKE), "assets", "refresh", "--project", str(project)], capture_output=True)
        out = subprocess.run([str(FUNKE), "validate", "--project", str(project)], capture_output=True, text=True,
                             encoding="utf-8", errors="replace")
        for raw in out.stdout.splitlines():
            m = re.match(r"^(error|warning): Assets/SkillCheck/(SkillShader\d+\.wgsl): (?:line (\d+): )?(.*)$", raw.strip())
            if not m or m.group(2) not in files:
                continue
            block = files[m.group(2)]
            line = int(m.group(3)) - 1 if m.group(3) else 0
            if m.group(1) == "error":
                problems.append(f"{block.where(line)}: shader: {m.group(4)}")
    return len(chosen), len(candidates) - len(chosen)


def find_bolt() -> Path | None:
    roots = [os.environ.get("BOLT_SDK_ROOT", "")]
    local = os.environ.get("LOCALAPPDATA", "")
    if local:
        roots += [os.path.join(local, "Programs", "Bolt-SDK"), os.path.join(local, "Programs", "Bolt")]
    for root in filter(None, roots):
        for sub in ("bin", "libexec", "libexec/Funke", ""):
            candidate = Path(root) / sub / ("bolt.exe" if os.name == "nt" else "bolt")
            if candidate.is_file():
                return candidate
    return None


def check_bolt(all_blocks: list[Block], problems: list[str], notes: list[str]) -> tuple[int, int]:
    chosen = lang_blocks(all_blocks, ("bolt",))
    bolt = find_bolt()
    if not chosen:
        return 0, 0
    if not bolt:
        notes.append(f"{len(chosen)} Bolt example(s) not checked: no Bolt SDK (BOLT_SDK_ROOT or %LOCALAPPDATA%\\Programs\\Bolt-SDK)")
        return 0, len(chosen)
    project = check_project()
    files = write_blocks(project / "Assets" / "SkillCheck", "SkillBolt", ".bolt", chosen)
    # bolt check needs the whole project (the engine's API declarations live in .funke/Bolt) and stops at the
    # first error: record it, set that example aside, check again.
    folder = project / "Assets" / "SkillCheck"
    for _ in range(len(files) + 1):
        out = subprocess.run([str(bolt), "check", "."], capture_output=True, text=True, encoding="utf-8",
                             errors="replace", cwd=project)
        failed = None
        for raw in (out.stdout + out.stderr).splitlines():
            m = BOLT_DIAG.match(raw.strip())
            if m and m.group("kind") == "error":
                failed = Path(m.group("file")).name
                if failed in files:
                    problems.append(f"{files[failed].where(int(m.group('line')) - 1)}: {m.group('code')} {m.group('msg')}")
                else:
                    problems.append(f"Bolt check failed outside the examples: {raw.strip()}")
                break
        if not failed or not (folder / failed).is_file():
            break
        (folder / failed).unlink()
    return len(chosen), 0


def find_cmake() -> str | None:
    found = shutil.which("cmake")
    if found:
        return found
    bundled = Path(r"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe")
    return str(bundled) if bundled.is_file() else None


def check_cpp(all_blocks: list[Block], problems: list[str], notes: list[str]) -> tuple[int, int]:
    candidates = lang_blocks(all_blocks, ("cpp", "c++"))
    # Whole scripts; a script class shown without its include gets it added (the error lines still map back).
    chosen = [b for b in candidates if "#include <Funke/Scripting.hpp>" in b.body
              or re.search(r"(?m)^\s*(class|struct)\s+\w+\s*(final\s*)?:\s*public\s+NativeScript\b", b.body)]
    if not chosen:
        return 0, len(candidates)
    cmake = find_cmake()
    if not cmake:
        notes.append(f"{len(chosen)} native C++ example(s) not checked: CMake not found")
        return 0, len(candidates)
    project = check_project()
    native = project / "NativeScripts"
    files = write_blocks(native / "Source", "SkillNative", ".cpp", chosen)
    prelude = "#include <Funke/Scripting.hpp>\nusing namespace Funke;\n"
    offsets = {}
    for name, block in files.items():
        if "#include <Funke/Scripting.hpp>" not in block.body:
            (native / "Source" / name).write_text(prelude + block.body, encoding="utf-8")
            offsets[name] = 2
    build = native / "build"
    if not (build / "CMakeCache.txt").is_file():
        configure = subprocess.run([cmake, "-S", str(native), "-B", str(build), "-DCMAKE_BUILD_TYPE=Release"],
                                   capture_output=True, text=True, encoding="utf-8", errors="replace")
        if configure.returncode != 0:
            problems.append("native script CMake configure failed:\n" + (configure.stdout + configure.stderr)[-1500:])
            return 0, len(candidates)
    else:
        # New example files must reach the build (sources are globbed at configure time).
        subprocess.run([cmake, str(build)], capture_output=True)
    out = subprocess.run([cmake, "--build", str(build), "--config", "Release"], capture_output=True, text=True,
                         encoding="utf-8", errors="replace")
    seen = set()
    for raw in out.stdout.splitlines():
        m = MSVC_DIAG.match(raw.strip())
        if not m or Path(m.group("file")).name not in files or m.group("kind") != "error":
            continue
        name = Path(m.group("file")).name
        message = f"{files[name].where(int(m.group('line')) - 1 - offsets.get(name, 0))}: {m.group('code')} {m.group('msg')}"
        if message not in seen:
            seen.add(message)
            problems.append(message)
    if out.returncode != 0 and not seen:
        problems.append("native script build failed without an example diagnostic:\n" + out.stdout[-1500:])
    return len(chosen), len(candidates) - len(chosen)


def main() -> int:
    global SKILLS
    verbose = "--verbose" in sys.argv
    if "--skills" in sys.argv:
        SKILLS = Path(sys.argv[sys.argv.index("--skills") + 1]).resolve()
    if not FUNKE.is_file():
        sys.exit(f"{FUNKE} is missing: run scripts\\dev\\Build.ps1 CLI")
    problems: list[str] = []
    notes: list[str] = []
    skills = check_frontmatter(problems)
    all_blocks = [b for f in skill_files() for b in blocks(f)]
    json_checked, json_unparsed = check_json(all_blocks, problems)
    cs_compiled, cs_skipped = check_csharp(all_blocks, problems, notes, verbose)
    wgsl_checked, wgsl_skipped = check_wgsl(all_blocks, problems)
    bolt_checked, bolt_skipped = check_bolt(all_blocks, problems, notes)
    cpp_checked, cpp_skipped = check_cpp(all_blocks, problems, notes)

    for line in notes:
        print(f"note  {line}")
    for line in problems:
        print(f"FAIL  {line}")
    print(f"skills: {skills} SKILL.md; json: {json_checked} checked, {json_unparsed} fragments; "
          f"csharp: {cs_compiled} compiled, {cs_skipped} skipped; wgsl: {wgsl_checked} checked, {wgsl_skipped} skipped; "
          f"bolt: {bolt_checked} checked, {bolt_skipped} skipped; cpp: {cpp_checked} built, {cpp_skipped} skipped; "
          f"{len(problems)} problem(s), "
          f"{sum(1 for n in notes if ': FNK' in n)} analyzer note(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
