#!/usr/bin/env python3
"""Run a trusted export command and retain build provenance for the runtime smoke."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from platform_export_smoke import artifact_identity


def validate_source_run(run: dict, repository: str, expected_commit: str) -> None:
    if (run.get("status") != "completed" or run.get("conclusion") != "success"
            or run.get("head_sha") != expected_commit
            or run.get("head_repository", {}).get("full_name") != repository
            or run.get("event") not in {"push", "workflow_dispatch"}):
        raise ValueError("Export evidence requires a successful trusted push/dispatch run at the expected commit.")


def _vendor_patch_specs(root: Path) -> dict:
    """The checkout's own vendor patch manifest (scripts/vendor_patches.py), keyed by submodule path."""
    script = root / "scripts" / "vendor_patches.py"
    if not script.is_file():
        return {}
    spec = importlib.util.spec_from_file_location(f"_funke_vendor_patches_{abs(hash(str(root)))}", script)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module  # dataclasses resolve their annotations through sys.modules
    spec.loader.exec_module(module)
    if Path(module.REPO_ROOT).resolve() != root.resolve():
        raise ValueError("vendor_patches.py does not belong to the verified checkout.")
    return {patch.submodule: (module, patch) for patch in module.PATCHES}


def source_identity(root: Path, expected: str) -> list[str]:
    """Require HEAD == expected and no changes except the pinned, byte-verified vendor patches.

    Returns the submodules whose only change is their verified vendor patch (CI applies them before building).
    """
    options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    def git(*args):
        result = subprocess.run(["git", "-C", str(root), *args], capture_output=True,
                                text=True, timeout=30, **options)
        if result.returncode:
            raise ValueError(f"Git {args[0]} failed ({result.returncode}): {result.stderr.strip()}")
        return result.stdout.rstrip()
    if git("rev-parse", "HEAD") != expected:
        raise ValueError("Source checkout does not match the expected commit.")
    status = git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=none")
    if not status:
        return []
    patches = None
    patched = []
    for line in status.splitlines():
        path = line[3:].strip().strip('"')
        # " M" / " m": the submodule's work tree differs, its checked-out commit (gitlink) does not.
        if line[:2] in (" M", " m"):
            patches = _vendor_patch_specs(root) if patches is None else patches
            if path in patches:
                module, patch = patches[path]
                try:
                    state = module.verify_one(patch, "verify", True)
                except module.VendorPatchError as error:
                    raise ValueError(f"Submodule {path} differs from its pinned vendor patch: {error}") from error
                if state == "applied":
                    patched.append(path)
                    continue
        raise ValueError("Source checkout has modified or untracked build inputs: " + line.strip())
    return patched


def platform_command(platform: str, source: Path, request: Path, artifact: Path) -> list[str]:
    data = json.loads(request.read_text(encoding="utf-8-sig"))
    if (type(data.get("protocol")) is not int or data["protocol"] != 1
            or not Path(data["engineRoot"]).is_absolute() or Path(data["engineRoot"]).resolve() != source.resolve()):
        raise ValueError("The builder request must use protocol 1 and the verified engine checkout.")
    output = Path(data["outputDir"])
    if not output.is_absolute() or not artifact.resolve().is_relative_to(output.resolve()):
        raise ValueError("Expected artifact must be inside the build request's absolute outputDir.")
    return [sys.executable, str(builder_path(platform, source)), "build", "--request", str(request.resolve())]


def builder_path(platform: str, source: Path) -> Path:
    package = {"android": "Android", "ios": "iOS", "web": "Web"}[platform]
    return source / "platforms" / f"Funke.Platform.{package}" / "Builder" / "build.py"


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def builder_identity(platform: str, source: Path, request: Path) -> dict:
    """What the production builder was asked to build; the runtime check compares it with its own target."""
    data = json.loads(request.read_text(encoding="utf-8-sig"))
    builder = builder_path(platform, source)
    return {"mode": "builder-request", "builder": builder.relative_to(source).as_posix(),
            "builderSha256": _sha256(builder), "requestSha256": _sha256(request),
            "target": {"platform": platform, "configuration": data.get("configuration", "Development"),
                       "modules": data.get("modules"), "scripting": data.get("scripting"),
                       "appName": data.get("appName") or data.get("projectName")}}


def verify_builder_result(protocol: Path, artifact: Path) -> None:
    result = None
    with protocol.open(encoding="utf-8") as events:
        for line in events:
            event = json.loads(line)
            if result is not None:
                raise ValueError("Unexpected protocol event after the final builder result.")
            if event["event"] == "result":
                result = event
    if (result is None or result.get("ok") is not True or not result.get("artifact")
            or Path(result["artifact"]).resolve() != artifact.resolve()):
        raise ValueError("Builder result did not report success for the expected artifact.")


