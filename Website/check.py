#!/usr/bin/env python3
"""Checks the website's texts: every C# type and member described, and every C# example compiles.

  python Website/check.py                          everything
  python Website/check.py content/api/physics.md   one file (its examples, and the types listed in it)
  python Website/check.py --no-compile             descriptions only
"""

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from lib import apimodel  # noqa: E402

PROJECT = """<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <Nullable>enable</Nullable>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <NoWarn>$(NoWarn);CS0649;CS0169;CS0414;CS8618;CS1591</NoWarn>
    <EnableDefaultCompileItems>true</EnableDefaultCompileItems>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="Funke-ScriptCore"><HintPath>{dll}</HintPath></Reference>
    <Analyzer Include="{analyzer}" />
  </ItemGroup>
</Project>
"""


def markdown_examples(path):
    """C# blocks of a guide. '```csharp fragment' marks code that cannot stand alone."""
    examples, block = [], None
    for number, line in enumerate(path.read_text("utf-8").splitlines(), 1):
        if block is None:
            opened = re.match(r"^```csharp\s*(.*)$", line)
            if opened:
                block = (opened.group(1).strip(), number + 1, [])
        elif line.strip() == "```":
            examples.append((block[0], "\n".join(block[2]), str(path), block[1]))
            block = None
        else:
            block[2].append(line)
    return examples


def html_examples(path):
    """<code-block lang="csharp"> of the home page."""
    text = path.read_text("utf-8")
    return [(re.sub(r'.*title="([^"]*)".*', r"\1", match.group(1)), match.group(2), str(path), text.count("\n", 0, match.start(2)) + 1)
        for match in re.finditer(r'<code-block lang="csharp"([^>]*)>\n(.*?)</code-block>', text, re.S)]


def compile_examples(examples, name):
    folder = apimodel.ROOT / "bin-int/_agent/website-check" / name
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.glob("Example*.cs"):
        old.unlink()
    count = 0
    for title, code, path, line in examples:
        if title.startswith("fragment"):
            continue
        count += 1
        source = Path(path).resolve()       # the compiler opens it, so it must be absolute
        text = f'namespace WebsiteExample{count}\n{{\n#line {line} "{source}"\n{code}\n}}\n'
        (folder / f"Example{count:04}.cs").write_text(text, "utf-8")
    if not count:
        return []
    project = folder / "Examples.csproj"
    project.write_text(PROJECT.format(dll=apimodel.SCRIPTCORE_DLL,
        analyzer=apimodel.SCRIPTCORE_DLL.with_name("Funke-ScriptCore.Analyzers.dll")), "utf-8")
    # The repository's own props and targets are for engine projects.
    (folder / "Directory.Build.props").write_text("<Project />", "utf-8")
    (folder / "Directory.Build.targets").write_text("<Project />", "utf-8")
    result = subprocess.run(["dotnet", "build", str(project), "-nologo", "-v:q", "-clp:NoSummary"],
        capture_output=True, text=True, encoding="utf-8", errors="replace", env={**os.environ, "DOTNET_CLI_UI_LANGUAGE": "en"})
    found = []
    for line in (result.stdout + result.stderr).splitlines():
        if re.search(r"(error|warning) (CS|FNK|MSB|NU|NETSDK)\w*", line):
            line = re.sub(r"\s*\[[^\]]*\.csproj\]\s*$", "", line.strip())
            line = line.replace(str(folder) + os.sep, "").replace(str(apimodel.ROOT) + os.sep, "")
            if line not in found:
                found.append(line)
    if result.returncode and not found:
        found.append(result.stdout.strip()[-2000:] or "dotnet build failed")
    print(f"{count} C# examples compiled")
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*")
    parser.add_argument("--no-compile", action="store_true")
    parser.add_argument("--worklist", help="text file with full type names that must be described")
    options = parser.parse_args()

    here = Path(__file__).parent
    files = [p if p.is_absolute() or p.exists() else here / p for p in map(Path, options.files)]
    _, types = apimodel.load_types()
    api_files = [p for p in files if p.parent.name == "api"] if files else None
    problems = apimodel.apply_docs(types, api_files) if api_files or not files else []

    only = None
    if options.worklist:
        only = set(re.findall(r"^### (.+)$", Path(options.worklist).read_text("utf-8"), re.M))
    elif files:
        only = {entry.name for path in api_files for entry in apimodel.parse_docs(path)}
    problems += apimodel.missing_docs(types, only)

    if not options.no_compile:
        examples = []
        for path in files or sorted((here / "content").rglob("*.md")):
            examples += markdown_examples(path)
        if not files:
            examples += html_examples(here / "content/home.html")
        problems += compile_examples(examples, files[0].stem if len(files) == 1 else "all")

    for problem in problems:
        print(problem)
    print(f"{len(problems)} problem(s)" if problems else "OK")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
