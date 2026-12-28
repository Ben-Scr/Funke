#!/usr/bin/env python3
"""`funke package add <Name>` against a loopback registry (FUNKE_PACKAGE_REGISTRY_URL).

Covers: install with a dependency, the lock and project.json it writes, an unknown name, an unreachable
registry, a SHA-256 mismatch that must leave the project untouched, and that modules and local packages
never contact the registry. No editor, no build, no network beyond 127.0.0.1.

    python scripts/ci/cli_package_registry_test.py [--funke <funke exe>] [--keep]
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import http.server
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NO_WINDOW = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
APP, LIB = "Probe.RegistryApp", "Probe.RegistryLib"


def manifest(name: str, version: str, dependencies: str = "") -> str:
    return (f'return {{ name = "{name}", version = "{version}", description = "CLI registry fixture", '
            f'dependencies = {{ {dependencies} }}, layers = {{ csharp = {{ sources = {{ "CSharp/**.cs" }} }} }} }}\n')


def archive(name: str, version: str, dependencies: str = "") -> bytes:
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as zipped:
        zipped.writestr(f"{name}/funke-package.lua", manifest(name, version, dependencies))
        zipped.writestr(f"{name}/CSharp/Api.cs", f"namespace {name.replace('.', '')} {{ public static class Api {{ }} }}\n")
    return output.getvalue()


class Registry(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    files: dict[str, bytes] = {}
    requests: list[str] = []

    def log_message(self, *args):
        pass

    def do_GET(self):
        Registry.requests.append(self.path)
        body = self.files.get(self.path.split("?")[0])
        self.send_response(200 if body is not None else 404)
        self.send_header("Content-Length", str(len(body or b"")))
        self.end_headers()
        if body:
            try:
                self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
                pass


def publish(base: str, app_sha: str | None = None) -> None:
    app, lib = archive(APP, "1.2.0", f'"{LIB}@^1.0.0"'), archive(LIB, "1.0.3")
    Registry.files = {"/app.zip": app, "/lib.zip": lib}
    Registry.files["/index.json"] = json.dumps({"packages": [
        {"name": APP, "description": "fixture", "layers": ["csharp"], "version": "1.2.0",
         "downloadUrl": base + "/app.zip", "sha256": app_sha or hashlib.sha256(app).hexdigest(),
         "dependencies": [f"{LIB}@^1.0.0"]},
        {"name": LIB, "description": "fixture", "layers": ["csharp"], "version": "1.0.3",
         "downloadUrl": base + "/lib.zip", "sha256": hashlib.sha256(lib).hexdigest()},
    ]}).encode()


def snapshot(project: Path) -> dict[str, str]:
    result = {}
    for relative in ("project.json", "packages-lock.json", "Packages/FunkePackages.props"):
        path = project / relative
        result[relative] = hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else "<absent>"
    packages = project / "Packages"
    result["folders"] = ",".join(sorted(entry.name for entry in packages.iterdir() if entry.is_dir())) if packages.is_dir() else ""
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--funke", default=str(ROOT / "bin" / "Release-windows-x86_64" / "Funke-CLI" / "funke.exe"))
    parser.add_argument("--keep", action="store_true", help="Keep the temporary projects")
    args = parser.parse_args()
    funke = Path(args.funke)
    if not funke.is_file():
        sys.exit(f"funke not found: {funke}")

    work = Path(tempfile.mkdtemp(prefix="funke-cli-registry-"))
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Registry)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_address[1]}"
    failures: list[str] = []

    def run(project: Path | None, *arguments: str, registry: str | None = base + "/index.json"):
        environment = dict(os.environ)
        environment.pop("FUNKE_PACKAGE_REGISTRY_URL", None)
        if registry:
            environment["FUNKE_PACKAGE_REGISTRY_URL"] = registry
        command = [str(funke), *arguments] + (["--project", str(project)] if project else [])
        return subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace",
                              env=environment, timeout=300, creationflags=NO_WINDOW)

    def check(label: str, condition: bool, detail: str = "") -> None:
        print(("ok   " if condition else "FAIL ") + label + ("" if condition else f"  {detail}"))
        if not condition:
            failures.append(label)

    def new_project(name: str) -> Path:
        created = run(None, "create", name, "--path", str(work), "--no-git", "--no-register", "--no-compile")
        if created.returncode != 0:
            sys.exit(f"funke create failed: {created.stderr}")
        return work / name

    try:
        # 1. Install with a dependency.
        publish(base)
        project = new_project("Install")
        result = run(project, "package", "add", APP, "--json")
        check("install exits 0", result.returncode == 0, result.stderr[-600:])
        payload = json.loads(result.stdout) if result.returncode == 0 else {}
        installed = {item["name"]: item for item in payload.get("installed", [])}
        check("json names the package and its dependency", payload.get("added") == APP and set(installed) == {APP, LIB}
              and installed.get(LIB, {}).get("dependency") is True and installed.get(APP, {}).get("version") == "1.2.0", result.stdout)
        check("both folders exist", all((project / "Packages" / name / "funke-package.lua").is_file() for name in (APP, LIB)))
        settings = json.loads((project / "project.json").read_text(encoding="utf-8-sig"))
        check("project.json lists the requested package", APP in json.dumps(settings.get("packages", settings)))
        lock = (project / "packages-lock.json").read_text(encoding="utf-8-sig") if (project / "packages-lock.json").is_file() else ""
        check("packages-lock.json pins both releases", APP in lock and LIB in lock and "1.0.3" in lock and "registry" in lock, lock[:300])
        check("no backup or temp index left", not (project / ".funke" / "cli-registry-index.json").exists())
        listed = run(project, "package", "list", "--json")
        names = {entry["name"]: entry for entry in json.loads(listed.stdout)} if listed.returncode == 0 else {}
        check("package list shows it enabled", names.get(APP, {}).get("enabled") is True and LIB in names, listed.stdout[-300:])
        again = run(project, "package", "add", APP)
        check("second add is a no-op success", again.returncode == 0 and "already" in again.stdout, again.stdout + again.stderr)

        # 2. Unknown name.
        project = new_project("Unknown")
        before = snapshot(project)
        result = run(project, "package", "add", "Probe.Registry")
        check("unknown name exits 1", result.returncode == 1, str(result.returncode))
        check("unknown name is explained with similar names", "not in the package registry" in result.stderr and APP in result.stderr, result.stderr)
        check("unknown name changes nothing", snapshot(project) == before)

        # Each simultaneous lookup has a different answer. A shared file can leak the other response.
        for suffix in ("Alpha", "Beta"):
            Registry.files[f"/{suffix}.json"] = Registry.files["/index.json"].replace(APP.encode(), (APP + suffix).encode())
        with ThreadPoolExecutor(max_workers=2) as pool:
            lookups = [pool.submit(run, project, "package", "add", "Probe.Registry", registry=f"{base}/{s}.json")
                       for s in ("Alpha", "Beta")]
            for suffix, task in zip(("Alpha", "Beta"), lookups):
                result = task.result()
                check(f"concurrent lookup sees its own {suffix} index",
                      result.returncode == 1 and APP + suffix in result.stderr and LIB in result.stderr, result.stderr)
        check("private registry directories removed", not list((project / ".funke").glob("cli-registry-*")))

        # A sharing violation during replacement must leave the previous result and unrelated siblings alone.
        if os.name == "nt":
            tool = funke.with_name("Funke-PackageTool.exe")
            if not tool.exists():
                tool = funke.parent.parent / "Funke-PackageTool" / tool.name
            output = work / "existing.json"
            output.write_bytes(b"old")
            other = work / "existing.json.tmp"
            other.write_bytes(b"other")
            fetch = [str(tool), "registry-fetch", base + "/index.json", str(output)]
            with output.open("rb"):
                failed = subprocess.run(fetch, capture_output=True, timeout=30, creationflags=NO_WINDOW)
            check("failed index replacement preserves previous file", failed.returncode != 0 and output.read_bytes() == b"old")
            check("failed index replacement cleans staging file", not list(work.glob(".registry-*.tmp")))
            retry = subprocess.run(fetch, capture_output=True, timeout=30, creationflags=NO_WINDOW)
            check("retry publishes complete index", retry.returncode == 0 and output.read_bytes() == Registry.files["/index.json"])
            check("unrelated temporary file survives", other.read_bytes() == b"other")

        # 3. Registry unreachable.
        stale = project / ".funke" / "cli-registry-index.json"
        stale.parent.mkdir(exist_ok=True)
        stale.write_bytes(Registry.files["/index.json"])
        result = run(project, "package", "add", APP, registry="http://127.0.0.1:9/index.json")
        check("unreachable registry exits 1", result.returncode == 1, str(result.returncode))
        check("unreachable registry is named", "could not be reached" in result.stderr and "127.0.0.1:9" in result.stderr, result.stderr)
        check("unreachable registry changes nothing", snapshot(project) == before)
        check("offline lookup ignores unrelated old index", stale.is_file() and stale.read_bytes() == Registry.files["/index.json"])
        stale.unlink(missing_ok=True)

        # 4. Corrupt release: the dependency downloads first and must be removed again.
        publish(base, app_sha="0" * 64)
        result = run(project, "package", "add", APP)
        check("sha mismatch exits 1", result.returncode == 1, str(result.returncode))
        check("sha mismatch is reported", "SHA-256" in result.stderr, result.stderr)
        check("sha mismatch restores the project", snapshot(project) == before, f"{snapshot(project)} != {before}")

        # 5. Modules and local packages never ask the registry.
        Registry.requests.clear()
        result = run(project, "package", "add", "Funke.Physics2D", registry="http://127.0.0.1:9/index.json")
        check("module add works without a registry", result.returncode == 0 and not Registry.requests, result.stderr)
        local = work / "Local" / "Probe.LocalOnly"
        (local / "CSharp").mkdir(parents=True)
        (local / "funke-package.lua").write_text(manifest("Probe.LocalOnly", "0.1.0"), encoding="utf-8")
        (local / "CSharp" / "Api.cs").write_text("namespace ProbeLocalOnly { public static class Api { } }\n", encoding="utf-8")
        result = run(project, "package", "add", str(local), registry="http://127.0.0.1:9/index.json")
        check("local folder add works without a registry", result.returncode == 0 and not Registry.requests, result.stderr)
        result = run(project, "package", "add", "Probe.LocalOnly", registry="http://127.0.0.1:9/index.json")
        check("a name already on disk works without a registry", result.returncode == 0 and not Registry.requests, result.stderr)
    finally:
        server.shutdown()
        if not args.keep:
            shutil.rmtree(work, ignore_errors=True)
        else:
            print(f"kept {work}")

    print(f"{'FAILED: ' + ', '.join(failures) if failures else 'all checks passed'}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