def build(args: argparse.Namespace) -> dict:
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    receipt = {"formatVersion": 1, "platform": args.platform, "sourceCommit": args.expected_commit,
               "evidenceLevel": "real_build", "passed": False, "buildToolchain": {}}
    options = {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}
    try:
        if output.is_relative_to(args.source_root.resolve()):
            raise ValueError("Evidence output must be outside the source checkout.")
        receipt["vendorPatches"] = source_identity(args.source_root, args.expected_commit)
        identity_args = argparse.Namespace(platform=args.platform, output=output,
                                          entry=args.artifact, apk=args.artifact, app=args.artifact)
        export_root = args.artifact.parent if args.platform == "web" else args.artifact
        if output.is_relative_to(export_root.resolve()):
            raise ValueError("Evidence output must be outside the exported artifact.")
        if export_root.exists():
            raise ValueError("Use a fresh export path; existing exports cannot attest this build.")
        for specification in args.tool:
            name, executable = specification.split("=", 1)
            if not name.strip() or not executable.strip() or name in receipt["buildToolchain"]:
                raise ValueError("Tool names must be nonempty and unique.")
            # Outside the checkout: its global.json would make an SDK other than the pinned one refuse --version.
            version = subprocess.run([executable, "--version"], check=True, capture_output=True,
                                     text=True, timeout=30, cwd=tempfile.gettempdir(), **options)
            text = (version.stdout + version.stderr).strip()
            if not text:
                raise ValueError(f"Tool {name} returned no version information.")
            receipt["buildToolchain"][name] = text
        command = args.command
        request = getattr(args, "builder_request", None)
        receipt["builder"] = {"mode": "command"}
        if request:
            command = platform_command(args.platform, args.source_root, args.builder_request, args.artifact)
            receipt["builder"] = builder_identity(args.platform, args.source_root, args.builder_request)
        with (output / "build.log").open("wb") as log:
            if request:
                protocol = output / "builder-events.jsonl"
                with protocol.open("wb") as events:
                    subprocess.run(command, cwd=args.source_root, stdout=events, stderr=log,
                                   env={**os.environ, "PYTHONIOENCODING": "utf-8"},
                                   check=True, timeout=args.timeout, **options)
                verify_builder_result(protocol, args.artifact)
            else:
                subprocess.run(command, cwd=args.source_root, stdout=log, stderr=subprocess.STDOUT,
                               check=True, timeout=args.timeout, **options)
        if source_identity(args.source_root, args.expected_commit) != receipt["vendorPatches"]:
            raise ValueError("Vendor patch state changed during the build.")
        if request and receipt["builder"]["builderSha256"] != _sha256(builder_path(args.platform, args.source_root)):
            raise ValueError("The production builder changed during the build.")
        identity = artifact_identity(identity_args)
        receipt.update(artifactSha256=identity["sha256"], artifact=identity,
                       buildLogSha256=hashlib.sha256((output / "build.log").read_bytes()).hexdigest(),
                       passed=True)
    except Exception as error:
        receipt["error"] = str(error)
    finally:
        (output / "build-evidence.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return receipt


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("web", "android", "ios"), required=True)
    parser.add_argument("--artifact", type=Path, required=True, help="Fresh HTML/APK/app path produced by the command.")
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--expected-commit", required=True)
    parser.add_argument("--output", type=Path, required=True, help="New evidence directory outside checkout/export.")
    parser.add_argument("--tool", action="append", required=True, help="name=executable; queries --version.")
    parser.add_argument("--timeout", type=int, default=7200)
    parser.add_argument("--builder-request", type=Path, help="Run the selected platform's real builder with this staged protocol-v1 request.")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    if args.command[:1] == ["--"]:
        args.command = args.command[1:]
    if (bool(args.command) == bool(args.builder_request) or args.timeout <= 0 or not re.fullmatch(r"[0-9a-f]{40}", args.expected_commit)
            or any("=" not in item for item in args.tool)):
        parser.error("Supply exactly one command or --builder-request, positive timeout, full commit hash and name=executable tools.")
    args.source_root = args.source_root.resolve()
    args.artifact = args.artifact.resolve()
    try:
        result = build(args)
    except OSError as error:
        print(str(error), file=sys.stderr)
        return 1
    print(json.dumps({"passed": result["passed"], "error": result.get("error"),
                      "receipt": str(args.output.resolve() / "build-evidence.json")}))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
