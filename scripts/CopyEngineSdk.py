#!/usr/bin/env python3
"""Materialize a self-contained EngineSDK folder next to the Launcher.

Shared by desktop postbuild steps and the Windows CopyEngineSdk.bat wrapper. The result lets a
packaged Launcher folder create projects, build project packages and export games without the source tree:

    <launcher dir>/                 Funke-Editor, Funke-Runtime, funke, Funke-PackageTool, ScriptCore, ...
    <launcher dir>/EngineSDK/       engine headers, External headers, premake, licenses, engine library
    <launcher dir>/EngineSDK/Runtime-Development, Runtime-Dist   runtimes the editor exports games from

Usage:
    python3 scripts/CopyEngineSdk.py <sdk dir> <engine root> <config bin dir>
"""

from __future__ import annotations

import fnmatch
import argparse
import json
import os
import platform
import shutil
import stat
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sdk_manifest

IS_MAC = platform.system() == "Darwin"
EXE = ".exe" if os.name == "nt" else ""


def shared_lib(stem: str) -> str:
    if os.name == "nt":
        return f"{stem}.dll"
    return f"lib{stem}.dylib" if IS_MAC else f"lib{stem}.so"


SDL_LIB = "SDL3.dll" if os.name == "nt" else ("libSDL3.0.dylib" if IS_MAC else "libSDL3.so.0")
DAWN_LIB = None if os.name == "nt" else shared_lib("webgpu_dawn")
ENGINE_LIB = shared_lib("Funke-Engine")
TRACY_LIB = shared_lib("Tracy")

SCRIPT_CORE_RUNTIME_FILES = (
    "Funke-ScriptCore.dll",
    "Funke-ScriptCore.runtimeconfig.json",
    "Funke-ScriptCore.deps.json",
)
# IntelliSense docs; optional like in CopyEngineSdk.bat.
SCRIPT_CORE_DOCS = "Funke-ScriptCore.xml"
# Index behind `funke api`; optional like the docs.
SCRIPT_CORE_API_INDEX = "Funke-ScriptCore.api.json"
# FNK script analyzer and the props game projects import to load it; optional like the docs.
SCRIPT_CORE_ANALYZER_FILES = ("Funke-ScriptCore.Analyzers.dll", "Funke-ScriptCore.props")

EXTERNAL_DIRS = (
    "spdlog/include", "glm", "entt/src", "stb", "magic_enum/include", "rapidxml", "SDL/include",
    "dawn/include", "dawn/build/gen/include", "miniaudio", "box2d/include",
    "dotnet",
)

