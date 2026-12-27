#!/usr/bin/env python3
"""QAL-028: package update rollback through a real editor's Package Manager handlers.

Starts a private editor (maximized for UIEditor) on a sandbox project, points it at a loopback
registry (FUNKE_PACKAGE_REGISTRY_URL) and drives the Install/Update button handlers through the
Editor Bridge (`exec package.install|package.update|package.status`). Each failure scenario must
return the project exactly to release A: package files, packages-lock.json, FunkePackages.props,
project.json, .csproj, the built package assembly, the loaded package list and a clean script build.
A final valid update must then install release B.
"""
from __future__ import annotations

import argparse
import hashlib
import http.server
import io
import json
import os
import platform
import shutil
from pathlib import Path
import stat
import struct
import subprocess
import sys
import threading
import time
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from standalone_sdk_test import atomic_write_json, kill_tree  # noqa: E402

PACKAGE = "Probe.Rollback"
EXPORT = "__declspec(dllexport)" if os.name == "nt" else '__attribute__((visibility("default")))'
NO_WINDOW = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0


def manifest(version: str, name: str = PACKAGE) -> str:
    return (f'return {{ name = "{name}", version = "{version}", description = "QAL-028 rollback fixture", '
            'layers = { csharp = { sources = { "CSharp/**.cs" } } } }\n')


def api(release: str, extra: str) -> str:
    return ("namespace ProbeRollback { public static class Api { "
            f'public const string Release = "{release}"; {extra} }} }}\n')


def archive(folder: str, files: dict[str, str]) -> bytes:
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as zipped:
        for name, text in files.items():
            zipped.writestr(f"{folder}/{name}", text)
    return output.getvalue()


def release_a() -> bytes:
    return archive(PACKAGE, {"funke-package.lua": manifest("1.0.0"),
                             "CSharp/Api.cs": api("A", "public static int OnlyInA() => 1;"),
                             "Docs/notes.txt": "release A only"})


def release_b(version_in_archive: str = "2.0.0", source: str | None = None, folder: str = PACKAGE,
              name: str = PACKAGE) -> bytes:
    return archive(folder, {"funke-package.lua": manifest(version_in_archive, name),
                            "CSharp/Api.cs": source if source is not None else api("B", "public static int OnlyInB() => 2;")})


def release_b_unloadable() -> bytes:
    # Builds, but the OS loader rejects it (DllMain fails), so the editor must roll the update back.
    return archive(PACKAGE, {
        "funke-package.lua": (f'return {{ name = "{PACKAGE}", version = "2.0.0", layers = {{ '
                              'native_standalone = { sources = { "Native/**.cpp" } }, '
                              'csharp = { sources = { "CSharp/**.cs" } } } }\n'),
        "Native/Probe.cpp": (f'extern "C" {EXPORT} int FunkePackage_OnLoad() {{ return 0; }}\n'
                             + ('extern "C" int __stdcall DllMain(void*, unsigned long reason, void*) { return reason == 1 ? 0 : 1; }\n'
                                if os.name == "nt" else
                                # A missing data symbol is resolved at load time even with lazy binding.
                                'extern int g_ProbeMissingSymbol;\n'
                                f'extern "C" {EXPORT} int* g_ProbeReference = &g_ProbeMissingSymbol;\n')),
        "CSharp/Api.cs": api("B", "public static int OnlyInB() => 2;")})


def release_b_init_fails() -> bytes:
    # Loads, but FunkePackage_OnLoad reports failure: the editor must unload it and roll the update back (QAL-032).
    return archive(PACKAGE, {
        "funke-package.lua": (f'return {{ name = "{PACKAGE}", version = "2.0.0", layers = {{ '
                              'native_standalone = { sources = { "Native/**.cpp" } }, '
                              'csharp = { sources = { "CSharp/**.cs" } } } }\n'),
        "Native/Probe.cpp": (f'extern "C" {EXPORT} int FunkePackage_OnLoad() {{ return 1; }}\n'
                             f'extern "C" {EXPORT} void FunkePackage_OnUnload() {{}}\n'),
        "CSharp/Api.cs": api("B", "public static int OnlyInB() => 2;")})


