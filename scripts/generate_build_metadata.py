#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[1]
VERSION_PROPS = REPO_ROOT / "Version.props"
NATIVE_HEADER = REPO_ROOT / "Funke-Engine" / "src" / "Core" / "BuildMetadata.generated.hpp"
# Kept apart from NATIVE_HEADER: that one reaches pch.hpp and may only change on a
# version bump, while the build identity changes with every working-tree edit.
BUILD_IDENTITY_HEADER = REPO_ROOT / "Funke-Engine" / "src" / "Core" / "BuildIdentity.generated.hpp"
# Hash of every engine header: an executable compiled against other headers than the loaded
# Funke-Engine.dll reports it at startup instead of crashing later (Core/EngineAbi.hpp).
ENGINE_ABI_HEADER = REPO_ROOT / "Funke-Engine" / "src" / "Core" / "EngineAbi.generated.hpp"
ENGINE_SOURCE_ROOT = REPO_ROOT / "Funke-Engine" / "src"
ENGINE_HEADER_SUFFIXES = {".hpp", ".h", ".inl"}
ENGINE_IDENTITY_PATHS = (
    "Funke-Engine/src",
    "Funke-Engine/version.rc",
    "Funke-Engine/premake5.lua",
    "Funke-Engine/EngineModules.json",
    "External",
    "Dependencies.lua",
    "premake5.lua",
    "premake",
    "cmake",
    "Directory.Build.props",
    "Directory.Build.targets",
    "Version.props",
    "scripts/generate_build_metadata.py",
    "scripts/vendor_patches.py",
    "scripts/dawn",
    "scripts/sdl",
)
MANAGED_PROPS = REPO_ROOT / "build" / "BuildMetadata.props"
MANAGED_RC = REPO_ROOT / "build" / "ManagedVersion.rc"
METADATA_JSON = REPO_ROOT / "build" / "BuildMetadata.json"
CHANGELOG = REPO_ROOT / "CHANGELOG.md"
PATCH_MANAGED_SUBMODULES = {
    "External/ImGuizmo",
    "External/box2d",
    "External/entt",
    "External/imgui",
    "External/tracy",
}
SEMVER_PATTERN = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?"
    r"(?:\+([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$"
)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Generate immutable Funke build metadata.")
    parser.add_argument("--tag", help="Require this release tag to equal v<FunkeVersion>.")
    parser.add_argument(
        "--require-clean",
        action="store_true",
        help="Fail when tracked or untracked repository files are dirty.",
    )
    parser.add_argument(
        "--identity-scope",
        choices=("repository", "engine"),
        default="repository",
        help="Use engine inputs for local iteration; CI and release arguments always use the whole repository.",
    )
    parser.add_argument(
        "--github-output",
        type=Path,
        help="Append version, build_id, commit, and artifact names to this GitHub output file.",
    )
    return parser.parse_args()


