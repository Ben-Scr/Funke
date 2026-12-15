"""Builder <-> editor protocol (version 1).

stdout carries JSON only, one object per line, so the editor can stream it:

    {"event": "progress", "value": 0.42, "stage": "Compiling engine"}
    {"event": "log", "level": "info"|"warn"|"error", "message": "..."}
    {"event": "result", "ok": true, "artifact": "<path>", "error": ""}

Tools the builder runs write to stderr / the build log, never to stdout.

The build request (written by the editor) is a JSON file:

    {
      "protocol": 1,
      "engineRoot": "<engine checkout or SDK root>",
      "projectRoot": "<game project>",
      "projectName": "MyGame",
      "contentDir": "<platform-neutral staged content: project.json, Assets/, FunkeAssets/, bin/, managed/>",
      "outputDir": "<where the artifact goes>",
      "configuration": "Development" | "Release",
      "appName": "My Game", "appId": "com.company.mygame", "version": "1.0.0",
      "company": "Company", "iconPath": "<png or empty>",
      "entityBits": 20,
      "modules": ["Funke.2D", "Funke.3D"],   // engine feature modules; absent = all
      "scripting": ["csharp", "bolt"],       // enabled script languages; absent = all
      "textShaping": false,                  // compile HarfBuzz and SheenBidi; absent = true
      "options": { ... free-form, platform specific ... }
    }
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
import traceback
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable

PROTOCOL_VERSION = 1
MODULE_IDS = ("Funke.2D", "Funke.3D", "Funke.Physics2D", "Funke.Physics3D")
SCRIPT_LANGUAGES = ("csharp", "bolt")


def resolve_modules(modules: list[str], version: int = 2) -> list[str]:
    if type(version) is not int or version not in (1, 2):
        raise BuilderError(f"Unsupported moduleRequirementsVersion: {version}")
    if not isinstance(modules, list) or any(not isinstance(m, str) or m not in MODULE_IDS for m in modules):
        raise BuilderError("Invalid engine modules; expected a list of known module IDs.")
    selected = set(modules)
    for dimension, physics in (("Funke.2D", "Funke.Physics2D"), ("Funke.3D", "Funke.Physics3D")):
        if version == 1 and dimension in selected:
            selected.add(physics)
        if physics in selected:
            selected.add(dimension)
    return [m for m in MODULE_IDS if m in selected]


def resolve_scripting(languages: Any) -> list[str]:
    if not isinstance(languages, list) or any(language not in SCRIPT_LANGUAGES for language in languages):
        raise BuilderError("Invalid script languages; expected a list of 'csharp' and 'bolt'.")
    return [language for language in SCRIPT_LANGUAGES if language in languages]



class BuilderError(Exception):
    """A user-facing build failure (missing toolchain, compile error, ...)."""


def _emit(obj: dict[str, Any]) -> None:
    sys.stdout.write(json.dumps(obj, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def emit_progress(value: float, stage: str) -> None:
    _emit({"event": "progress", "value": max(0.0, min(1.0, float(value))), "stage": stage})


def emit_log(message: str, level: str = "info") -> None:
    _emit({"event": "log", "level": level, "message": message})


def emit_result(ok: bool, artifact: str = "", error: str = "") -> None:
    _emit({"event": "result", "ok": ok, "artifact": artifact, "error": error})


@dataclass
class BuildRequest:
    engine_root: Path
    project_root: Path
    project_name: str
    content_dir: Path
    output_dir: Path
    configuration: str
    app_name: str
    app_id: str
    version: str
    company: str
    icon_path: Path | None
    entity_bits: int
    options: dict[str, Any] = field(default_factory=dict)
    # Engine feature modules (Funke-Engine/EngineModules.json) the game uses; None = all of them.
    modules: list[str] | None = None
    # Script languages the project enables; None = all (a request from before the field existed).
    scripting: list[str] | None = None
    text_shaping: bool = True
    native_scripts: bool = False
    native_defines: list[str] = field(default_factory=list)

    def uses_scripting(self, language: str) -> bool:
        """False when the project switched the language off: its runtime stays out of the build."""
        return self.scripting is None or language in self.scripting

    @property
    def is_release(self) -> bool:
        return self.configuration == "Release"

    @property
    def modules_key(self) -> str:
        """Part of a build-cache directory name: one cache per engine-module combination."""
        # A build without a script language host is a different engine: -nocsharp / -nobolt get their own cache.
        scripting = getattr(self, "scripting", None)
        languages = "".join(f"-no{language}" for language in SCRIPT_LANGUAGES if scripting is not None and language not in scripting)
        suffix = languages + ("" if self.text_shaping else "-notextshaping")
        if getattr(self, "native_scripts", False):
            root = self.project_root.resolve().as_posix()
            suffix += "-cpp-" + hashlib.sha256(root.encode()).hexdigest()[:16]
        if self.modules is None:
            return "v2-all" + suffix
        return "v2-" + ("-".join(m.removeprefix("Funke.").lower() for m in resolve_modules(self.modules)) or "nomodules") + suffix

    def cmake_module_args(self) -> list[str]:
        """funke_add_engine(MODULES ... SCRIPTING ...) input; "none" selects nothing (an empty list would mean all)."""
        args = []
        if self.modules is not None:
            args.append("-DFUNKE_ENGINE_MODULES=" + (";".join(resolve_modules(self.modules)) if self.modules else "none"))
        scripting = getattr(self, "scripting", None)
        if scripting is not None:
            args.append("-DFUNKE_SCRIPT_LANGUAGES=" + (";".join(scripting) if scripting else "none"))
        if not self.text_shaping:
            args.append("-DFUNKE_WITH_TEXTSHAPING=OFF")
        if getattr(self, "native_scripts", False):
            args.append("-DFUNKE_NATIVE_SCRIPT_ROOT=" + self.project_root.resolve().as_posix())
            args.append("-DFUNKE_NATIVE_SCRIPT_DEFINES=" + ";".join(self.native_defines))
        return args

    def option(self, name: str, default: str = "") -> str:
        """A build option as text. "env:NAME" reads the environment, so secrets such as signing
        passwords stay out of .build files that are committed with the project."""
        value = self.options.get(name)
        if value is None or value == "":
            return default
        text = str(value)
        if text.startswith("env:"):
            variable = text[4:]
            if variable not in os.environ:
                raise BuilderError(f"Build option '{name}' reads the environment variable {variable}, which is not set.")
            return os.environ[variable]
        return text

    @staticmethod
    def load(path: Path) -> "BuildRequest":
        data = json.loads(path.read_text(encoding="utf-8"))
        if int(data.get("protocol", 0)) != PROTOCOL_VERSION:
            raise BuilderError(f"Unsupported build request protocol {data.get('protocol')} (builder speaks {PROTOCOL_VERSION}).")
        icon = data.get("iconPath") or ""
        if not isinstance(data.get("textShaping", True), bool):
            raise BuilderError("textShaping must be a boolean.")
        if not isinstance(data.get("nativeScripts", False), bool):
            raise BuilderError("nativeScripts must be a boolean.")
        defines = data.get("nativeDefines", [])
        if not isinstance(defines, list) or any(not isinstance(d, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]{0,126}", d) for d in defines):
            raise BuilderError("Invalid native script defines.")
        return BuildRequest(
            engine_root=Path(data["engineRoot"]),
            project_root=Path(data["projectRoot"]),
            project_name=data["projectName"],
            content_dir=Path(data["contentDir"]),
            output_dir=Path(data["outputDir"]),
            configuration=data.get("configuration", "Development"),
            app_name=data.get("appName") or data["projectName"],
            app_id=data.get("appId") or "",
            version=data.get("version") or "1.0.0",
            company=data.get("company") or "",
            icon_path=Path(icon) if icon else None,
            entity_bits=int(data.get("entityBits", 20)),
            options=data.get("options") or {},
            modules=resolve_modules(data["modules"], data.get("moduleRequirementsVersion", 1)) if "modules" in data else None,
            scripting=resolve_scripting(data["scripting"]) if "scripting" in data else None,
            text_shaping=data.get("textShaping", True),
            native_scripts=data.get("nativeScripts", False),
            native_defines=defines,
        )


STAGE_REQUEST_ENV = "FUNKE_PLATFORM_STAGE_REQUEST"
STAGED_EXIT_CODE = 3


def stage_request(request_file: Path, request: "BuildRequest", destination: Path) -> Path:
    """Copy a staged request and its content out of the editor's temporary output, without building.

    The copy lets a trusted job run the same production builder later on exactly these inputs (QAL-023);
    the editor deletes its own staged content after every build. outputDir becomes <destination>/output,
    which must not exist when the builder runs.
    """
    import shutil

    destination = destination.resolve()
    if not destination.is_absolute() or destination.exists():
        raise BuilderError(f"{STAGE_REQUEST_ENV} must name a new absolute directory: {destination}")
    if (request.output_dir / ".funke-bolt").exists():
        raise BuilderError("Staging a request with Bolt compiler inputs is not supported.")
    data = json.loads(request_file.read_text(encoding="utf-8"))
    content = destination / "content"
    shutil.copytree(request.content_dir, content, symlinks=False)
    icon = data.get("iconPath") or ""
    if icon and Path(icon).resolve().is_relative_to(request.content_dir.resolve()):
        data["iconPath"] = str(content / Path(icon).resolve().relative_to(request.content_dir.resolve()))
    data["contentDir"] = str(content)
    data["outputDir"] = str(destination / "output")
    staged = destination / "request.json"
    staged.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return staged


def run_builder(
    describe: Callable[[], dict[str, Any]],
    check: Callable[[Path | None], dict[str, Any]],
    build: Callable[[BuildRequest], Path],
) -> int:
    """Standard CLI for a platform builder: dispatches describe / check / build."""
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("describe", "check"):
        p = sub.add_parser(name)
        p.add_argument("--engine-root", type=Path, default=None)
    b = sub.add_parser("build")
    b.add_argument("--request", type=Path, required=True)
    args = parser.parse_args()

    if args.command == "describe":
        info = describe()
        info.setdefault("protocol", PROTOCOL_VERSION)
        _emit(info)
        return 0
    if args.command == "check":
        _emit(check(args.engine_root))
        return 0

    try:
        request = BuildRequest.load(args.request)
        stage = os.environ.get(STAGE_REQUEST_ENV)
        if stage:
            staged = stage_request(args.request, request, Path(stage))
            message = (f"Staged the build request at {staged} ({STAGE_REQUEST_ENV}); the platform build was not run. "
                       "Run the builder on that request, e.g. through scripts/ci/build_export_evidence.py --builder-request.")
            emit_log(message)
            emit_result(False, error=message)
            return STAGED_EXIT_CODE
        artifact = build(request)
        emit_progress(1.0, "Done")
        emit_result(True, artifact=str(artifact))
        return 0
    except BuilderError as error:
        emit_log(str(error), "error")
        emit_result(False, error=str(error))
        return 1
    except Exception as error:  # surface unexpected failures with a trace in the log
        emit_log(traceback.format_exc(), "error")
        emit_result(False, error=f"{type(error).__name__}: {error}")
        return 1