LICENSES = (
    ("", "Funke", "LICENSE.txt"),
    ("", "Funke", "THIRD_PARTY_LICENSES.md"),
    ("scripts/unicode", "Unicode", "UNICODE-LICENSE.txt"),
    ("External/box2d", "Box2D", "LICENSE"),
    ("External/JoltPhysics", "JoltPhysics", "LICENSE"),
    ("External/entt", "EnTT", "LICENSE"),
    ("External/glm", "GLM", "copying.txt"),
    ("External/harfbuzz", "HarfBuzz", "COPYING"),
    ("External/SheenBidi", "SheenBidi", "LICENSE"),
    ("External/SheenBidi", "SheenBidi", "NOTICE"),
    ("External/SDL", "SDL3", "LICENSE.txt"),
    ("External/imgui", "Dear-ImGui", "LICENSE.txt"),
    ("External/ImGuizmo", "ImGuizmo", "LICENSE"),
    ("External/md4c", "MD4C", "LICENSE.md"),
    ("External/magic_enum", "magic_enum", "LICENSE"),
    ("External/miniaudio", "miniaudio", "LICENSE"),
    ("External/kemar", "KEMAR", "LICENSE"),
    ("External/spdlog", "spdlog", "LICENSE"),
    ("External/stb", "stb", "LICENSE"),
    ("External/ufbx", "ufbx", "LICENSE"),
    ("vendor/lz4", "LZ4", "LICENSE"),
    ("vendor/zstd", "Zstandard", "LICENSE"),
    ("External/tracy", "Tracy", "LICENSE"),
    ("External/dawn", "Dawn", "LICENSE"),
    ("External/concurrentqueue", "concurrentqueue", "LICENSE.md"),
    ("External/rapidxml", "RapidXML", "LICENSE.txt"),
    ("Funke-Runtime/FunkeAssets/Fonts", "Fonts", "LICENSES.md"),
    ("Funke-Runtime/FunkeAssets/Fonts", "Fonts", "OFL-1.1.txt"),
    ("Funke-Runtime/FunkeAssets/Fonts", "Fonts", "OFL-Rubik.txt"),
    ("Funke-Runtime/FunkeAssets/Fonts", "Fonts", "OFL-NotoSansCJK.txt"),
    # Pinned instead of the build machine's .NET root, whose LICENSE.txt differs by OS (vendor/licenses/README.md).
    ("vendor/licenses/DotNet", "DotNet", "LICENSE.txt"),
    ("vendor/licenses/DotNet", "DotNet", "ThirdPartyNotices.txt"),
    ("vendor/licenses/Premake", "Premake", "LICENSE.txt"),
    ("vendor/licenses/Premake", "Premake", "Lua-LICENSE.txt"),
    ("vendor/licenses/Premake", "Premake", "curl-COPYING.txt"),
    ("vendor/licenses/Premake", "Premake", "zlib-LICENSE.txt"),
    ("vendor/licenses/Premake", "Premake", "libzip-LICENSE.txt"),
    ("vendor/licenses/Premake", "Premake", "mbedtls-LICENSE.txt"),
)
DAWN_LICENSE_PATTERNS = ("LICENSE*", "NOTICE*", "COPYING*", "ThirdPartyNotices.txt")


class SdkError(RuntimeError):
    pass


