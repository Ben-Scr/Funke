"""Rebuild the source inventory and review queue for the engine audit matrix.

Run from any directory with Python 3.10+ and Git. The default report goes to
stdout. --out DIR adds UTF-8 CSV files for checking ownership and triaging hits.
A match is a place to inspect, never a defect or a passing test.
"""
import argparse
from collections import Counter
import csv
import hashlib
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
EXTENSIONS = set("""
.cpp .hpp .h .mm .inl .inc .cs .bolt .py .ps1 .sh .bat .lua .cmake .java .js .mjs .cjs
.xml .html .in .plist .props .targets .csproj .rc .rcinc .iss .manifest .patch .yml .yaml .json
.scene .build .dataasset .proj .wgsl .glsl .hlsl .c .cc .cxx .m .swift .kt .cmd .csx .tsx .ts
""".split())

# First match wins. Engine paths below src/ are relative to that directory.
ENGINE = [
    ("Input", r"Core/(Input|Key|Mouse|FileDrop|PlatformShortcuts)|Events/"),
    ("Jobs", r"Jobs/|Utils/OwnedTask|Core/Threading"),
    ("Memory", r"Memory/|Core/Memory"),
    ("Diagnostics", r"Diagnostics/|Profiling/|DevTools/|Core/(Crash|Log)|Systems/Gizmos"),
    ("Packages", r"Packages/|Core/PackageHost|Project/Package"),
    ("Project", r"Project/"),
    ("Animation", r"Animation/|Systems/(Animator|Skinned)|Components/General/Animator|Graphics/(Skeletal|Skinning)"),
    ("Assets", r"Assets/"),
    ("Audio", r"Audio/|Components/Audio/|Systems/Audio"),
    ("Video", r"Video/|Components/Graphics/Video"),
    ("Physics3D", r"(Components/)?Physics3D/"),
    ("Physics2D", r"(Components/)?Physics/|Components/General/PhysicsLayer"),
    ("Localization", r"Localization/|Systems/Localized"),
    ("Canvas", r"Gui/|Systems/UI|Components/UI/|Components/General/RectTransform"),
    ("Particles", r"Systems/Particle|Components/Graphics/Particle|Graphics/.*Particle|Collections/(Curve|Gradient)"),
    ("Cameras", r"Systems/Camera|Components/Graphics/Camera|Graphics/(Camera|GameViews|Frustum)|Scene/Camera"),
    ("Import", r"Graphics/(Fbx|Gltf|Ufbx|MeshAsset|Image|Png|Texture|DefaultTexture|ModelMaterial)"),
    ("Shaders", r"Graphics/(Compute|Custom|Material|Shader|Fullscreen|PostProcessing)|Components/Graphics/(Material|PostProcessing)"),
    ("Render2D", r"Graphics/(Renderer2D|SceneSurface2D|Mesh2D|Sprite|Quad|MaskSlice|Text/)|Components/Graphics/(Sprite|Text|Terrain|MeshRenderer2D|Image)"),
    ("Render3D", r"Graphics/(Renderer3D|Lighting3D|PrimitiveMesh|Sky|SurfacePick|Weighted)|Components/Graphics/"),
    ("GPU", r"Graphics/"),
    ("SceneIO", r"Serialization/(Scene|Prefab|EntityReference)"),
    ("Storage", r"Serialization/"),
    ("Scene", r"Scene/|Systems/|Components/|Inspector/"),
    ("Bolt", r"Scripting/Bolt"),
    ("Native", r"Scripting/Native"),
    ("Managed", r"Scripting/(Managed|DotNet|ScriptCoreArtifact)"),
    ("Interop", r"Scripting/"),
    ("Math", r"Collections/|Math/|Utils/(Expression|CharConv|StringHelper|CaseInsensitive)"),
    ("Core", r"Core/|Utils/|Funke/|[^/]+$"),
]
OTHER = [
    ("Templates", r"templates/"),
    ("Packages", r"Funke-(PackageTool|Tooling/src/Packages)|Funke-EditorCore/src/Editor/.*Package"),
    ("Build", r"Funke-EditorCore/src/(Build|Project)/|Funke-EditorCore/src/Editor/(Build|PlatformBuilder)"),
    ("History", r"Funke-EditorCore/src/Undo/|Funke-EditorCore/src/Editor/(SceneRecovery|AnimationAssetEditing)"),
    ("EditorCore", r"Funke-Editor(Core|Runtime)/"),
    ("Redesign", r"Funke-UIEditor-Redesign/"),
    ("Editor", r"Funke-UIEditor/"),
    ("Player", r"Funke-Runtime/"),
    ("Launcher", r"Funke-(UI)?Launcher/"),
    ("CLI", r"Funke-CLI/"),
    ("Tooling", r"Funke-Tooling/"),
    ("Sandbox", r"Funke-Sandbox/"),
    ("Compiler", r"Funke-ScriptCompiler/|Funke-ScriptCore\.Analyzers/"),
    ("CSMath", r"Funke-ScriptCore/Source/Funke/(Math|Collections|Utility)/"),
    ("CSharp", r"Funke-ScriptCore/"),
    ("BoltMath", r"Funke-BoltScriptCore/Source/Funke/(Math|Collections|AI)/"),
    ("Bolt", r"Funke-BoltScriptCore/"),
    ("Widgets", r"packages/Funke\.UI\.CSharp/"),
    ("NativeUI", r"packages/Funke\.UI/"),
    ("Android", r"platforms/Funke\.Platform\.Android/"),
    ("Apple", r"platforms/Funke\.Platform\.(iOS|visionOS)/"),
    ("Web", r"platforms/Funke\.Platform\.Web/"),
    ("Mono", r"platforms/Funke\.ScriptRuntime\.Mono/"),
    ("Distribution", r"installer/|scripts/(Build.*Installer|PackagePosix|CopyEngine|BuildNativeSdk|packages/)"),
    ("Automation", r"scripts/|\.github/workflows/"),
    ("BuildGraph", r"premake/|cmake/|[^/]+$|Funke-Engine/(premake5\.lua|EngineModules\.json|version\.rc)"),
]
# Search signals only. Inspect the surrounding code and the caller before testing.
SIGNALS = {
    "discarded-write": r"^\s*(?:[\w.:>]+(?:Save|WriteAll|WriteMeta|Commit|Serialize)\w*|Save|WriteMeta|Commit)\s*\([^;]*\);",
    "paths": r"\.(?:generic_)?string\(\)|\b(?:CopyFile|CreateFile|LoadLibrary|MoveFile|ShellExecute)A\(",
    "numbers": r"TryParse\(|\b(?:atof|atoi|sto[fdil]|strto[df])\(|\b(?:floor|ceil|round|Round|Ceiling)\(",
    "limits": r"\b(?:size|count|length|width|height|index|capacity|offset|range|duration|time)\w*\s*[+*%/]|1e-\d+",
    "lifetime": r"\b(?:Dispose|Destroy|Unload|Invalidate|Release|Reset|Shutdown|Unregister|Cancel)\w*\(",
    "parallel": r"\b(?:async|await|thread_local|std::thread|std::async|ParallelFor\w*|Task\.Run|detach|join|Wait)\b",
    "format": r"Json|[Ss]erializ|[Pp]list|[Mm]anifest|[Ss]tamp|WriteAll|ReadAll",
    "platform": r"(?:FNK_PLATFORM|_WIN32|__APPLE__|OperatingSystem\.|sys\.platform|os\.name|CMAKE_SYSTEM)",
}