def run_git(*arguments: str) -> str:
    result = subprocess.run(
        ["git", *arguments],
        cwd=REPO_ROOT,
        check=False,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if result.returncode != 0:
        detail = result.stderr.strip() or "unknown git error"
        raise RuntimeError(f"git {' '.join(arguments)} failed: {detail}")
    return result.stdout.rstrip()


def run_git_bytes(*arguments: str) -> bytes:
    result = subprocess.run(
        ["git", *arguments],
        cwd=REPO_ROOT,
        check=False,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    if result.returncode != 0:
        detail = result.stderr.decode("utf-8", errors="replace").strip() or "unknown git error"
        raise RuntimeError(f"git {' '.join(arguments)} failed: {detail}")
    return result.stdout


def repository_status(paths: tuple[str, ...] = ()) -> str:
    status = run_git("status", "--porcelain=v1", "--untracked-files=all", "--", *paths)
    visible_lines: list[str] = []
    for line in status.splitlines():
        path = line[3:] if len(line) > 3 else ""
        patch_managed = line[:2] in {" M", " m"} and path in PATCH_MANAGED_SUBMODULES
        if not patch_managed:
            visible_lines.append(line)
    return "\n".join(visible_lines)


def calculate_dirty_fingerprint(status: str, paths: tuple[str, ...] = ()) -> str:
    digest = hashlib.sha256()
    digest.update(status.encode("utf-8"))
    digest.update(run_git_bytes("diff", "--binary", "--no-ext-diff", "--ignore-submodules=dirty", "HEAD", "--", *paths))
    untracked = run_git_bytes("ls-files", "--others", "--exclude-standard", "-z", "--", *paths)
    for raw_path in sorted(path for path in untracked.split(b"\0") if path):
        digest.update(b"\0path\0")
        digest.update(raw_path)
        path = REPO_ROOT / raw_path.decode("utf-8", errors="surrogateescape")
        if path.is_symlink():
            digest.update(os.readlink(path).encode("utf-8", errors="surrogateescape"))
            continue
        with path.open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                digest.update(chunk)
    return digest.hexdigest()[:12]


def calculate_engine_abi() -> str:
    digest = hashlib.sha256()
    headers = sorted(
        path for path in ENGINE_SOURCE_ROOT.rglob("*")
        if path.suffix in ENGINE_HEADER_SUFFIXES and path.is_file() and ".generated." not in path.name
    )
    for path in headers:
        digest.update(path.relative_to(ENGINE_SOURCE_ROOT).as_posix().encode("utf-8"))
        digest.update(b"\0")
        digest.update(path.read_bytes().replace(b"\r\n", b"\n"))
        digest.update(b"\0")
    return digest.hexdigest()[:16]


def read_version() -> tuple[str, int, int, int]:
    try:
        root = ET.parse(VERSION_PROPS).getroot()
    except (OSError, ET.ParseError) as error:
        raise RuntimeError(f"Cannot read {VERSION_PROPS}: {error}") from error

    properties = {
        element.tag: element.text.strip()
        for element in root.iter()
        if element.text and element.text.strip()
    }
    version = properties.get("FunkeVersion", "")
    match = SEMVER_PATTERN.fullmatch(version)
    if not match:
        raise RuntimeError(f"FunkeVersion must be SemVer; found {version!r} in {VERSION_PROPS}")
    major, minor, patch = (int(match.group(index)) for index in range(1, 4))
    expected_managed_version = f"{major}.{minor}.{patch}.0"
    required_properties = {
        "Version": "$(FunkeVersion)",
        "AssemblyVersion": expected_managed_version,
        "FileVersion": expected_managed_version,
        "Product": "Funke",
    }
    for name, expected in required_properties.items():
        actual = properties.get(name, "")
        if actual != expected:
            raise RuntimeError(
                f"{name} must be {expected!r} for FunkeVersion {version!r}; found {actual!r}."
            )
    return version, major, minor, patch


def xml_escape(value: str) -> str:
    return (
        value.replace("&", "&amp;")
        .replace("<", "&lt;")
        .replace(">", "&gt;")
        .replace('"', "&quot;")
        .replace("'", "&apos;")
    )


def c_escape(value: str) -> str:
    return value.replace("\\", "\\\\").replace('"', '\\"')


def write_if_changed(path: Path, content: str) -> None:
    encoded = content.encode("utf-8")
    if path.is_file() and path.read_bytes() == encoded:
        return

    path.parent.mkdir(parents=True, exist_ok=True)
    handle, temporary_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    temporary_path = Path(temporary_name)
    try:
        with os.fdopen(handle, "wb") as stream:
            stream.write(encoded)
        os.replace(temporary_path, path)
    finally:
        temporary_path.unlink(missing_ok=True)


def main() -> int:
    args = parse_args()
    try:
        version, major, minor, patch = read_version()
        repository_commit = run_git("rev-parse", "HEAD")
        ci_build = any(os.environ.get(name, "").lower() in {"true", "1"} for name in ("CI", "GITHUB_ACTIONS", "TF_BUILD"))
        identity_scope = "repository" if ci_build or args.tag or args.require_clean or args.github_output else args.identity_scope
        identity_paths = ENGINE_IDENTITY_PATHS if identity_scope == "engine" else ()
        commit = (
            run_git("log", "-1", "--format=%H", "HEAD", "--", *identity_paths)
            if identity_paths else repository_commit
        )
        if not re.fullmatch(r"[0-9a-fA-F]{40,64}", commit):
            raise RuntimeError(f"Build commit must be a full Git object ID; found {commit!r}")
        commit = commit.lower()

        status = repository_status(identity_paths)
        dirty = bool(status)
        if args.require_clean and dirty:
            raise RuntimeError("Release metadata requires a clean repository checkout.")

        if args.tag and args.tag != f"v{version}":
            raise RuntimeError(
                f"Release tag {args.tag!r} does not match FunkeVersion {version!r}; expected v{version}."
            )
        if args.tag:
            tag_commit = run_git("rev-list", "-n", "1", args.tag).lower()
            if tag_commit != commit:
                raise RuntimeError(
                    f"Release tag {args.tag!r} points to {tag_commit}, not build commit {commit}."
                )
            try:
                changelog = CHANGELOG.read_text(encoding="utf-8")
            except OSError as error:
                raise RuntimeError(f"Cannot read release notes at {CHANGELOG}: {error}") from error
            heading = re.compile(rf"^## \[{re.escape(version)}\](?:\s|$)", re.MULTILINE)
            if not heading.search(changelog):
                raise RuntimeError(f"CHANGELOG.md has no release section for {version}.")
            pending = sorted(p for p in (REPO_ROOT / "changes").rglob("*.md") if p.name.lower() != "readme.md")
            if pending:
                raise RuntimeError(
                    f"{len(pending)} changelog fragment(s) in changes/ are not in CHANGELOG.md yet; "
                    "run python scripts/dev/Changelog.py assemble before the release.")

        short_commit = commit[:12]
        separator = "." if "+" in version else "+"
        build_id = f"{version}{separator}{short_commit}"
        if identity_scope == "engine":
            build_id += ".dev.engine"
        dirty_fingerprint = ""
        if dirty:
            dirty_fingerprint = calculate_dirty_fingerprint(status, identity_paths)
            build_id += f".dirty.{dirty_fingerprint}"

        system = platform.system()
        if system in ("Darwin", "Linux"):
            label = "macOS" if system == "Darwin" else "Linux"
            arch = "arm64" if platform.machine().lower() in ("aarch64", "arm64") else "x64"
            archive_name = f"Funke-Editor-{version}-{label}-{arch}.tar.gz"
            symbols_name = None
        else:
            archive_name = f"Funke-Editor-{version}-Windows-x64.zip"
            symbols_name = f"Funke-Editor-{build_id}-Windows-x64-symbols.zip"

        native = (
            "#ifndef FNK_BUILD_METADATA_GENERATED\n"
            "#define FNK_BUILD_METADATA_GENERATED\n\n"
            f"#define FNK_VERSION \"{c_escape(version)}\"\n"
            f"#define FNK_VERSION_MAJOR {major}\n"
            f"#define FNK_VERSION_MINOR {minor}\n"
            f"#define FNK_VERSION_PATCH {patch}\n"
            f"#define FNK_VERSION_RESOURCE {major},{minor},{patch},0\n\n"
            "#endif\n"
        )
        build_identity = (
            "#ifndef FNK_BUILD_IDENTITY_GENERATED\n"
            "#define FNK_BUILD_IDENTITY_GENERATED\n\n"
            f"#define FNK_BUILD_ID \"{c_escape(build_id)}\"\n"
            f"#define FNK_BUILD_COMMIT \"{c_escape(commit)}\"\n"
            f"#define FNK_BUILD_DIRTY {1 if dirty else 0}\n\n"
            "#endif\n"
        )
        engine_abi = (
            "#ifndef FNK_ENGINE_ABI_GENERATED\n"
            "#define FNK_ENGINE_ABI_GENERATED\n\n"
            f"#define FNK_ENGINE_ABI \"{calculate_engine_abi()}\"\n\n"
            "#endif\n"
        )
        managed = (
            "<Project>\n"
            "  <PropertyGroup>\n"
            "    <FunkeBuildMetadataGenerated>true</FunkeBuildMetadataGenerated>\n"
            f"    <InformationalVersion>{xml_escape(build_id)}</InformationalVersion>\n"
            "    <IncludeSourceRevisionInInformationalVersion>false</IncludeSourceRevisionInInformationalVersion>\n"
            f"    <RepositoryCommit>{xml_escape(commit)}</RepositoryCommit>\n"
            f"    <SourceRevisionId>{xml_escape(commit)}</SourceRevisionId>\n"
            "  </PropertyGroup>\n"
            "</Project>\n"
        )
        managed_rc = (
            '#define FNK_FILE_DESCRIPTION "Funke Managed Assembly"\n'
            '#define FNK_INTERNAL_NAME "Funke-Managed"\n'
            '#define FNK_ORIGINAL_FILENAME "Funke-Managed.dll"\n'
            '#include "../Funke-Engine/src/Core/VersionResource.rcinc"\n'
        )
        metadata = {
            "schemaVersion": 1,
            "product": "Funke",
            "version": version,
            "buildId": build_id,
            "commit": commit,
            "identityScope": identity_scope,
            "repositoryCommit": repository_commit,
            "dirty": dirty,
            "dirtyFingerprint": dirty_fingerprint or None,
            "archiveName": archive_name,
            "symbolsArchiveName": symbols_name,
        }

        write_if_changed(NATIVE_HEADER, native)
        write_if_changed(BUILD_IDENTITY_HEADER, build_identity)
        write_if_changed(ENGINE_ABI_HEADER, engine_abi)
        write_if_changed(MANAGED_PROPS, managed)
        write_if_changed(MANAGED_RC, managed_rc)
        write_if_changed(METADATA_JSON, json.dumps(metadata, indent=2) + "\n")

        if args.github_output:
            output = (
                f"version={version}\n"
                f"build_id={build_id}\n"
                f"commit={commit}\n"
                f"archive_name={archive_name}\n"
                f"symbols_archive_name={symbols_name or ''}\n"
            )
            args.github_output.parent.mkdir(parents=True, exist_ok=True)
            with args.github_output.open("a", encoding="utf-8", newline="\n") as stream:
                stream.write(output)

        print(f"[build-metadata] {build_id} ({commit})")
        return 0
    except RuntimeError as error:
        print(f"[build-metadata] ERROR: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
