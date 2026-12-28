#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
from pathlib import Path


STABLE_MARKER = "CI smoke test reached a stable frame; requesting graceful shutdown."
RESOURCE_MARKER = "CI smoke test resources resolved to: "
FORBIDDEN_MARKERS = (
    "Unhandled exception at app boundary",
    "CI smoke test failed",
    "CrashReporter wrote minidump",
)


def log_snapshot(binary: Path, environment: dict[str, str] | None = None) -> tuple[Path | None, int]:
    env = os.environ if environment is None else environment
    if file := env.get("FUNKE_LOG_FILE"):
        path = Path(file)
        return path, path.stat().st_size if path.is_file() else 0
    if "FUNKE_USER_DATA_ROOT" in env:
        base = env["FUNKE_USER_DATA_ROOT"]
    elif os.name == "nt":
        base = env.get("LOCALAPPDATA")
    elif sys.platform == "darwin":
        home = env.get("HOME")
        base = str(Path(home) / "Library" / "Application Support") if home else None
    else:
        base = env.get("XDG_DATA_HOME")
        if not base:
            home = env.get("HOME")
            base = str(Path(home) / ".local" / "share") if home else None
    if not base:
        return None, 0
    path = Path(base) / "Funke" / "Logs" / f"{binary.stem}.log"
    return path, path.stat().st_size if path.is_file() else 0


def read_log_tail(path: Path | None, offset: int) -> str:
    if not path or not path.is_file():
        return ""
    size = path.stat().st_size
    with path.open("rb") as stream:
        stream.seek(offset if size >= offset else 0)
        return stream.read().decode("utf-8", errors="replace")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Launch a Funke GUI application and require graceful exit.")
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--timeout", type=float, default=45.0)
    parser.add_argument("--working-directory", type=Path,
                        help="Launch from this directory instead of the executable directory.")
    parser.add_argument("--argument", action="append", default=[])
    parser.add_argument(
        "--editor-project",
        action="store_true",
        help="Stage a schema-v1 project and require the Editor to load its SampleScene.",
    )
    return parser.parse_args()


def asset_candidates(binary: Path) -> list[Path]:
    binary = binary.resolve()
    directory = binary.parent
    if (directory.name == "MacOS" and directory.parent.name == "Contents"
            and (directory.parent / "Info.plist").is_file()):
        return [directory.parent / "Resources/FunkeAssets"]
    return [directory / "FunkeAssets", directory.parent / "FunkeAssets"]


def resolve_assets(binary: Path) -> Path:
    candidates = asset_candidates(binary)
    for candidate in candidates:
        if candidate.is_dir():
            return candidate.resolve()
    locations = "; ".join(f"{path} ({'not a directory' if path.exists() else 'missing'})"
                          for path in candidates)
    raise ValueError(f"FunkeAssets was not found for {binary.resolve()}. Expected locations: {locations}")


def stage_editor_project(binary: Path) -> tempfile.TemporaryDirectory[str]:
    temporary = tempfile.TemporaryDirectory(prefix="Funke Editor Prüfung ")
    project = Path(temporary.name)
    scenes = project / "Assets" / "Scenes"
    scenes.mkdir(parents=True)

    metadata_path = resolve_assets(binary).parent / "BuildMetadata.json"
    version = "0.0.0-dev"
    if metadata_path.is_file():
        version = str(json.loads(metadata_path.read_text(encoding="utf-8"))["version"])
    (project / "project.json").write_text(
        json.dumps(
            {
                "projectFormatVersion": 1,
                "name": "CIEditorSmoke",
                "engineVersion": version,
                "startupScene": "SampleScene",
                "lastOpenedScene": "SampleScene",
                "buildScenes": ["SampleScene"],
                "assetSerializationFormat": "Json",
            },
            indent=2,
        ),
        encoding="utf-8",
    )
    (scenes / "SampleScene.scene").write_text(
        json.dumps({"version": 1, "name": "SampleScene", "entities": []}, indent=2),
        encoding="utf-8",
    )
    return temporary


def terminate(process: subprocess.Popen[str]) -> None:
    if process.poll() is not None:
        return
    if os.name == "nt":
        process.kill()
    else:
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            return
    process.wait(timeout=5.0)