def prune_retired_dependencies(sdk: Path) -> None:
    sdk = sdk.resolve()
    external = sdk / "External"
    retired = [external / "Index-Physics", external / "Funke-Physics", external / "glad", sdk / "Index-Engine"]

    def validate(path: Path) -> None:
        attributes = path.lstat()
        if path.is_symlink() or getattr(attributes, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise SdkError(f"refusing to traverse linked SDK dependency: {path}")
        resolved = path.resolve()
        if not resolved.is_relative_to(sdk) or resolved == sdk:
            raise SdkError(f"retired dependency escapes SDK: {path}")

    try:
        if os.path.lexists(external):
            validate(external)
        targets = [path for path in retired if os.path.lexists(path)]
        for target in targets:
            pending = [target]
            while pending:
                path = pending.pop()
                validate(path)
                if path.is_dir():
                    pending.extend(path.iterdir())
        for target in targets:
            if target.is_dir():
                shutil.rmtree(target)
            else:
                target.unlink()
    except OSError as error:
        raise SdkError(f"could not remove retired SDK dependency: {error}") from error


# Staging is incremental: unchanged files are left alone and every owned tree is pruned afterwards to exactly
# what this run staged. Deleting and re-copying the whole SDK took ~14 s on every Launcher build.
_staged_files: set[str] = set()
_staged_dirs: set[str] = set()


def _key(path) -> str:
    return os.path.normcase(os.path.abspath(path))


def _make_writable_and(action, path) -> None:
    try:
        action(path)
    except PermissionError:
        os.chmod(path, stat.S_IWRITE)
        action(path)


def copy_file(source: Path, destination: Path, required: bool = True, compiled: bool = False) -> bool:
    """`compiled` marks sources and headers that project workspaces compile. A changed one is stamped with the
    staging time: with its original, older time a project keeps objects built from the previous version and links
    two struct layouts into one library."""
    if not source.is_file():
        if required:
            raise SdkError(f"required file missing at {source}")
        return False
    _staged_files.add(_key(destination))
    # copy2 keeps timestamps, so a matching size and mtime means the previous run already copied this file.
    try:
        current, wanted = destination.lstat(), source.stat()
        if stat.S_ISREG(current.st_mode) and current.st_size == wanted.st_size and current.st_mtime_ns == wanted.st_mtime_ns:
            return True
        if compiled and stat.S_ISREG(current.st_mode) and current.st_size == wanted.st_size \
                and source.read_bytes() == destination.read_bytes():
            return True
    except FileNotFoundError:
        pass
    destination.parent.mkdir(parents=True, exist_ok=True)
    # copy2 keeps the executable bit and timestamps.
    _make_writable_and(lambda path: shutil.copy2(source, path), destination)
    if compiled:
        _make_writable_and(os.utime, destination)
    return True


def copy_files(source_dir: Path, destination_dir: Path, names, required: bool = True) -> None:
    for name in names:
        copy_file(source_dir / name, destination_dir / name, required)


def refuse_links(sdk: Path) -> None:
    """Fails if anything below sdk is a symlink or reparse point (one walk; scandir caches the attributes)."""
    pending = [str(sdk)]
    while pending:
        with os.scandir(pending.pop()) as entries:
            for entry in entries:
                info = entry.stat(follow_symlinks=False)
                if entry.is_symlink() or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                    relative = Path(entry.path).relative_to(sdk).as_posix()
                    raise ValueError(f"SDK path contains a link or reparse point: {relative}")
                if entry.is_dir(follow_symlinks=False):
                    pending.append(entry.path)


def prune(root: Path) -> None:
    """Removes everything under root that this run did not stage, root included once it is empty."""
    if not os.path.lexists(root):
        return
    if sdk_manifest.is_link(root):
        raise SdkError(f"refusing to prune linked SDK path: {root}")
    if not root.is_dir():
        if _key(root) not in _staged_files:
            _make_writable_and(os.unlink, root)
        return
    # Links are refused before anything is deleted, so a junction can never lead the deletion outside the SDK.
    for directory, subdirs, _ in os.walk(root):
        for name in subdirs:
            if sdk_manifest.is_link(Path(directory) / name):
                raise SdkError(f"refusing to prune linked SDK path: {Path(directory) / name}")
    for directory, _, files in os.walk(root, topdown=False):
        for name in files:
            path = os.path.join(directory, name)
            if _key(path) not in _staged_files:
                _make_writable_and(os.unlink, path)
        if _key(directory) not in _staged_dirs and not os.listdir(directory):
            os.rmdir(directory)


def mirror(source: Path, destination: Path) -> None:
    for directory, subdirs, files in os.walk(source):
        subdirs[:] = [d for d in subdirs if d != ".git"]
        target = destination / Path(directory).relative_to(source)
        target.mkdir(parents=True, exist_ok=True)
        _staged_dirs.add(_key(target))
        for name in files:
            copy_file(Path(directory) / name, target / name)
    prune(destination)


# Build and test outputs of engine packages; prebuilt binaries ship in `Bin/<platform>` and stay.
PACKAGE_EXCLUDES = {".git", "bin", "obj", "tests"}


def stage_engine_packages(source: Path, destination: Path) -> None:
    """Engine packages ship as sources: the editor reads their manifests to resolve dependencies, and project
    package workspaces build them. Each package folder is mirrored on its own so packages added to the SDK
    by other means stay."""
    if not source.is_dir():
        return
    for package in sorted(source.iterdir()):
        if not (package / "funke-package.lua").is_file():
            continue
        target = destination / package.name
        for directory, subdirs, files in os.walk(package):
            subdirs[:] = sorted(d for d in subdirs if d not in PACKAGE_EXCLUDES)
            staged = target / Path(directory).relative_to(package)
            staged.mkdir(parents=True, exist_ok=True)
            _staged_dirs.add(_key(staged))
            for name in files:
                copy_file(Path(directory) / name, staged / name, compiled=True)
        prune(target)


def stage_headers(source: Path, destination: Path) -> None:
    for path in source.rglob("*"):
        if ".git" not in path.parts and path.is_file() and path.suffix.lower() in sdk_manifest.HEADER_SUFFIXES:
            copy_file(path, destination / path.relative_to(source), compiled=True)


def stage_licenses(root: Path, licenses_dir: Path) -> None:
    for relative, folder, name in LICENSES:
        copy_file(root / relative / name, licenses_dir / folder / name)

    dawn_third_party = root / "External" / "dawn" / "third_party"
    if not dawn_third_party.is_dir():
        raise SdkError(f"Dawn third-party licenses missing at {dawn_third_party}")
    for directory, subdirs, files in os.walk(dawn_third_party):
        subdirs[:] = [d for d in subdirs if d != ".git"]
        for name in files:
            if any(fnmatch.fnmatch(name, pattern) for pattern in DAWN_LICENSE_PATTERNS):
                source = Path(directory) / name
                copy_file(source, licenses_dir / "Dawn-Third-Party" / source.relative_to(dawn_third_party))
    prune(licenses_dir)


def stage_runtime(runtime_dir: Path, script_core_dir: Path, licenses_dir: Path, destination: Path) -> bool:
    if not (runtime_dir / f"Funke-Runtime{EXE}").is_file():
        return False
    # Named files plus FunkeAssets only, so files left by running a game from that folder never leak in.
    copy_files(runtime_dir, destination, [f"Funke-Runtime{EXE}", ENGINE_LIB, SDL_LIB])
    if DAWN_LIB:
        copy_file(runtime_dir / DAWN_LIB, destination / DAWN_LIB)
    copy_file(runtime_dir / TRACY_LIB, destination / TRACY_LIB, required=False)
    copy_file(runtime_dir / "nethost.dll", destination / "nethost.dll", required=False)
    if IS_MAC:
        copy_file(runtime_dir / "libnethost.dylib", destination / "libnethost.dylib")
    copy_files(script_core_dir, destination, SCRIPT_CORE_RUNTIME_FILES)
    mirror(runtime_dir / "FunkeAssets", destination / "FunkeAssets")
    mirror(licenses_dir, destination / "Licenses")
    prune(destination)
    platform_name = "windows" if os.name == "nt" else ("macosx" if IS_MAC else "linux")
    sdk_manifest.validate_runtime(destination.parent, destination.name, platform_name)
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("bin_dir", type=Path)
    parser.add_argument("--binary-only", action="store_true", help="Omit optional native headers and link libraries")
    parser.add_argument("--release-variant", action="append", default=[],
                        help="Include a freshly built Dist module variant (repeatable)")
    args = parser.parse_args()
    for variant in args.release_variant:
        if not sdk_manifest.is_runtime_variant(variant) or "-nocsharp" in variant:
            parser.error(f"Expected a managed runtime variant, got {variant!r}")
    _staged_files.clear()
    _staged_dirs.clear()
    sdk, root, bin_dir = args.sdk.absolute(), args.root.resolve(), args.bin_dir.resolve()
    if sdk.name != "EngineSDK" or sdk == root or root.is_relative_to(sdk) or sdk.is_relative_to(root / "Funke-Engine"):
        raise SdkError("SDK target must be a dedicated EngineSDK directory outside engine sources")
    if os.path.lexists(sdk) and sdk_manifest.is_link(sdk):
        raise SdkError("refusing linked SDK directory")
    sdk = sdk.resolve()
    launcher_dir = sdk.parent
    prune_retired_dependencies(sdk)
    sdk.mkdir(parents=True, exist_ok=True)
    # Validate every destination before any mirror/delete follows an existing junction.
    refuse_links(sdk)
    # Trees this script owns end up holding exactly what this run stages; they are pruned at the end.
    owned = ["Funke-Engine", "Funke-ScriptCore", "bin", "Runtime-Development", "Runtime-Dist", "Runtime-Debug",
             "Runtime-Variants"]
    if args.binary_only:
        owned.append("External")
    for relative in owned:
        sdk_manifest.contained_path(sdk, relative)

    # --- Flat host applications next to the Launcher.
    # The editor of earlier versions: a copy left from an older build must not reach a release.
    try:
        prune(launcher_dir / f"Funke-Editor{EXE}")
    except OSError as error:
        print(f"[CopyEngineSdk] warning: could not remove the old Funke-Editor{EXE}: {error}", file=sys.stderr)
    # Missing after a launcher-only build; release packaging checks that it is there.
    copy_file(bin_dir / "Funke-Editor" / f"Funke-Editor{EXE}", launcher_dir / f"Funke-Editor{EXE}", required=False)
    copy_file(bin_dir / "Funke-Runtime" / f"Funke-Runtime{EXE}", launcher_dir / f"Funke-Runtime{EXE}")
    copy_file(bin_dir / "Funke-CLI" / f"funke{EXE}", launcher_dir / f"funke{EXE}", required=False)
    copy_files(bin_dir / "Funke-ScriptCore", launcher_dir, SCRIPT_CORE_RUNTIME_FILES)
    copy_file(bin_dir / "Funke-ScriptCore" / SCRIPT_CORE_DOCS, launcher_dir / SCRIPT_CORE_DOCS, required=False)
    copy_file(bin_dir / "Funke-ScriptCore" / SCRIPT_CORE_API_INDEX, launcher_dir / SCRIPT_CORE_API_INDEX, required=False)
    copy_files(bin_dir / "Funke-ScriptCompiler", launcher_dir / "ScriptCompiler",
               ("Funke-ScriptCompiler.dll", "Funke-ScriptCompiler.deps.json", "Funke-ScriptCompiler.runtimeconfig.json"),
               required=False)
    copy_file(root / "build" / "BuildMetadata.json", launcher_dir / "BuildMetadata.json", required=False)
    # `funke schema` reads these next to the executable.
    mirror(root / "Funke-CLI" / "schemas", launcher_dir / "schemas")
    copy_files(bin_dir / "Funke-PackageTool", launcher_dir,
               (f"Funke-PackageTool{EXE}", "Funke-PackageTool.dll", "Funke-PackageTool.runtimeconfig.json",
                "Funke-PackageTool.deps.json"))

    # Native headers retain the include paths used by existing native projects.
    if not args.binary_only:
        stage_headers(root / "Funke-Engine" / "src", sdk / "Funke-Engine" / "src")
        catalog = Path(sdk_manifest.NATIVE_CATALOG)
        copy_file(root / catalog, sdk / catalog)
    mirror(root / "templates", sdk / "templates")

    # ScriptCore is consumed as an assembly; no source project is distributed.
    copy_files(bin_dir / "Funke-ScriptCore", sdk / "Funke-ScriptCore", SCRIPT_CORE_RUNTIME_FILES)
    copy_file(bin_dir / "Funke-ScriptCore" / SCRIPT_CORE_DOCS, sdk / "Funke-ScriptCore" / SCRIPT_CORE_DOCS, required=False)
    copy_file(bin_dir / "Funke-ScriptCore" / SCRIPT_CORE_API_INDEX, sdk / "Funke-ScriptCore" / SCRIPT_CORE_API_INDEX,
              required=False)
    for name in SCRIPT_CORE_ANALYZER_FILES:
        copy_file(bin_dir / "Funke-ScriptCore" / name, sdk / "Funke-ScriptCore" / name, required=False)

    # --- Project-local package build tooling.
    copy_file(root / "vendor" / "bin" / f"premake5{EXE}", sdk / f"premake5{EXE}")
    copy_files(root / "premake", sdk / "premake",
               ("project-packages.lua", "package-loader.lua", "fix_csharp_platforms.lua", "architecture.lua", "compat.lua"))
    copy_files(root / "scripts" / "packages", sdk / "scripts" / "packages",
               ("NewPackage.py", "RemovePackage.py", "BumpPackageVersion.py", "WriteNativeAbi.py"))
    copy_file(root / "scripts" / "BuildProjectPackages.ps1", sdk / "scripts" / "BuildProjectPackages.ps1", required=False)
    stage_engine_packages(root / "packages", sdk / "packages")

    # --- Vendored headers the NativeScripts CMakeLists and native packages reference.
    if not args.binary_only:
        for relative in EXTERNAL_DIRS:
            source = root / "External" / relative
            if source.is_dir():
                sdk_manifest.contained_path(sdk, "External/" + relative)
                stage_headers(source, sdk / "External" / relative)
                prune(sdk / "External" / relative)

    # --- Engine library for the active config and Dist (native packages link it).
    cfg_plat = bin_dir.name
    platform_name, architecture = cfg_plat.split("-", 2)[1:]
    link_files = (ENGINE_LIB, "Funke-Engine.lib") if os.name == "nt" else (ENGINE_LIB,)
    if not args.binary_only:
        copy_files(bin_dir / "Funke-Engine", sdk / "bin" / cfg_plat / "Funke-Engine", link_files)
        # A project can reuse an engine build only with its matching source and ABI fingerprints.
        for package in bin_dir.glob("Pkg.*.Native"):
            library = package / (package.name + ".dll")
            metadata = library.with_suffix(".dll.funkeabi")
            if library.is_file() and metadata.is_file() and b"reuse_sha256=" in metadata.read_bytes():
                copy_files(package, sdk / "bin" / cfg_plat / package.name, (library.name, metadata.name))
    dist_plat = "Dist-" + cfg_plat.split("-", 1)[1]
    dist_engine = root / "bin" / dist_plat / "Funke-Engine"
    if not args.binary_only and (dist_engine / ENGINE_LIB).is_file():
        copy_files(dist_engine, sdk / "bin" / dist_plat / "Funke-Engine", link_files)

    licenses_dir = sdk / "Licenses"
    stage_licenses(root, licenses_dir)

    # --- Runtimes the editor exports games from without a source tree.
    runtimes = {}
    if stage_runtime(bin_dir / "Funke-Runtime", bin_dir / "Funke-ScriptCore", licenses_dir,
                     sdk / "Runtime-Development"):
        runtimes["Development"] = "Runtime-Development"
    else:
        print(f"CopyEngineSdk: active-config runtime missing at {bin_dir / 'Funke-Runtime'}; "
              "Runtime-Development not bundled", file=sys.stderr)
    dist_bin = root / "bin" / dist_plat
    if stage_runtime(dist_bin / "Funke-Runtime", dist_bin / "Funke-ScriptCore", licenses_dir,
                     sdk / "Runtime-Dist"):
        runtimes["Release"] = "Runtime-Dist"
    else:
        print(f"CopyEngineSdk: Dist runtime missing at {dist_bin / 'Funke-Runtime'}; Runtime-Dist not bundled",
              file=sys.stderr)
    if cfg_plat.startswith("Debug-"):
        stage_runtime(bin_dir / "Funke-Runtime", bin_dir / "Funke-ScriptCore", licenses_dir, sdk / "Runtime-Debug")
        runtimes["Debug"] = "Runtime-Debug"
    # Only include explicitly requested builds. Other variants in bin/ can be from older engine revisions.
    variants = {}
    for variant in args.release_variant:
        source = root / "bin" / f"{dist_plat}-{variant}" / "Funke-Runtime"
        relative = f"Runtime-Variants/{variant}/Dist"
        if not stage_runtime(source, dist_bin / "Funke-ScriptCore", licenses_dir, sdk / relative):
            raise SdkError(f"Missing requested runtime variant at {source}")
        variants[variant] = {"Release": relative}
    for relative in owned:
        prune(sdk / relative)
    metadata = json.loads((launcher_dir / "BuildMetadata.json").read_text(encoding="utf-8-sig"))
    sdk_manifest.write_manifest(sdk, metadata["version"], platform_name, architecture, not args.binary_only, runtimes, variants)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (SdkError, OSError, ValueError) as error:
        print(f"CopyEngineSdk: {error}", file=sys.stderr)
        sys.exit(1)