def corrupt_crc(payload: bytes) -> bytes:
    data = bytearray(payload)
    start = data.index(b"PK\x01\x02")
    struct.pack_into("<I", data, start + 16, 0)
    return bytes(data)


class Registry(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    files: dict[str, bytes] = {}

    def log_message(self, *args):
        pass

    def do_GET(self):
        body = self.files.get(self.path.split("?")[0])
        if body is None:
            self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def publish(base: str, releases: list[tuple[str, str, bytes | None, str | None]]):
    """releases: (version, route, served bytes or None for 404, sha override)."""
    entries = []
    for version, route, body, digest in releases:
        if body is not None:
            Registry.files[route] = body
        else:
            Registry.files.pop(route, None)
        entries.append({"version": version, "downloadUrl": base + route,
                        "sha256": digest or sha(body or b"missing")})
    newest = entries[-1]
    Registry.files["/index.json"] = json.dumps({"packages": [{
        "name": PACKAGE, "description": "QAL-028 rollback fixture", "layers": ["csharp"],
        **newest, "versions": entries[:-1]}]}).encode()


def tree_digest(directory: Path) -> dict[str, str]:
    result = {}
    if directory.is_dir():
        for path in sorted(directory.rglob("*")):
            relative = path.relative_to(directory).as_posix()
            result[relative] = "<dir>" if path.is_dir() else sha(path.read_bytes())
    return result


def snapshot(project: Path, state: dict) -> dict:
    files = {name: sha((project / name).read_bytes()) if (project / name).is_file() else None
             for name in ("project.json", "packages-lock.json")}
    files.update({p.name: sha(p.read_bytes()) for p in project.glob("*.csproj")})
    builds = {p.relative_to(project).as_posix(): sha(p.read_bytes())
              for p in (project / ".funke").rglob("*Probe.Rollback*.dll")} if (project / ".funke").is_dir() else {}
    backups = tree_digest(project / ".funke/package-backup")
    return {"packages": tree_digest(project / "Packages"), "files": files, "builtAssemblies": builds,
            "backupEntries": sorted(k for k in backups if "/" in k),
            "installedVersion": state.get("installedVersion"), "inProject": state.get("inProject"),
            "loadedPackages": state.get("loadedPackages")}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    config = {"Windows": "Release-windows-x86_64", "Darwin": f"Release-macosx-{platform.machine()}"
              }.get(platform.system(), "Release-linux-x86_64")
    suffix = ".exe" if os.name == "nt" else ""
    parser.add_argument("--editor", type=Path, default=ROOT / f"bin/{config}/Funke-Editor/Funke-Editor{suffix}")
    parser.add_argument("--cli", type=Path, default=ROOT / f"bin/{config}/Funke-CLI/funke{suffix}")
    parser.add_argument("--root", type=Path, default=ROOT / "bin-int/_agent/qal028" / time.strftime("run-%Y%m%d-%H%M%S"))
    parser.add_argument("--timeout", type=int, default=600)
    args = parser.parse_args()
    args.editor = args.editor.absolute()
    args.cli = args.cli.absolute()

    # absolute(), not resolve(): resolve() maps subst and network drive letters back to their target.
    root: Path = args.root.absolute()
    root.mkdir(parents=True, exist_ok=False)
    logs = root / "logs"
    logs.mkdir()
    report = {"schemaVersion": 1, "editor": str(args.editor), "scenarios": [], "status": "running"}
    started_at = time.monotonic()
    report_path = root / "report.json"

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Registry)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_port}"
    env = os.environ | {"FUNKE_USER_DATA_ROOT": str(root / "user-data"), "FUNKE_EDITOR_BRIDGE": "1",
                        "FUNKE_PACKAGE_REGISTRY_URL": base + "/index.json"}

    step_index = 0

    def run(label, argv, timeout=None):
        nonlocal step_index
        step_index += 1
        out_file = logs / f"{step_index:03d}-{label}.out"
        result = subprocess.run(list(map(str, argv)), cwd=root, env=env, capture_output=True,
                                timeout=timeout or args.timeout, creationflags=NO_WINDOW)
        out_file.write_bytes(result.stdout + b"\n--- stderr ---\n" + result.stderr)
        return result

    editor = None
    try:
        # A concurrent build may be replacing funke.exe right now.
        deadline = time.monotonic() + 300
        while not args.cli.is_file() and time.monotonic() < deadline:
            time.sleep(2)
        created = run("create", [args.cli, "create", "RollbackProbe", "--path", root, "--no-git", "--no-register"])
        if created.returncode:
            raise RuntimeError("funke create failed: " + (created.stdout + created.stderr).decode(errors="replace"))
        # Bridge calls use a private CLI copy: other builds in the tree may replace bin/ outputs while this runs.
        cli_copy = root / "cli"
        deadline = time.monotonic() + 300
        while True:
            shutil.rmtree(cli_copy, ignore_errors=True)
            shutil.copytree(args.cli.parent, cli_copy, ignore=shutil.ignore_patterns("*.pdb", "*.locked-*"))
            if run("cli-copy", [cli_copy / args.cli.name, "--version"]).returncode == 0 or time.monotonic() > deadline:
                break
            time.sleep(5)  # copied mid-replacement; try again
        args.cli = cli_copy / args.cli.name
        project = root / "RollbackProbe"
        settings = json.loads((project / "project.json").read_text(encoding="utf-8-sig"))
        settings["prefsProfile"] = "qal028"
        (project / "project.json").write_text(json.dumps(settings, indent=2), encoding="utf-8")
        report["project"] = str(project)
        # The game must compile against the ScriptCore the editor under test runs (others may rebuild bin/ meanwhile).
        for copy in (project / "Packages/Funke-ScriptCore").glob("Funke-ScriptCore.*"):
            source = args.editor.parent / copy.name
            if source.is_file():
                copy.write_bytes(source.read_bytes())

        editor_log = (logs / "editor.log").open("wb")
        ui_editor = args.editor.stem == "Funke-Editor"
        launch = [str(args.editor), f"--project={project}", "--mute"]
        if ui_editor:
            env["FUNKE_UIEDITOR_PREFERENCES"] = str(root / "preferences.json")
        else:
            launch.append("--background")
        editor_env = env.copy()
        if platform.system() == "Darwin":
            # Let dyld resolve the probe's missing data symbol at load time. The macOS
            # linker would otherwise reject the package before the rollback test reaches the loader.
            editor_env["LDFLAGS"] = (env.get("LDFLAGS", "") + " -Wl,-U,_g_ProbeMissingSymbol").strip()
        editor = subprocess.Popen(launch,
                                  cwd=root, env=editor_env, stdout=editor_log, stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        report["editorPid"] = editor.pid

        def bridge(command, *extra, allow_fail=False):
            deadline = time.monotonic() + args.timeout
            while True:
                result = run(command.split()[0], [args.cli, "editor", command, *extra, "--pid", editor.pid,
                                                  "--project", project, "--json", "--timeout", "120"], timeout=180)
                if result.returncode == 3 and time.monotonic() < deadline:  # editor busy: retry
                    time.sleep(0.5)
                    continue
                if result.returncode not in (0, 1) or (result.returncode == 1 and not allow_fail):
                    raise RuntimeError(f"bridge {command} {extra}: exit {result.returncode}: "
                                       + (result.stdout + result.stderr).decode(errors="replace"))
                return result.returncode, json.loads(result.stdout.decode("utf-8-sig") or "{}")

        def console(line, allow_fail=False):
            code, reply = bridge("exec", line, allow_fail=allow_fail)
            return code == 0, reply.get("output", "")

        def package_state():
            ok, output = console(f"package.status {PACKAGE}")
            assert ok, output
            return json.loads(output)

        def wait_idle(what):
            deadline = time.monotonic() + args.timeout
            while True:
                state = package_state()
                if not state["busy"] and not state["registryLoading"]:
                    return state
                if editor.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(f"{what}: package manager stayed busy: {state}")
                time.sleep(0.5)

        discovery = root / "user-data/Funke/EditorBridge" / f"{editor.pid}.json"
        deadline = time.monotonic() + args.timeout
        while not discovery.is_file():
            if editor.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError("editor did not publish its bridge; see logs/editor.log")
            time.sleep(0.2)
        while bridge("status")[1].get("busy"):
            if time.monotonic() > deadline:
                raise RuntimeError("editor stayed busy after start")
            time.sleep(0.5)

        if ui_editor and console("uied window.state")[1].strip() != "maximized":
            raise RuntimeError("UIEditor must be maximized")

        def refresh_registry():
            assert console("package.registry")[0]
            state = wait_idle("registry")
            assert state["registryPackages"] == 1 and not state["registryStatusIsError"], state
            return state

        def recompile_ok():
            _, result = bridge("recompile", allow_fail=True)
            return bool(result.get("succeeded", result.get("ok", False))), result

        # Release A through the Install button handler.
        a_bytes = release_a()
        publish(base, [("1.0.0", "/a.zip", a_bytes, None)])
        refresh_registry()
        if ui_editor:
            ok, reason = console("package.restore", allow_fail=True)
            assert not ok and "No missing packages" in reason, reason
        before_install = snapshot(project, package_state())
        packages_before = json.loads((project / "project.json").read_text(encoding="utf-8-sig")).get("packages", [])
        ok, message = console(f"package.install {PACKAGE}", allow_fail=True)
        assert ok, message
        state = wait_idle("install A")
        if state["installedVersion"] != "1.0.0" or not state["inProject"] or state["error"]:
            # Install rollback: project.json is rewritten by the editor, so its package list is compared instead of bytes.
            after = snapshot(project, state)
            packages_after = json.loads((project / "project.json").read_text(encoding="utf-8-sig")).get("packages", [])
            same = {key: after[key] == before_install[key] for key in ("packages", "builtAssemblies", "installedVersion", "inProject")}
            same["lock"] = after["files"]["packages-lock.json"] == before_install["files"]["packages-lock.json"]
            same["projectPackages"] = packages_after == packages_before
            report["installA"] = {"state": state, "restored": same}
            raise RuntimeError("release A could not be installed: " + state["error"][:400])
        script = project / "Assets/Scripts/UsesProbe.cs"
        script.parent.mkdir(parents=True, exist_ok=True)
        script.write_text("public static class UsesProbe { public static int Value => ProbeRollback.Api.OnlyInA(); }\n",
                          encoding="utf-8")
        compiled, detail = recompile_ok()
        assert compiled, f"release A does not compile with the game: {detail}"
        baseline = snapshot(project, state)
        assert baseline["builtAssemblies"], "no built Probe.Rollback assembly found under .funke"
        lock = json.loads((project / "packages-lock.json").read_text(encoding="utf-8-sig"))
        report["baseline"] = baseline
        report["lockA"] = lock

        good_b = release_b()
        scenarios = [
            ("download-404", "download", [("2.0.0", "/b-missing.zip", None, sha(good_b))], "404"),
            ("sha256-mismatch", "download", [("2.0.0", "/b-hash.zip", good_b, "0" * 64)], "SHA-256"),
            ("corrupt-archive-crc", "extract", [("2.0.0", "/b-crc.zip", corrupt_crc(good_b), None)], ""),
            ("wrong-package-in-archive", "extract",
             [("2.0.0", "/b-name.zip", release_b(folder="Probe.Impostor", name="Probe.Impostor"), None)],
             "does not contain a valid"),
            ("version-mismatch", "extract", [("2.0.0", "/b-version.zip", release_b("3.0.0"), None)], "archive contains 3.0.0"),
            ("csharp-compile-error", "compile",
             [("2.0.0", "/b-broken.zip", release_b(source="namespace ProbeRollback { public static class Api { broken } }"), None)],
             "Package build failed"),
            ("native-load-failure", "load", [("2.0.0", "/b-native.zip", release_b_unloadable(), None)], "failed to load"),
            ("native-init-failure", "initialize", [("2.0.0", "/b-init.zip", release_b_init_fails(), None)],
             "failed to initialize"),
            ("lock-write-failure", "post-install", [("2.0.0", "/b-lock.zip", good_b, None)], "packages-lock.json"),
        ]
        for name, point, releases, expected in scenarios:
            entry = {"name": name, "failurePoint": point, "status": "running"}
            report["scenarios"].append(entry)
            atomic_write_json(report_path, report)
            publish(base, [("1.0.0", "/a.zip", a_bytes, None), *releases])
            refresh_registry()
            lock_file = project / "packages-lock.json"
            # POSIX replaces a read-only file as long as its folder is writable, so the folder is locked there.
            blocked = lock_file if os.name == "nt" else project
            original_mode = stat.S_IMODE(blocked.stat().st_mode)
            if point == "post-install":
                blocked.chmod(original_mode & ~0o222)
            try:
                started, message = console(f"package.update {PACKAGE}", allow_fail=True)
                entry["started"] = started
                state = wait_idle(name)
            finally:
                blocked.chmod(original_mode)
            entry["error"] = state["error"] or message
            if point == "initialize":
                entry["loadFailures"] = state.get("loadFailures")
            after = snapshot(project, state)
            entry["restored"] = after == baseline
            if not entry["restored"]:
                entry["difference"] = {key: {"before": baseline[key], "after": after[key]}
                                       for key in baseline if baseline[key] != after[key]}
            compiled, detail = recompile_ok()
            entry["scriptsCompile"] = compiled
            entry["expectedText"] = expected in entry["error"]
            entry["status"] = "passed" if entry["restored"] and compiled and entry["expectedText"] and entry["error"] else "failed"
            atomic_write_json(report_path, report)

        # A valid update afterwards.
        script.write_text("public static class UsesProbe { public static int Value => ProbeRollback.Api.OnlyInB(); }\n",
                          encoding="utf-8")
        publish(base, [("1.0.0", "/a.zip", a_bytes, None), ("2.0.0", "/b.zip", good_b, None)])
        refresh_registry()
        started, message = console(f"package.update {PACKAGE}", allow_fail=True)
        state = wait_idle("valid update")
        final = snapshot(project, state)
        lock = json.loads((project / "packages-lock.json").read_text(encoding="utf-8-sig"))
        locked = lock.get("packages", {}).get(PACKAGE, {})
        compiled, detail = recompile_ok()
        success = {"started": started, "message": message, "state": state, "lockEntry": locked,
                   "scriptsCompile": compiled, "backupEntries": final["backupEntries"],
                   "assemblyChanged": final["builtAssemblies"] != baseline["builtAssemblies"]}
        success["status"] = "passed" if (state["installedVersion"] == "2.0.0" and not state["error"]
                                         and locked.get("version") == "2.0.0" and locked.get("sha256") == sha(good_b)
                                         and compiled and not final["backupEntries"] and success["assemblyChanged"]) else "failed"
        report["validUpdate"] = success
        failed = [s["name"] for s in report["scenarios"] if s["status"] != "passed"]
        if success["status"] != "passed":
            failed.append("valid-update")
        # The in-process compiler refuses a project path whose form differs from the output path (a mapped
        # drive resolved to its UNC path); every recompile then ran a separate dotnet build beside package work.
        editor_log.flush()
        if b"differs from the editor's" in (logs / "editor.log").read_bytes():
            failed.append("script-compiler-path-mismatch")
        report["status"] = "failed" if failed else "passed"
        report["failed"] = failed
    except Exception as error:  # noqa: BLE001 - recorded in the report
        report["status"] = "error"
        report["error"] = repr(error)
    finally:
        if editor is not None:
            kill_tree(editor)
        server.shutdown()
        server.server_close()
        report["seconds"] = round(time.monotonic() - started_at, 1)
        atomic_write_json(report_path, report)
    print(json.dumps({k: report.get(k) for k in ("status", "failed", "error")}, indent=2))
    print(f"report: {report_path}")
    return 0 if report["status"] == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