ROOTS = ("Funke-", "packages/", "platforms/", "installer/", "scripts/", "Tests/", "templates/",
         "premake/", "cmake/", ".github/workflows/")
MATRIX = ROOT / "Github-Docs/Documentation/Engine-Core/Audit-Coverage.md"


def sources():
    paths = subprocess.check_output(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=ROOT
    ).decode("utf-8").split("\0")
    for path in sorted(set(paths)):
        if not path or ("/" in path and not path.startswith(ROOTS)):
            continue
        file = ROOT / path
        if file.suffix.lower() not in EXTENSIONS and file.name != "CMakeLists.txt":
            continue
        if not file.is_file() or file.is_symlink() or path == "scripts/dev/audit_engine.py":
            continue
        if path.startswith("scripts/assets/sources/"):
            continue
        parts = {part.lower() for part in file.relative_to(ROOT).parts}
        if "benchmarks" in parts:
            group = "Benchmarks"
        elif "tests" in parts or file.name.startswith("test_"):
            group = "Tests"
        elif parts & {"fixtures", "examples"}:
            continue
        else:
            relative = path.removeprefix("Funke-Engine/src/")
            rules = ENGINE if relative != path else OTHER
            group = next((name for name, pattern in rules if re.match(pattern, relative)), "UNMAPPED")
        yield group, path, file.read_bytes().replace(b"\r\n", b"\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, help="directory for files.csv and review.csv")
    parser.add_argument("--check", action="store_true", help="compare counts and area fingerprints to the matrix")
    args = parser.parse_args()
    patterns = [(name, re.compile(expr)) for name, expr in SIGNALS.items()]
    files, hits = [], []
    digest = hashlib.sha256()
    areas = {}
    for group, path, data in sources():
        fingerprint = hashlib.sha256(data).hexdigest()
        record = f"{group}\t{path}\t{fingerprint}\n".encode()
        digest.update(record)
        if group not in areas:
            areas[group] = hashlib.sha256()
        areas[group].update(record)
        files.append((group, path, fingerprint))
        for number, line in enumerate(data.decode("utf-8-sig", "replace").splitlines(), 1):
            flags = [name for name, pattern in patterns if pattern.search(line)]
            if flags:
                hits.append((group, path, number, " ".join(flags)))
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        for name, header, rows in (("files", ("area", "path", "sha256"), files),
                                   ("review", ("area", "path", "line", "signals"), hits)):
            with (args.out / (name + ".csv")).open("w", encoding="utf-8", newline="") as stream:
                writer = csv.writer(stream)
                writer.writerow(header)
                writer.writerows(rows)
    counts = Counter(row[0] for row in files)
    matches = Counter(row[0] for row in hits)
    inventory = {name: (counts[name], matches[name], areas[name].hexdigest()[:12]) for name in sorted(counts)}
    for name, (count, matched, signature) in inventory.items():
        print(f"{name:16} {count:4} files {matched:6} matching lines {signature}")
    print(f"{len(files)} files in {len(counts)} areas, {len(hits)} matching lines, SHA256 {digest.hexdigest()}")
    if "UNMAPPED" in counts:
        raise SystemExit("Classify the unmapped files before updating the matrix.")
    if args.check:
        recorded = {}
        for line in MATRIX.read_text(encoding="utf-8").splitlines():
            columns = [field.strip() for field in line.split("|")]
            if len(columns) < 6 or not columns[2].isdigit():
                continue
            name, count, matched, signature = columns[1:5]
            if name in recorded:
                raise SystemExit(f"Duplicate matrix row for {name}")
            recorded[name] = (int(count), int(matched), signature)
        stale = sorted(k for k in inventory.keys() | recorded.keys() if inventory.get(k) != recorded.get(k))
        if stale:
            raise SystemExit("Review changed areas before updating the matrix: " + ", ".join(stale))


if __name__ == "__main__":
    main()
