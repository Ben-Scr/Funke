#!/usr/bin/env python3
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[1]
PATCH_ROOT = REPO_ROOT / "premake" / "patches" / "vendor"


@dataclass(frozen=True)
class PatchedFile:
    path: str
    base_blob: str
    patched_blob: str


@dataclass(frozen=True)
class VendorPatch:
    name: str
    submodule: str
    pinned_commit: str
    patch_file: str
    files: tuple[PatchedFile, ...]


PATCHES = (
    VendorPatch(
        name="Tracy Windows retired thread heap cleanup",
        submodule="External/tracy",
        pinned_commit="9965aff723ce871e64819ecfb56ea8647997a3e0",
        patch_file="tracy-windows-thread-heaps.patch",
        files=(
            PatchedFile(
                "public/client/tracy_rpmalloc.cpp",
                "c43b8cab9b7b6a5c9b9f556747a9ddd82d81c70c",
                "7212dacadc9023d5acee9bee4dbdc4ec3cf1928e",
            ),
        ),
    ),
    VendorPatch(
        name="Box2D split-island tie-break and ordered proxy moves",
        submodule="External/box2d",
        pinned_commit="8c65dcb91a5e8fbce53492c169cb4460b53b0b54",
        patch_file="box2d-split-island-tie-break.patch",
        files=(
            PatchedFile(
                "src/dynamic_tree.c",
                "07a1c7793dda7ccdedb3a0d8a66ec2e2add1f9c1",
                "1af36ee09b793809179890b7e96508b06ddfc353",
            ),
            PatchedFile(
                "src/solver.c",
                "03f0e80e71d6bf9d14b64b87e6bb39bfb466c8e6",
                "759cadc28da742c5261e6fc19a3ba433e35d30ed",
            ),
        ),
    ),
    VendorPatch(
        name="EnTT entity bit split and staged bulk storage",
        submodule="External/entt",
        pinned_commit="1333fa53129e7cfded5a9640c4336a254049917b",
        patch_file="entt-funke-entity-bits.patch",
        files=(
            PatchedFile(
                "src/entt/container/dense_map.hpp",
                "5165f897faedac665d6f089dffe8f351b0b501c2",
                "295be4799f73ef632f97615cf0d0442dca5e11c4",
            ),
            PatchedFile(
                "src/entt/entity/entity.hpp",
                "7123b780f5cea6b1fa88d94c0f13424589639091",
                "06c6e2887e8c209bb1aeeab12e032f7908f53174",
            ),
            PatchedFile(
                "src/entt/entity/sparse_set.hpp",
                "0bdfc0b17156d97fde3e64f4a28054350d422a64",
                "8f67d656ce4f660ca188a2000e24e054793e554d",
            ),
            PatchedFile(
                "src/entt/entity/storage.hpp",
                "f6e52dccd40ddeb879e22c7550dba6a04a379f6a",
                "d10a90b2e1bf01f03cc1f72a0961f82a69405582",
            ),
            PatchedFile(
                "src/entt/signal/sigh.hpp",
                "87eff724bc86518290e7d82fdcd9477a54e37f83",
                "b0602631658b8d0f308995d2c715c38e5a8d29a6",
            ),
        ),
    ),
    VendorPatch(
        name="Dear ImGui Funke extensions",
        submodule="External/imgui",
        pinned_commit="dc5c6b3688d27dac69ae9e72f33c8f8fdb6cac69",
        patch_file="imgui-scalar-expression.patch",
        files=(
            PatchedFile(
                "imgui.cpp",
                "cb73b8dcbbfa4f7dfcc91108561e3c84af08ce2f",
                "698f395c6d2de91163ddf1285a7e04859b4c66dd",
            ),
            PatchedFile(
                "imgui.h",
                "c32a6baf15dea7332cffda09721d272a4a23f673",
                "8b503312ee76eee1b376c5c38d9ffa9e1d6df1d9",
            ),
            PatchedFile(
                "imgui_draw.cpp",
                "556fa795b8418b1d05ba8c0c40d05d67d1cb74ea",
                "d7557a1be6fdc78a8c9af2649a195116b10d7d5a",
            ),
            PatchedFile(
                "imgui_internal.h",
                "a9e2cb18736393a87301a211edef0addeccb3209",
                "6b2d6dd35a6779126021fdbbdfc66cacad9cc855",
            ),
            PatchedFile(
                "imgui_widgets.cpp",
                "abcb02f2bbc5c97e968b3ec30a6aeae8f4cd1df9",
                "ccb2a9c0cd86aac41c9f37af9ebef01723ac0941",
            ),
        ),
    ),
    VendorPatch(
        name="ImGuizmo handle outlines",
        submodule="External/ImGuizmo",
        pinned_commit="be8aa4aeab86b402701c8c1df011bd8cd776760b",
        patch_file="imguizmo-handle-outlines.patch",
        files=(
            PatchedFile(
                "src/ImGuizmo.cpp",
                "60bd8d0eb269d1d8b083967d3d340e25fab61c4d",
                "5dbc556ffa3b66ae27801398502c7da2b4c656b7",
            ),
        ),
    ),
)