def main() -> int:
    args = parse_args()
    binary = args.binary.resolve()
    if not binary.is_file():
        print(f"Application binary was not found: {binary}", file=sys.stderr)
        return 1
    try:
        assets = resolve_assets(binary)
    except ValueError as error:
        print(error, file=sys.stderr)
        return 1
    print(f"Application resource preflight: executable={binary}; FunkeAssets={assets}")

    editor_project: tempfile.TemporaryDirectory[str] | None = None
    arguments = list(args.argument)
    required_markers = [STABLE_MARKER, RESOURCE_MARKER]
    originals: dict[Path, bytes] = {}
    ui_editor = args.editor_project and binary.stem == "Funke-Editor"
    # Maximizing needs a window manager, which Xvfb alone does not have.
    window_manager = shutil.which("openbox") if ui_editor and sys.platform == "linux" else None
    if ui_editor and (window_manager or sys.platform != "linux"):
        required_markers.append("Smoke test window is maximized")
    if args.editor_project:
        editor_project = stage_editor_project(binary)
        arguments.append(f"--project={editor_project.name}")
        required_markers.append("Editor CI smoke test opened project: CIEditorSmoke; scene: SampleScene")

    command = [str(binary), "--ci-smoke-test", *arguments]
    if os.name != "nt" and (xvfb_run := shutil.which("xvfb-run")):
        if window_manager:
            helper = Path(__file__).resolve().with_name("with_openbox.py")
            command = [sys.executable, str(helper), window_manager, *command]
        command = [xvfb_run, "-a", *command]

    kwargs: dict[str, object] = {
        "cwd": args.working_directory.resolve() if args.working_directory else binary.parent,
        "stdout": subprocess.PIPE,
        "stderr": subprocess.STDOUT,
        "text": True,
        "encoding": "utf-8",
        "errors": "replace",
    }
    if ui_editor and editor_project:
        project = Path(editor_project.name)
        originals = {file: file.read_bytes() for file in (project / "project.json", project / "Assets/Scenes/SampleScene.scene")}
        private = project / "UserData"
        kwargs["env"] = os.environ | {"FUNKE_USER_DATA_ROOT": str(private),
                                     "FUNKE_UIEDITOR_PREFERENCES": str(private / "preferences.json")}
        if os.name == "nt":
            startup = subprocess.STARTUPINFO()
            startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            startup.wShowWindow = 3  # SW_SHOWMAXIMIZED
            kwargs["startupinfo"] = startup
    if os.name == "nt":
        kwargs["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    else:
        kwargs["start_new_session"] = True

    log_path, log_offset = log_snapshot(binary, kwargs.get("env"))
    process = subprocess.Popen(command, **kwargs)
    try:
        output, _ = process.communicate(timeout=max(args.timeout, 1.0))
    except subprocess.TimeoutExpired as error:
        terminate(process)
        output = (error.output or b"").decode("utf-8", errors="replace")
        output += read_log_tail(log_path, log_offset)
        if editor_project:
            editor_project.cleanup()
        print(f"Application did not exit naturally within {args.timeout:g} seconds.\n{output}", file=sys.stderr)
        return 1

    output += read_log_tail(log_path, log_offset)
    if editor_project:
        changed = any(not file.is_file() or file.read_bytes() != content for file, content in originals.items())
        editor_project.cleanup()
        if changed:
            print("UIEditor smoke test modified the source project or scene.", file=sys.stderr)
            return 1

    if process.returncode != 0:
        print(f"Application exited with status {process.returncode}.\n{output}", file=sys.stderr)
        return 1
    for marker in required_markers:
        if marker not in output:
            print(f"Application exited without required marker {marker!r}.\n{output}", file=sys.stderr)
            return 1
    for marker in FORBIDDEN_MARKERS:
        if marker in output:
            print(f"Application log contained failure marker {marker!r}.\n{output}", file=sys.stderr)
            return 1

    resolved = re.findall(re.escape(RESOURCE_MARKER) + r"'([^\r\n]*)'", output)
    try:
        matching_resources = bool(resolved) and all(assets.samefile(path) for path in resolved)
    except (OSError, ValueError):
        matching_resources = False
    if not matching_resources:
        print(f"Application resource mismatch: expected {assets}; native resolver reported {resolved!r}.\n{output}",
              file=sys.stderr)
        return 1

    print(f"Application native resources: {resolved[-1]}")
    print(f"Application smoke test passed with graceful exit: {binary}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
