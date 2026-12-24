"""Edit a running script during Play for C#, Bolt and native C++, and check that the new code runs without leaving Play.

Uses the projects of script_host_lifecycle.py in a background Editor per language, with user data of its own.
"""
from __future__ import annotations

import concurrent.futures
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

import script_host_lifecycle as hosts

# The probe's first Update is logged once per instance, so the new text also proves that instances were recreated.
EDITS = {"csharp": "HostProbe.cs", "bolt": "HostProbe.bolt", "native": "HostProbe.cpp"}


def wait_for(process, log, pattern, start, seconds, what):
    """Offset behind the first match after `start`."""
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        text = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
        match = re.compile(pattern).search(text, start)
        if match:
            return match.end()
        if process.poll() is not None:
            raise RuntimeError(f"the Editor exited with {process.returncode} before {what}, see {log}")
        time.sleep(0.2)
    raise RuntimeError(f"no {what} within {seconds} s, see {log}")


def reload(language, args):
    project = hosts.stage(language, args)
    # The driver would start over after the reload and look for entities it already destroyed.
    scene_file = project / "Assets/Scenes/SampleScene.scene"
    scene = json.loads(scene_file.read_text(encoding="utf-8"))
    scene["entities"] = [entity for entity in scene["entities"] if entity["name"] != "Driver"]
    scene_file.write_text(json.dumps(scene, indent=2), encoding="utf-8")
    root = args.output / language
    log = root / "editor.log"
    env = {**os.environ, "FUNKE_LOG_FILE": str(log), "FUNKE_USER_DATA_ROOT": str(root / "user-data"), "FUNKE_EDITOR_BRIDGE": "1",
           "FUNKE_UIEDITOR_PREFERENCES": str(root / "editor-preferences.json")}
    # By default a recompile leaves Play.
    (root / "editor-preferences.json").write_text(json.dumps({"ExitPlayModeOnRecompilation": False}), encoding="utf-8")

    def bridge(*command):
        return subprocess.run([str(args.cli), "editor", *command, "--project", str(project)], env=env, capture_output=True,
                              text=True, encoding="utf-8", errors="replace", timeout=60)

    process = subprocess.Popen([str(args.editor), f"--project={project}", "--background", "--mute", "--prefs-profile=script-hosts"],
                               env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        deadline = time.monotonic() + 60
        while bridge("play").returncode:
            if time.monotonic() > deadline or process.poll() is not None:
                raise RuntimeError(f"Play did not start, see {log}")
            time.sleep(0.5)
        running = wait_for(process, log, rf"\[Probe\] {language} placed update\b", 0, 60, "first update")
        source = project / "Assets" / EDITS[language]
        text = source.read_text(encoding="utf-8")
        assert text.count('Say("update")') == 1
        source.write_text(text.replace('Say("update")', 'Say("update edited")'), encoding="utf-8")
        edited = time.monotonic()
        wait_for(process, log, rf"\[Probe\] {language} placed update edited", running, 45, "update of the edited script")
        seconds = time.monotonic() - edited
        time.sleep(1)
        status = bridge("status").stdout
        if not re.search(r"play", status, re.I) or re.search(r"playing\W+(false|no)", status, re.I):
            raise RuntimeError(f"Play ended during the reload: {status}")
        after = log.read_text(encoding="utf-8", errors="replace")[running:]
        if re.search(r"\[Probe\] \w+ \w+ quit", after):
            raise RuntimeError("the reload stopped Play")
        problems = [line for line in after.splitlines() if re.search(r"\[(error|critical)\]", line)]
        return language, seconds, problems
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(30)


def main():
    parser = hosts.build_parser(__doc__)
    parser.add_argument("--editor", type=Path, default=hosts.DEFAULT_BIN / f"Funke-Editor/Funke-Editor{hosts.SUFFIX}")
    parser.set_defaults(output=hosts.REPO / "bin-int/_agent/script-hot-reload")
    args = hosts.resolve_paths(parser.parse_args())
    # C# is compiled against the ScriptCore of the program that loads it.
    args.runtime = args.editor = args.editor.resolve()
    failed = False
    with concurrent.futures.ThreadPoolExecutor() as pool:
        for future in [pool.submit(reload, language, args) for language in args.language or hosts.LANGUAGES]:
            try:
                language, seconds, problems = future.result()
            except Exception as error:  # report every language, not only the first that failed
                print(error, file=sys.stderr)
                failed = True
                continue
            print(f"[script-hot-reload] {language}: new code ran {seconds:.1f} s after the edit, still in Play, {len(problems)} errors")
            for line in problems[:10]:
                print("   ", line)
            failed |= bool(problems)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