class VendorPatchError(RuntimeError):
    pass


def run_git(submodule: Path, *args: str) -> str:
    command = ["git", "-C", str(submodule), *args]
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8")
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip()
        raise VendorPatchError(
            f"git failed in {submodule.relative_to(REPO_ROOT)}: "
            f"{' '.join(args)}\n{detail}"
        )
    return result.stdout.strip()


def validate_patch_manifest(spec: VendorPatch, patch_path: Path) -> None:
    if not patch_path.is_file():
        raise VendorPatchError(f"Missing vendor patch: {patch_path.relative_to(REPO_ROOT)}")

    text = patch_path.read_text(encoding="utf-8")
    diff_paths = re.findall(r"^diff --git a/(.+) b/(.+)$", text, flags=re.MULTILINE)
    if any(old != new for old, new in diff_paths):
        raise VendorPatchError(f"Renames are not allowed in {spec.patch_file}")

    declared_paths = tuple(old for old, _ in diff_paths)
    expected_paths = tuple(file.path for file in spec.files)
    if declared_paths != expected_paths:
        raise VendorPatchError(
            f"{spec.patch_file} paths are {declared_paths}, expected {expected_paths}"
        )

    index_blobs = re.findall(
        r"^index ([0-9a-f]{40})\.\.([0-9a-f]{40})(?: [0-7]{6})?$",
        text,
        flags=re.MULTILINE,
    )
    expected_blobs = tuple((file.base_blob, file.patched_blob) for file in spec.files)
    if tuple(index_blobs) != expected_blobs:
        raise VendorPatchError(
            f"{spec.patch_file} blob IDs do not match the pinned manifest"
        )


def current_blob(submodule: Path, relative_path: str) -> str:
    file_path = submodule / relative_path
    if not file_path.is_file():
        raise VendorPatchError(
            f"Expected vendor file is missing: {file_path.relative_to(REPO_ROOT)}"
        )
    return run_git(
        submodule,
        "hash-object",
        f"--path={relative_path}",
        "--",
        relative_path,
    )


def changed_paths(submodule: Path) -> tuple[str, ...]:
    output = run_git(submodule, "diff", "--name-only", "HEAD", "--")
    return tuple(line for line in output.splitlines() if line)


def validate_worktree_shape(
    spec: VendorPatch, submodule: Path, expected_changed: tuple[str, ...]
) -> None:
    staged = run_git(submodule, "diff", "--cached", "--name-only", "--")
    if staged:
        raise VendorPatchError(
            f"{spec.submodule} has staged changes; vendor patches must stay unstaged: "
            f"{staged.replace(chr(10), ', ')}"
        )

    untracked = run_git(submodule, "ls-files", "--others", "--exclude-standard")
    if untracked:
        raise VendorPatchError(
            f"{spec.submodule} has unexpected untracked files: "
            f"{untracked.replace(chr(10), ', ')}"
        )

    actual_changed = changed_paths(submodule)
    if actual_changed != expected_changed:
        raise VendorPatchError(
            f"{spec.submodule} changed paths are {actual_changed}, "
            f"expected {expected_changed}"
        )


def check_apply(submodule: Path, patch_path: Path, *filters: str) -> None:
    run_git(
        submodule,
        "apply",
        "--check",
        "--whitespace=error-all",
        *filters,
        str(patch_path),
    )


