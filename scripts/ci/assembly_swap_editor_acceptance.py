"""EDT-012: managed assembly swap during Play through the editor's hot reload path in a private real editor.

Covers ScriptSystem::FinishManagedRebuild (the path `funke editor recompile` and a saved script take): a compile
error, a drain refused by a running script job, a retry into an assembly whose OnStart/OnDestroy throw, and the fixed
assembly. The native-handle checks live in the doctest Tests/Funke-Engine-Tests/src/ManagedAssemblySwapTests.cpp.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import time

from standalone_sdk_test import atomic_write_json, kill_tree


# Transform2D counts what native did to each probe across assemblies: Position.X = OnStart, Position.Y = OnDestroy.
SOURCE = '''//DEFINES
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using Funke;
using Funke.Jobs;
namespace SwapEditor;
public class SwapProbe : EntityScript, IHotReloadState {
    public const int Variant = //VARIANT;
    public int Authored = 1;
    public int Ticks;
    private static readonly List<SwapProbe> s_Live = new();
    private static volatile bool s_Release;
    private static bool s_Restored;
    public override void OnAwake() { s_Live.Add(this); }
    public override void OnStart() {
        var t = Transform2D!;
        t.Position = new Vector2(t.Position.X + 1, t.Position.Y);
#if SWAP_FAULTY
        throw new System.InvalidOperationException("SwapProbe OnStart failure");
#endif
    }
    public override void OnUpdate() { ++Ticks; }
    public override void OnDestroy() {
        s_Live.Remove(this);
        var t = Transform2D!;
        t.Position = new Vector2(t.Position.X, t.Position.Y + 1);
#if SWAP_FAULTY
        throw new System.InvalidOperationException("SwapProbe OnDestroy failure");
#endif
    }
    public void CaptureReloadState(ReloadState state) => state.Set("ticks", Ticks);
    public void RestoreReloadState(ReloadState state) { if (state.TryGet<int>("ticks", out var ticks)) { Ticks = ticks; s_Restored = true; } }
    [DevCommand("swap.state")]
    public static string State() => "variant=" + Variant + ";live=" + s_Live.Count + ";restored=" + (s_Restored ? 1 : 0) + ";"
        + string.Join(";", s_Live.OrderBy(p => p.Entity.Name).Select(p =>
            p.Entity.Name + "=" + (int)p.Transform2D!.Position.X + "," + (int)p.Transform2D!.Position.Y + "," + p.Authored + "," + p.Ticks));
    [DevCommand("swap.mutate")]
    public static string Mutate() { foreach (var probe in s_Live) probe.Authored = 99; return State(); }
    [DevCommand("swap.hold")]
    public static string Hold() { _ = Job.Schedule(() => { while (!s_Release) Thread.Sleep(1); }); return "held"; }
    [DevCommand("swap.release")]
    public static string Release() { s_Release = true; return "released"; }
}
'''

PROBES = {"Probe A": "9007199254740961", "Probe B": "9007199254740962"}


def source(variant, faulty=False, broken=False):
    text = SOURCE.replace("//VARIANT", str(variant)).replace("//DEFINES", "#define SWAP_FAULTY" if faulty else "")
    return text + ("\nthis is an intentional compile error;\n" if broken else "")


def parse_state(output):
    parts = dict(item.split("=", 1) for item in output.strip().split(";") if item)
    probes = {}
    for name in PROBES:
        if name in parts:
            starts, destroys, authored, ticks = map(int, parts[name].split(","))
            probes[name] = {"starts": starts, "destroys": destroys, "authored": authored, "ticks": ticks}
    return {"variant": int(parts["variant"]), "live": int(parts["live"]), "restored": int(parts["restored"]), "probes": probes}


def verify(cli, editor_exe, root):
    root.mkdir(parents=True, exist_ok=False)
    env = os.environ | {"FUNKE_USER_DATA_ROOT": str(root / "user-data"), "FUNKE_EDITOR_BRIDGE": "1"}
    report = {"status": "running", "steps": [], "states": []}
    editor = None

    def run(label, args, expected_exit=0):
        deadline = time.monotonic() + 60
        while True:
            result = subprocess.run(list(map(str, args)), cwd=root, env=env, capture_output=True, timeout=180,
                                    creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
            if result.returncode != 3 or b"editor is still loading" not in result.stdout or time.monotonic() >= deadline:
                break
            time.sleep(.1)
        index = len(report["steps"])
        (root / f"{index:02d}-{label}.stdout").write_bytes(result.stdout)
        (root / f"{index:02d}-{label}.stderr").write_bytes(result.stderr)
        report["steps"].append({"name": label, "exitCode": result.returncode})
        if result.returncode != expected_exit:
            raise RuntimeError(f"{label}: exit {result.returncode}\n" + result.stdout.decode(errors="replace")
                               + result.stderr.decode(errors="replace"))
        return result.stdout.decode("utf-8-sig")

    try:
        run("create", [cli, "create", "SwapAcceptance", "--path", root, "--no-git", "--no-register", "--no-compile"])
        project = root / "SwapAcceptance"
        script = project / "Assets/Scripts/SwapProbe.cs"
        script.write_text(source(1), encoding="utf-8")
        scene_path = project / "Assets/Scenes/SampleScene.scene"
        scene = json.loads(scene_path.read_text(encoding="utf-8-sig"))
        for name, uuid in PROBES.items():
            scene["entities"].append({"name": name, "uuid": uuid, "Transform2D": {},
                                      "Scripts": [{"className": "SwapEditor.SwapProbe", "enabled": True}],
                                      "ScriptFields": {"SwapEditor.SwapProbe": [{"name": "Authored", "type": "int", "value": "7"}]}})
        scene_path.write_text(json.dumps(scene, indent=2), encoding="utf-8")
        preferences = root / "user-data/Funke/Editor/EditorPreferences.json"
        preferences.parent.mkdir(parents=True)
        # Private user data: hot reload while Play keeps running, only on explicit recompiles.
        preferences.write_text(json.dumps({"AutoRecompileScripts": False, "RecompileScriptsOnPlay": False,
                                           "ExitPlayModeOnRecompilation": False}), encoding="utf-8")
        with (root / "editor.log").open("wb") as log:
            editor = subprocess.Popen([str(editor_exe), f"--project={project}", "--background", "--mute"],
                                      cwd=root, env=env, stdout=log, stderr=subprocess.STDOUT,
                                      creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
        deadline = time.monotonic() + 60
        discovery = root / f"user-data/Funke/EditorBridge/{editor.pid}.json"
        while not discovery.is_file():
            if editor.poll() is not None or time.monotonic() >= deadline:
                raise RuntimeError("Editor did not become available")
            time.sleep(.1)

        def bridge(command, *args, expected_exit=0):
            print(command, *args, flush=True)
            return json.loads(run(command, [cli, "editor", command, *args, "--pid", editor.pid,
                                            "--project", project, "--timeout", "120", "--json"], expected_exit))

        def state(label):
            bridge("wait", "--frames", "4")
            value = parse_state(bridge("exec", "swap.state")["output"])
            value["label"] = label
            report["states"].append(value)
            assert bridge("status")["state"] == "playing", "Play mode stopped"
            return value

        def expect(current, previous, variant, starts, destroys, authored):
            assert current["variant"] == variant, current
            # Exactly the two scene probes are live: no half-recreated set and no leftover instance.
            assert current["live"] == 2 and set(current["probes"]) == set(PROBES), current
            for name, probe in current["probes"].items():
                assert (probe["starts"], probe["destroys"], probe["authored"]) == (starts, destroys, authored), (name, current)
                if previous is not None:
                    assert probe["ticks"] > previous["probes"][name]["ticks"], (name, previous, current)

        bridge("recompile")
        bridge("play")
        v1 = state("v1")
        expect(v1, None, 1, 1, 0, 7)
        bridge("exec", "swap.mutate")

        # A compile error swaps nothing; the running instances keep ticking.
        script.write_text(source(2, faulty=True, broken=True), encoding="utf-8")
        failed = bridge("recompile", expected_exit=1)
        assert failed.get("succeeded") is False, failed
        after_compile_error = state("compile-error")
        expect(after_compile_error, v1, 1, 1, 0, 99)

        # A running script job blocks the drain: refused before teardown.
        bridge("exec", "swap.hold")
        script.write_text(source(2, faulty=True), encoding="utf-8")
        refused = bridge("recompile", expected_exit=1)
        assert refused.get("succeeded") is False and "script jobs are still running" in refused.get("errors", ""), refused
        after_drain = state("drain-refused")
        expect(after_drain, after_compile_error, 1, 1, 0, 99)

        # Retry after the job ends: commits into an assembly whose OnStart throws. Authored values return; the
        # Play-time 99 is gone. IHotReloadState restores only after a successful OnStart.
        bridge("exec", "swap.release")
        committed = bridge("recompile")
        assert committed.get("succeeded") is True and not committed.get("errors"), committed
        faulty = state("faulty")
        expect(faulty, None, 2, 2, 1, 7)
        assert faulty["restored"] == 0, faulty

        # The fixed assembly: the faulty OnDestroy still tears every instance down exactly once.
        script.write_text(source(3), encoding="utf-8")
        fixed_result = bridge("recompile")
        assert fixed_result.get("succeeded") is True, fixed_result
        fixed = state("fixed")
        expect(fixed, faulty, 3, 3, 2, 7)
        assert fixed["restored"] == 1, fixed
        assert bridge("status")["scripts"]["lastBuildSucceeded"] is True

        bridge("stop")
        errors = bridge("logs", "--level", "error")["lines"]
        expected = ("SwapProbe OnStart failure", "SwapProbe OnDestroy failure", "intentional compile error",
                    "jobs still running", "script jobs are still running", "C# build failed", "error CS")
        unexpected = [line for line in errors if not any(text in json.dumps(line) for text in expected)]
        report["unexpectedErrors"] = unexpected
        report["verified"] = ["compile-error-keeps-instances", "drain-refusal-keeps-instances",
                              "retry-commits-with-faulty-lifecycle", "fixed-assembly-recreates-once",
                              "authored-fields-and-reload-state-contract"]
        report["status"] = "passed" if not unexpected else "failed"
        assert not unexpected, unexpected
    except BaseException as error:
        report.update(status="failed", error=str(error))
        raise
    finally:
        if editor is not None and editor.poll() is None:
            kill_tree(editor)
        atomic_write_json(root / "report.json", report)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--editor", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    verify(args.cli.resolve(), args.editor.resolve(), args.root.resolve())
