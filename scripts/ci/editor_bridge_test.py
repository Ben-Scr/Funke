#!/usr/bin/env python3
"""Exercise editor CLI results through a private real editor and retain process evidence."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import time
import uuid

from standalone_sdk_test import atomic_write_json, kill_tree


def verify(cli: Path, editor_exe: Path, root: Path, timeout: int, ui_editor: bool = False) -> dict:
    root.mkdir(parents=True, exist_ok=False)
    logs = root / "logs"
    logs.mkdir()
    env = os.environ | {"FUNKE_USER_DATA_ROOT": str(root / "user-data"), "FUNKE_EDITOR_BRIDGE": "1"}
    report = {"schemaVersion": 1, "runId": root.name, "status": "running", "platform": platform.platform(),
              "cli": str(cli), "editor": str(editor_exe), "steps": []}
    report_path = root / "report.json"

    def run(label, args, expected=0, json_output=False, seconds=None):
        index = len(report["steps"])
        out_file, err_file = logs / f"{index:03d}-{label}.stdout", logs / f"{index:03d}-{label}.stderr"
        step = {"name": label, "command": list(map(str, args)), "expectedExitCode": expected,
                "stdout": str(out_file), "stderr": str(err_file), "status": "running"}
        report["steps"].append(step)
        atomic_write_json(report_path, report)
        started = time.monotonic()
        with out_file.open("wb") as out, err_file.open("wb") as err:
            process = subprocess.Popen(args, cwd=root, env=env, stdout=out, stderr=err,
                                       creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
            try:
                step["exitCode"] = process.wait(timeout=seconds or timeout)
            except subprocess.TimeoutExpired:
                kill_tree(process)
                step["status"] = "failed"
                step["error"] = "process_timeout"
                raise
            finally:
                step["seconds"] = round(time.monotonic() - started, 3)
                atomic_write_json(report_path, report)
        result = None
        if step["exitCode"] not in (expected if isinstance(expected, tuple) else (expected,)):
            step["status"] = "failed"
            detail = (err_file.read_bytes() or out_file.read_bytes())[-1000:].decode("utf-8", "replace").strip()
            raise RuntimeError(f"{label}: expected exit {expected}, observed {step['exitCode']}; see {err_file}: {detail}")
        if json_output:
            result = json.loads(out_file.read_text(encoding="utf-8-sig"))
        step["status"] = "passed"
        atomic_write_json(report_path, report)
        return result

    editor = None
    try:
        run("version", [str(cli), "--version"])
        run("create", [str(cli), "create", "BridgeProbe", "--path", str(root), "--no-git", "--no-register"])
        project = root / "BridgeProbe"
        report["project"] = str(project)
        project_file = project / "project.json"
        settings = json.loads(project_file.read_text(encoding="utf-8-sig"))
        settings["prefsProfile"] = root.name
        if ui_editor:
            if "Funke.3D" not in settings["modules"]:
                settings["modules"].append("Funke.3D")
            current_version = settings["projectFormatVersion"]
            settings.update(projectFormatVersion=1, assetSerializationFormat="Json")
            fixture = Path(__file__).resolve().parents[2] / "Tests/Fixtures/PhysicsReflection"
            shutil.copyfile(fixture / "external.glb", project / "Assets/Probe.glb")
            shutil.copyfile(fixture / "asymmetric external.bin", project / "Assets/asymmetric external.bin")
            data_asset = project / "Assets/Probe.dataasset"
            atomic_write_json(data_asset, {"version": 1, "value": "format probe"})
        project_file.write_text(json.dumps(settings, indent=2), encoding="utf-8")
        scene_file = project / "Assets/Scenes/SampleScene.scene"
        scene = json.loads(scene_file.read_text(encoding="utf-8-sig"))
        scene["entities"] = [
            {"name": "Camera", "Transform2D": {"scaleX": 1, "scaleY": 1},
             "Camera2D": {"orthoSize": 5, "zoom": 1}},
            {"name": "Same name", "uuid": "9007199254740993", "Transform2D": {"posX": 3, "posY": 4},
             "Scripts": [{"className": "BridgeInspectionProbe", "enabled": True}]},
            {"name": "Same name", "uuid": "9007199254740995", "Transform2D": {"posX": 5, "posY": 6}},
        ]
        scene_file.write_text(json.dumps(scene, indent=2), encoding="utf-8")
        if ui_editor:
            env["FUNKE_UIEDITOR_PREFERENCES"] = str(root / "preferences.json")
            atomic_write_json(root / "preferences.json", {"AutoSaveScenes": False, "AutoSavePrefabs": False})
            other = {"name": "Second", "sceneId": "74742001", "version": scene["version"],
                     "entities": [{"name": "Other", "uuid": "74742002"}], "systems": []}
            atomic_write_json(scene_file.with_name("Second.scene"), other)
            atomic_write_json(scene_file.with_name("Runtime.scene"), {
                "name": "Runtime", "sceneId": "74742003", "version": scene["version"],
                "entities": [{"name": name, "uuid": str(74742004 + i), "Transform3D": {}, "MeshRenderer": {}}
                             for i, name in enumerate(("Cube", "Behind"))], "systems": []})
        probe = project / "Assets/Scripts/BridgeInspectionProbe.cs"
        probe.parent.mkdir(parents=True, exist_ok=True)
        extra_fields = ("".join(f"public int Field{i:03d}; " for i in range(140))
                        + "public readonly int Computed = 17; ") if ui_editor else ""
        probe.write_text("using Funke; public class BridgeInspectionProbe : EntityScript { "
                         "public int Score = 7; public ulong Large = 18446744073709551615; "
                         'public string Caption = "Grüße"; ' + extra_fields + "}", encoding="utf-8")
        if ui_editor:
            probe.with_name("BridgeGlobal.cs").write_text(
                "using Funke; public class BridgeGlobal : GlobalSystem {}", encoding="utf-8")
        with (logs / "editor.log").open("wb") as editor_log:
            launch = [str(editor_exe), f"--project={project}", "--mute"]
            if not ui_editor:
                launch.append("--background")
            editor = subprocess.Popen(launch, cwd=root, env=env, stdout=editor_log, stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
            report["editorPid"] = editor.pid

            def bridge(command, *args, expected=0, json_output=True):
                argv = [str(cli), "editor", command, *map(str, args), "--pid", str(editor.pid),
                        "--project", str(project)]
                if "--timeout" not in args:
                    argv += ["--timeout", str(timeout)]
                if json_output:
                    argv.append("--json")
                return run(command + ("-json" if json_output else "-text"), argv, expected, json_output, timeout + 10)

            discovery = root / "user-data/Funke/EditorBridge" / f"{editor.pid}.json"
            deadline = time.monotonic() + timeout
            while not discovery.is_file():
                if editor.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("Editor did not publish its bridge; see editor.log")
                time.sleep(0.1)
            report["initialState"] = bridge("status")
            # The bridge answers before the startup load and splash finish; every command but status is refused until then.
            while report["initialState"].get("busy"):
                if editor.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError(f"Editor stayed busy: {report['initialState']['busy']}; see editor.log")
                time.sleep(0.2)
                report["initialState"] = bridge("status")
            if ui_editor:
                state = bridge("exec", "uied window.state")
                if state["output"].strip() != "maximized":
                    raise RuntimeError(f"UIEditor must be maximized: {state}")
                assert report["initialState"]["entityCount"] == 3, report["initialState"]
                assert json.loads(project_file.read_text(encoding="utf-8-sig"))["projectFormatVersion"] == current_version
                assert json.loads((project / "project.json.pre-v1.bak").read_text(encoding="utf-8-sig")) == settings
                for command in ("on", "mode rect", "texture 0", "color 0.2 0.5 1 0.9"):
                    bridge("exec", "editor.brush " + command)
                brush = bridge("exec", "editor.brush status")["output"].strip()
                assert brush == "mode Rectangle, texture 0, enabled yes", brush
                bridge("exec", "editor.brush off")
                assert "enabled no" in bridge("exec", "editor.brush")["output"]
                bridge("exec", "editor.brush mode paint")
            bridge("recompile")
            edit_scene = bridge("scenes")["scenes"][0]
            scene_id = edit_scene["sceneId"]
            page1 = bridge("entities", "--scene-id", scene_id, "--name", "Same name", "--limit", "1")
            assert page1["entities"][0]["id"] == "9007199254740993", page1
            script_component = "script:type:BridgeInspectionProbe"
            assert script_component in page1["entities"][0]["components"], page1
            page2 = bridge("entities", "--scene-id", scene_id, "--name", "Same name", "--limit", "1", "--cursor", page1["nextCursor"])
            assert page2["entities"][0]["id"] == "9007199254740995" and not page2["nextCursor"], page2
            bridge("schema", "--component", "Transform2D")
            inspected = bridge("inspect", "--scene-id", scene_id, "--entity-id", "9007199254740993",
                               "--component", script_component)
            fields = {field["path"]: field for field in inspected["components"][0]["values"]}
            assert fields["Score"]["value"] == 7 and fields["Large"]["value"] == "18446744073709551615", fields
            assert fields["Caption"]["value"] == "Grüße", fields
            if ui_editor:
                bridge("select", "9007199254740993")
                bridge("exec", "uied inspector.scroll end")
                parts = bridge("exec", "uied parts")["output"]
                assert ".Field139 " in parts and ".Computed " not in parts, parts[-800:]
                bridge("exec", "uied inspector.view detailed")
                bridge("exec", "uied inspector.scroll end")
                parts = bridge("exec", "uied parts")["output"]
                assert ".Computed " in parts, parts[-800:]
                deadline = time.monotonic() + timeout
                while json.loads((root / "preferences.json").read_text(encoding="utf-8-sig")).get("InspectorComponentView") != "Detailed":
                    if time.monotonic() >= deadline:
                        raise RuntimeError("The detailed Inspector preference did not persist")
                    time.sleep(0.1)
                bridge("exec", "uied inspector.view normal")
            bridge("inspect", "--scene-id", scene_id, "--entity-id", "9007199254740993",
                   "--component", script_component, "--property", "NoSuchField", expected=1)
            bridge("inspect", "--scene-id", scene_id, "--entity-id", "0", expected=1)
            unchanged = bridge("scenes")["scenes"][0]
            assert unchanged["revision"] == edit_scene["revision"] and unchanged["dirty"] == edit_scene["dirty"], unchanged
            if ui_editor:
                def late_field():
                    data = bridge("inspect", "--scene-id", scene_id, "--entity-id", "9007199254740993",
                                  "--component", script_component, "--property", "Field139")
                    return data["components"][0]["values"][0]["value"]

                bridge("exec", "uied inspector.set type:BridgeInspectionProbe.Field139 42")
                assert late_field() == 42
                bridge("exec", "editor.undo")
                assert late_field() == 0

            def batch(operations, *, dry_run=False, expected=0, target=None, request_id=None):
                target = target or bridge("scenes")["scenes"][0]
                request = {"schemaVersion": 1, "requestId": request_id or uuid.uuid4().hex, "target": target,
                           "expectedRevision": target["revision"], "expectedSchemaRevision": target["schemaRevision"],
                           "dryRun": dry_run, "operations": operations}
                file = root / (request["requestId"] + ".json")
                file.write_text(json.dumps(request), encoding="utf-8")
                return bridge("apply", "--file", file, expected=expected), file

            creation = [{"op": "entity.create", "localId": "player", "name": "Agent Player"},
                        {"op": "component.add", "entity": {"localId": "player"}, "component": "Transform2D"},
                        {"op": "component.add", "entity": {"localId": "player"}, "component": "SpriteRenderer"},
                        {"op": "property.set", "entity": {"localId": "player"}, "component": "Transform2D", "property": "Position", "value": [2, 3]}]
            dry_result, _ = batch(creation, dry_run=True)
            assert dry_result["ok"] is True
            absent = bridge("entities", "--scene-id", scene_id, "--name", "Agent Player")
            assert not absent["entities"], absent
            invalid = creation + [{"op": "component.add", "entity": {"localId": "player"}, "component": "__missing__"}]
            batch(invalid, expected=1)
            assert not bridge("entities", "--scene-id", scene_id, "--name", "Agent Player")["entities"]
            old_target = bridge("scenes")["scenes"][0]
            created, request_file = batch(creation)
            player_id = created["created"]["player"]
            assert bridge("apply", "--file", request_file) == created
            batch([{"op": "entity.rename", "entity": {"id": player_id}, "name": "Stale"}], target=old_target, expected=1)
            batch([{"op": "history.undo"}])
            assert not bridge("entities", "--scene-id", scene_id, "--name", "Agent Player")["entities"]
            batch([{"op": "history.redo"}])
            restored = bridge("inspect", "--scene-id", scene_id, "--entity-id", player_id,
                              "--component", "Transform2D", "--property", "Position")
            assert restored["components"][0]["values"][0]["value"] == [2, 3], restored
            bridge("save-scene")
            bridge("play", "--frames", "3")
            runtime_scene = bridge("scenes")["scenes"][0]
            assert runtime_scene["context"] == "runtime" and runtime_scene["sceneInstanceId"] != edit_scene["sceneInstanceId"], runtime_scene
            runtime = bridge("inspect", "--scene-id", runtime_scene["sceneId"], "--entity-id", "9007199254740993",
                             "--component", script_component, "--property", "Score")
            assert runtime["components"][0]["values"][0]["value"] == 7, runtime
            bridge("entities", "--scene-id", runtime_scene["sceneId"], "--scene-instance-id", edit_scene["sceneInstanceId"], expected=1)
            bridge("stop")
            for json_output in (False, True):
                bridge("exec", "__funke_intentionally_unknown_command__", expected=1, json_output=json_output)
                bridge("exec", "help", json_output=json_output)
                bridge("recompile", json_output=json_output)
                broken = project / "Assets/Scripts/IntentionallyBroken.cs"
                broken.parent.mkdir(parents=True, exist_ok=True)
                broken.write_text("public class IntentionallyBroken { deliberately invalid C# }", encoding="utf-8")
                try:
                    bridge("recompile", expected=1, json_output=json_output)
                finally:
                    broken.unlink()
                bridge("recompile", json_output=json_output)
                bridge("play", "--frames", "3", "--size", "640x360", "--fixed-step", "60", json_output=json_output)
                script = root / "failed-command.json"
                script.write_text(json.dumps({"steps": [{"frame": 0, "command": "__funke_intentionally_unknown_command__"}]}), encoding="utf-8")
                bridge("input", script, expected=1, json_output=json_output)
                obstacle = root / "not-a-directory"
                obstacle.write_text("blocks screenshot output", encoding="utf-8")
                script.write_text(json.dumps({"steps": [{"frame": 0, "screenshot": str(obstacle / "fail.png")}]}), encoding="utf-8")
                bridge("input", script, expected=1, json_output=json_output)
                bridge("screenshot", obstacle / "fail.png", expected=1, json_output=json_output)
                bridge("screenshot", root / ("json.png" if json_output else "text.png"), "--size", "640x360", json_output=json_output)
                bridge("wait", "--frames", "1000000", "--timeout", "0.05", expected=3, json_output=json_output)
                bridge("stop", json_output=json_output)
                bridge("unknown-subcommand", expected=2, json_output=json_output)
                extra = ["--json"] if json_output else []
                run("no-editor", [str(cli), "editor", "status", "--pid", "4294967295", *extra], 4, json_output)
            accepted = bridge("play", "--no-wait")
            if accepted.get("completion") != "accepted":
                raise RuntimeError(f"Missing accepted state: {accepted}")
            bridge("stop")
            if ui_editor:
                # Register a level that gameplay can load without leaving it open for editing.
                bridge("exec", "uied scene.add Runtime")
                bridge("exec", "uied scene.remove Runtime")
                bridge("exec", "uied scene.add Second")
                loaded = {s["name"]: s for s in bridge("scenes")["scenes"]}
                assert loaded.keys() == {"SampleScene", "Second"}, loaded
                other_id = loaded["Second"]["sceneId"]
                batch([{"op": "entity.rename", "entity": {"id": "74742002"}, "name": "Inactive edit"}],
                      target=loaded["Second"])
                assert bridge("status")["scene"] == "SampleScene"
                assert bridge("entities", "--scene-id", other_id)["entities"][0]["name"] == "Inactive edit"
                bridge("select", player_id)
                bridge("exec", "uied entity.move Second")
                moved = bridge("status")
                assert moved["scene"] == "Second" and set(moved["unsavedScenes"]) == {"SampleScene", "Second"}, moved
                bridge("play", "--frames", "3")
                bridge("exec", "scene Runtime")
                assert bridge("status")["scenes"] == ["Runtime"]
                restored = bridge("stop")
                for key in ("scene", "scenes", "unsavedScenes"):
                    assert restored[key] == moved[key], (moved, restored)
                bridge("open-scene", "SampleScene", expected=1)
                bridge("exec", "editor.undo")
                assert bridge("status")["scene"] == "SampleScene"
                bridge("exec", "editor.redo")
                assert bridge("status")["scene"] == "Second"
                bridge("save-scene")
                assert not bridge("status")["unsavedScenes"]
                bridge("open-scene", "SampleScene")
                bridge("exec", "uied scene.add Second")
                bridge("select", player_id)
                assert bridge("status")["scene"] == "Second"
                loaded = {s["name"]: s for s in bridge("scenes")["scenes"]}
                second = loaded["Second"]["sceneId"]
                entities = bridge("entities", "--scene-id", second)["entities"]
                assert {e["name"] for e in entities} == {"Inactive edit", "Agent Player"}, entities
                bridge("screenshot", root / "additive.png", "--size", "640x360")
                base = "Assets/Prefabs/AgentPlayer.prefab"
                bridge("prefab", "create", "--scene-id", second, "--entity-id", player_id, "--path", base)
                bridge("prefab", "variant", base, "--path", "Assets/Prefabs/PlayerVariant.prefab")
                # Edit the source in a separate Inspector, without entering Prefab Mode.
                variant = project / "Assets/Prefabs/PlayerVariant.prefab"
                base_before = (project / base).read_bytes()

                def inspect_variant(command):
                    bridge("exec", "uied inspector." + command)
                    return json.loads(variant.read_text(encoding="utf-8-sig"))["Overrides"]

                layout_before = bridge("exec", "uied layout")["output"].strip()
                bridge("exec", "uied panel.detach Inspector maximized")
                assert bridge("exec", "uied panel.state Inspector")["output"].strip() == "maximized"
                bridge("exec", "uied project.open Assets/Prefabs")
                bridge("exec", "uied project.select PlayerVariant.prefab")
                assert "BoxCollider2D" in inspect_variant("add Box Collider 2D")
                assert inspect_variant("remove Sprite Renderer")["SpriteRenderer"] is None
                assert "SpriteRenderer" not in inspect_variant("restore Sprite Renderer")
                assert inspect_variant("set Sprite Renderer.SortingOrder 5")["SpriteRenderer.sortOrder"] == 5
                assert "SpriteRenderer.sortOrder" not in inspect_variant("revert Sprite Renderer")
                assert not inspect_variant("remove Box Collider 2D")
                inspect_variant("addmenu")
                inspect_variant("search BridgeInspectionProbe")
                scripts = inspect_variant("addfirst")
                assert "BridgeInspectionProbe" in json.dumps(scripts), scripts
                assert "BridgeInspectionProbe" not in json.dumps(inspect_variant("remove type:BridgeInspectionProbe"))
                assert (project / base).read_bytes() == base_before
                bridge("exec", "uied panel.detach Project maximized")
                assert bridge("exec", "uied panel.state Project")["output"].strip() == "maximized"
                bridge("exec", "uied panel.dock Inspector")
                assert bridge("exec", "uied panel.state Inspector")["output"].strip() == "docked"
                bridge("exec", "uied panel.dock Project")
                assert bridge("exec", "uied layout")["output"].strip() == layout_before
                opened = bridge("prefab", "open", base)
                batch([{"op": "entity.create", "localId": "child", "name": "Child"},
                       {"op": "entity.parent", "entity": {"localId": "child"}, "parent": {"id": opened["rootId"]}}],
                      target=opened)
                assert not bridge("prefab", "status")["entitiesOutsideRoot"]
                bridge("prefab", "save")
                bridge("prefab", "close")
                bridge("save-scene")
                bridge("open-scene", "Runtime")
                for command in ("project.open Assets/Scenes", "project.select Runtime.scene",
                                "project.rename Renamed"):
                    bridge("exec", "uied " + command)
                assert bridge("status")["scene"] == "Renamed"
                renamed = scene_file.with_name("Renamed.scene")
                assert json.loads(renamed.read_text(encoding="utf-8-sig"))["name"] == "Renamed"
                bridge("exec", "uied undo")
                assert bridge("status")["scene"] == "Runtime" and not renamed.exists()
                bridge("exec", "uied redo")
                assert bridge("status")["scene"] == "Renamed" and renamed.exists()
                bridge("exec", "uied panel EditorView")
                bridge("exec", "uied view.mode 3d")
                bridge("select", "Cube")
                bridge("exec", "uied view.frame")
                picks = []
                for point in ("0.5 0.5", "0.5 0.5", "0.01 0.01"):
                    bridge("exec", "editor.pick " + point)
                    picks.append(bridge("exec", "editor.pick status")["output"].split("selected entity ")[-1].strip())
                assert picks[0] != picks[1] and "none" not in picks[:2] and picks[2] == "none", picks
                def wait_for_scene(name, names):
                    deadline = time.monotonic() + timeout
                    while True:
                        state = bridge("status")
                        if not state.get("busy") and state["scene"] == name and state["scenes"] == names:
                            return
                        if time.monotonic() >= deadline:
                            raise RuntimeError(f"Scene load did not finish: {state}")
                        time.sleep(0.1)

                bridge("exec", "uied scene.open SampleScene")
                wait_for_scene("SampleScene", ["SampleScene"])
                bridge("exec", "uied scene.append Renamed")
                wait_for_scene("SampleScene", ["SampleScene", "Renamed"])
                scenes_before = {s["name"]: s["sceneId"] for s in bridge("scenes")["scenes"]}
                changed = json.loads(renamed.read_text(encoding="utf-8-sig"))
                changed["entities"][0]["name"] = "Externally edited"
                atomic_write_json(renamed, changed)
                deadline = time.monotonic() + timeout
                while True:
                    wait_for_scene("SampleScene", ["SampleScene", "Renamed"])
                    # File monitoring may start the reload between the status and scenes calls.
                    reply = bridge("scenes", expected=(0, 3))
                    if reply.get("busy"):
                        assert reply.get("error") == "busy: a scene is loading", reply
                    else:
                        current = {s["name"]: s["sceneId"] for s in reply["scenes"]}
                        if current["Renamed"] != scenes_before["Renamed"]:
                            break
                    if time.monotonic() >= deadline:
                        raise RuntimeError("The inactive scene did not reload")
                    time.sleep(0.2)
                assert current["SampleScene"] == scenes_before["SampleScene"]
                edited = bridge("entities", "--scene-id", current["Renamed"])["entities"]
                assert "Externally edited" in {e["name"] for e in edited}, edited
                for command in ("project.open Assets", "project.select Probe.glb", "project.importprefab"):
                    bridge("exec", "uied " + command)
                generated = [project / "Assets" / name for name in ("Probe.prefab", "Probe.mesh-0.gltf")]
                generated += [path.with_name(path.name + ".meta") for path in generated]
                imported = {path: path.read_bytes() for path in generated}
                bridge("exec", "uied undo")
                assert not any(path.exists() for path in generated)
                assert (project / "Assets/Probe.glb").exists()
                bridge("exec", "uied redo")
                assert all(path.read_bytes() == contents for path, contents in imported.items())

                bridge("exec", "uied settings.open project maximized")
                assert bridge("exec", "uied settings.state")["output"].strip() == "maximized"
                bridge("exec", "uied settings.category Systems")
                assert bridge("exec", "uied settings.get BridgeGlobal")["output"].strip() == "0"
                bridge("exec", "uied settings.set BridgeGlobal=1")
                assert bridge("exec", "uied settings.get BridgeGlobal")["output"].strip() == "1"
                bridge("exec", "uied settings.category Editor")
                files = [scene_file, renamed, generated[0], data_asset]
                for encoding in ("Binary", "JSON"):
                    bridge("exec", f"uied settings.set Asset Format={encoding}")
                    wait_for_scene("SampleScene", ["SampleScene", "Renamed"])
                    for path in files:
                        if encoding == "Binary":
                            assert path.read_bytes().startswith(b"FNKS"), path
                        else:
                            assert isinstance(json.loads(path.read_text(encoding="utf-8-sig")), dict), path
                assert json.loads(data_asset.read_text(encoding="utf-8-sig"))["value"] == "format probe"
                assert json.loads(renamed.read_text(encoding="utf-8-sig"))["entities"][0]["name"] == "Externally edited"
                bridge("exec", "uied settings.close")
                settings = json.loads(project_file.read_text(encoding="utf-8-sig"))
                assert any(item["className"] == "type:BridgeGlobal" and item["active"]
                           for item in settings["globalSystems"]), settings["globalSystems"]
                bridge("quit", "--save")
                editor.wait(timeout=timeout)
                editor = None
                report["cleanup"] = "UIEditor quit through bridge"

                # Recovery must pick a free name, remain unsaved, and never write back into the failed file.
                reserved = scene_file.with_name("Untitled.scene")
                reserved.write_bytes(scene_file.read_bytes())
                broken = scene_file.with_name("Corrupt.scene")
                broken.write_bytes(b"{broken")
                fallback = scene_file.with_name("Untitled 2.scene")
                for name in ("Missing", "Corrupt"):
                    steps = [{"at": "0.2s", "command": "uied window.state"}]
                    if name == "Corrupt":
                        steps.append({"at": "0.5s", "command": "uied scene.save"})
                    script = root / f"recover-{name}.json"
                    atomic_write_json(script, {"steps": steps})
                    run(f"recover-{name}", [*launch, f"--scene={name}", f"--input-script={script}", "--exit-after=1.2"])
                    log = Path(report["steps"][-1]["stdout"]).read_text(encoding="utf-8", errors="replace")
                    assert "Main window is maximized" in log and "Editing 'Untitled 2'" in log, log[-1200:]
                    assert not scene_file.with_name("Missing.scene").exists()
                    assert broken.read_bytes() == b"{broken" and reserved.read_bytes() == scene_file.read_bytes()
                    assert fallback.exists() == (name == "Corrupt")
                recovered = json.loads(fallback.read_text(encoding="utf-8-sig"))
                assert recovered["name"] == "Untitled 2" and any("Camera2D" in e for e in recovered["entities"])
            report["status"] = "passed"
    except Exception as error:
        report["status"] = "failed"
        report["error"] = str(error)
    finally:
        if editor is not None:
            kill_tree(editor)
            report["cleanup"] = "owned editor process tree terminated"
        atomic_write_json(report_path, report)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--editor", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--ui-editor", action="store_true", help="Run maximized UIEditor and exercise additive scenes")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    root = args.output.resolve() / ("bridge-" + uuid.uuid4().hex[:12])
    result = verify(args.cli.resolve(), args.editor.resolve(), root, args.timeout, args.ui_editor)
    print(json.dumps({"status": result["status"], "report": str(root / "report.json"), "error": result.get("error")}))
    return 0 if result["status"] == "passed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