def verify_one(spec: VendorPatch, mode: str, require_applied: bool) -> str:
    submodule = REPO_ROOT / spec.submodule
    patch_path = PATCH_ROOT / spec.patch_file
    validate_patch_manifest(spec, patch_path)

    if not submodule.is_dir():
        raise VendorPatchError(
            f"Missing submodule {spec.submodule}; run git submodule update --init --recursive"
        )

    gitlink = run_git(REPO_ROOT, "ls-tree", "HEAD", "--", spec.submodule)
    expected_gitlink = f"160000 commit {spec.pinned_commit}\t{spec.submodule}"
    if gitlink != expected_gitlink:
        raise VendorPatchError(
            f"Superproject gitlink for {spec.submodule} does not match "
            f"{spec.pinned_commit}: {gitlink or 'missing'}"
        )

    head = run_git(submodule, "rev-parse", "HEAD")
    if head != spec.pinned_commit:
        raise VendorPatchError(
            f"{spec.submodule} is at {head}, expected pinned commit {spec.pinned_commit}"
        )

    actual_blobs = tuple(current_blob(submodule, file.path) for file in spec.files)
    patched_blobs = tuple(file.patched_blob for file in spec.files)
    expected_paths = tuple(file.path for file in spec.files)

    if actual_blobs == patched_blobs:
        validate_worktree_shape(spec, submodule, expected_paths)
        run_git(submodule, "diff", "--check", "HEAD", "--")
        return "applied"

    # Existing checkouts can already have an earlier, exact subset (e.g. Box2D's solver fix).
    # Only skip whole files verified against their final blob. Any other edit still fails closed.
    if all(actual in (file.base_blob, file.patched_blob) for actual, file in zip(actual_blobs, spec.files)):
        applied = tuple(file.path for actual, file in zip(actual_blobs, spec.files) if actual == file.patched_blob)
        validate_worktree_shape(spec, submodule, applied)
        filters = [f"--exclude={path}" for path in applied]
        check_apply(submodule, patch_path, *filters)
        if require_applied:
            raise VendorPatchError(
                f"{spec.name} is reproducible but not applied in {spec.submodule}"
            )
        if mode == "verify":
            return "ready"

        run_git(
            submodule,
            "apply",
            "--whitespace=error-all",
            *filters,
            str(patch_path),
        )
        applied_blobs = tuple(current_blob(submodule, file.path) for file in spec.files)
        if applied_blobs != patched_blobs:
            raise VendorPatchError(
                f"{spec.name} applied, but resulting blob IDs do not match the manifest"
            )
        validate_worktree_shape(spec, submodule, expected_paths)
        run_git(submodule, "diff", "--check", "HEAD", "--")
        return "applied"

    details = ", ".join(
        f"{file.path}={actual} (base {file.base_blob}, patched {file.patched_blob})"
        for file, actual in zip(spec.files, actual_blobs)
    )
    raise VendorPatchError(f"Vendor patch drift in {spec.submodule}: {details}")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Apply or verify the pinned Funke vendor patches without submodule commits."
    )
    parser.add_argument("mode", choices=("apply", "verify"))
    parser.add_argument(
        "--require-applied",
        action="store_true",
        help="In verify mode, reject clean base files even when the patch applies cleanly.",
    )
    args = parser.parse_args()
    if args.require_applied and args.mode != "verify":
        parser.error("--require-applied is only valid with verify")
    return args


def main() -> int:
    args = parse_args()
    try:
        states = [
            verify_one(spec, "verify", args.require_applied)
            for spec in PATCHES
        ]
        if args.mode == "apply":
            states = [
                verify_one(spec, "apply", False) if state == "ready" else state
                for spec, state in zip(PATCHES, states)
            ]
        for spec, state in zip(PATCHES, states):
            print(f"[vendor-patches] {spec.name}: {state}")
    except VendorPatchError as error:
        print(f"[vendor-patches] ERROR: {error}", file=sys.stderr)
        return 2

    action = "verified" if args.mode == "verify" else "applied/verified"
    print(f"[vendor-patches] All pinned vendor patches {action}.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
