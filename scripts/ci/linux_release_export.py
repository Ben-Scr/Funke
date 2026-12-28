"""Verify the installed Linux SDK selects the 2D player and enforces requested trimming."""

import json
import subprocess
import sys
import tempfile
from pathlib import Path


def verify(cli: Path, root: Path) -> None:
    project = root / "LeanPlayer"
    subprocess.run([cli, "create", project.name, "--path", root, "--no-git", "--no-register", "--no-compile"],
                   check=True)
    settings = project / "project.json"
    config = json.loads(settings.read_text(encoding="utf-8-sig"))
    config["modules"] = ["Funke.2D", "Funke.Physics2D", "Funke.Scripting.CSharp"]
    settings.write_text(json.dumps(config), encoding="utf-8")
    output = root / "Export"
    command = [cli, "build", "--project", project, "--profile", "Linux", "--output", output,
               "--release", "--exact-modules", "--json"]

    # Block only the trimmer's work directory. A failed Release must leave the output unpublished.
    blocked = project / ".funke/build/dotnet-trim"
    blocked.parent.mkdir(parents=True, exist_ok=True)
    blocked.write_text("test")
    failure = subprocess.run(command, stdout=subprocess.PIPE)
    report = json.loads(failure.stdout)
    if not failure.returncode or report["dotNetTrimStatus"] != "failed" or not report["dotNetTrimError"]:
        raise RuntimeError(f"Expected a failed trim in the Release report: {report}")
    if (output / project.name).exists():
        raise RuntimeError("Published an untrimmed Release after a trim failure")
    blocked.unlink()

    report = json.loads(subprocess.check_output(command))
    if (report["runtimeVariant"] != "v2-2d-physics2d-notextshaping" or report["fullRuntimeFallback"]
            or report["dotNetTrimStatus"] != "trimmed"
            or not 0 < report["frameworkBytesAfter"] < report["frameworkBytesBefore"]):
        raise RuntimeError(f"Unexpected Linux Release report: {report}")
    for binary in (project.name, "libFunke-Engine.so", "libwebgpu_dawn.so"):
        headers = subprocess.check_output(["readelf", "-WS", output / binary], text=True)
        if ".debug_info" in headers or ".symtab" in headers:
            raise RuntimeError(f"Private symbols in the exported {binary}")
    print(json.dumps(report))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Funke Linux Release ") as temporary:
        verify(Path(sys.argv[1]).resolve(), Path(temporary))
