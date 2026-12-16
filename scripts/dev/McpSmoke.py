"""End-to-end check of `funke mcp`: protocol handling plus every tool family against a real editor.

    python scripts/dev/McpSmoke.py [--funke <funke.exe>] [--project <dir>] [--out <dir>] [--keep-open]

Starts `funke mcp`, opens the project in a background editor through open_editor (by default a
template project it creates under bin-int/_agent, never a user project), plays it, takes
screenshots, sends input and reads logs.
An editor this script started is closed again unless --keep-open. Exit code 1 lists the failed checks.
"""
import argparse
import base64
import json
import os
import struct
import subprocess
import sys
import threading
import time
import zlib

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXPECTED_TOOLS = {
    "list_editors", "open_editor", "editor_status", "play", "stop", "pause", "resume", "step", "wait",
    "exec", "recompile", "screenshot", "tap", "click", "drag", "key", "run_input", "set_surface",
    "open_scene", "save_scene", "select", "logs", "list_scenes", "list_entities", "inspect_entity",
    "component_schema", "apply_changes", "apply_status", "apply_prefab", "prefab_mode", "create_prefab",
    "create_prefab_variant", "close_editor",
}
PREFAB_GUID = "7316204588129900417"


def write_file(path, text):
    # Temp file + replace, so a reader never sees a half-written file.
    temp = path + ".tmp"
    with open(temp, "w", encoding="utf-8", newline="\n") as file:
        file.write(text)
    os.replace(temp, path)


class Client:
    def __init__(self, funke, project, stderr_path):
        self.stderr = open(stderr_path, "wb")
        self.proc = subprocess.Popen([funke, "mcp", "--project", project], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=self.stderr)
        self.next_id = 0
        self.lines = []
        self.cond = threading.Condition()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for raw in self.proc.stdout:
            with self.cond:
                self.lines.append(raw)
                self.cond.notify_all()
        with self.cond:
            self.lines.append(None)
            self.cond.notify_all()

    def send_raw(self, text):
        self.proc.stdin.write(text.encode("utf-8") + b"\n")
        self.proc.stdin.flush()

    def receive(self, timeout):
        deadline = time.time() + timeout
        with self.cond:
            while not self.lines:
                left = deadline - time.time()
                if left <= 0:
                    raise TimeoutError("no answer from funke mcp")
                self.cond.wait(left)
            raw = self.lines.pop(0)
        if raw is None:
            raise EOFError("funke mcp closed stdout")
        return json.loads(raw)

    def request(self, method, params=None, timeout=60):
        self.next_id += 1
        message = {"jsonrpc": "2.0", "id": self.next_id, "method": method}
        if params is not None:
            message["params"] = params
        self.send_raw(json.dumps(message))
        reply = self.receive(timeout)
        if reply.get("id") != self.next_id:
            raise AssertionError(f"reply id {reply.get('id')} for request {self.next_id}")
        return reply

    def notify(self, method, params=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        self.send_raw(json.dumps(message))

    def call(self, name, arguments=None, timeout=240):
        reply = self.request("tools/call", {"name": name, "arguments": arguments or {}}, timeout)
        if "error" in reply:
            raise AssertionError(f"{name}: protocol error {reply['error']}")
        return reply["result"]

    def close(self):
        try:
            self.proc.stdin.close()
            self.proc.wait(10)
        except Exception:
            self.proc.kill()
        self.stderr.close()


def text_of(result):
    return "\n".join(item["text"] for item in result["content"] if item["type"] == "text")


def images_of(result):
    return [item for item in result["content"] if item["type"] == "image"]


def png_size(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise AssertionError("not a PNG")
    return struct.unpack(">II", data[16:24])


def png_pixel(data, x, y):
    """RGBA of one pixel of an 8-bit RGBA PNG, without third-party modules."""
    width, height = png_size(data)
    position, idat = 8, b""
    while position < len(data):
        length, kind = struct.unpack(">I4s", data[position:position + 8])
        if kind == b"IDAT":
            idat += data[position + 8:position + 8 + length]
        position += 12 + length
    raw, stride, previous, rows = zlib.decompress(idat), width * 4, bytearray(width * 4), []
    for row in range(y + 1):
        line = raw[row * (stride + 1):(row + 1) * (stride + 1)]
        kind, current = line[0], bytearray(line[1:])
        for i in range(stride):
            left = current[i - 4] if i >= 4 else 0
            up, up_left = previous[i], previous[i - 4] if i >= 4 else 0
            if kind == 1:
                current[i] = (current[i] + left) & 255
            elif kind == 2:
                current[i] = (current[i] + up) & 255
            elif kind == 3:
                current[i] = (current[i] + (left + up) // 2) & 255
            elif kind == 4:
                p = left + up - up_left
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - up_left)
                current[i] = (current[i] + (left if pa <= pb and pa <= pc else up if pb <= pc else up_left)) & 255
        previous = current
    return tuple(previous[x * 4:x * 4 + 4])


def prefab_checks(client, check, prefab_path):
    """Instantiate, override, apply_prefab, revert and unpack McpCrate.prefab through the MCP tools."""
    def apply(operations, label):
        scene = client.call("list_scenes")["structuredContent"]["scenes"][0]
        result = client.call("apply_changes", {"batch": {
            "schemaVersion": 1, "requestId": f"mcp-smoke-prefab-{time.time_ns()}",
            "target": {"editorSessionId": scene["editorSessionId"], "context": "edit",
                       "sceneId": scene["sceneId"], "sceneInstanceId": scene["sceneInstanceId"]},
            "expectedRevision": scene["revision"], "expectedSchemaRevision": scene["schemaRevision"],
            "operations": operations}})
        check(label, not result["isError"], text_of(result)[:400])
        return scene, result.get("structuredContent", {})

    def prefab_of(scene, entity_id):
        inspected = client.call("inspect_entity", {"sceneId": scene["sceneId"], "entityId": entity_id})
        return inspected.get("structuredContent", {}).get("prefab")

    scene, created = apply([
        {"op": "prefab.instantiate", "localId": "crate", "prefab": "Assets/McpCrate.prefab", "name": "McpCrateA"},
        {"op": "property.set", "entity": {"localId": "crate"}, "component": "Transform2D", "property": "Position", "value": [3, 0]},
    ], "prefab.instantiate by path with an edit in the same batch")
    crate = (created.get("created") or {}).get("crate")
    if not crate:
        check("prefab.instantiate reports the new entity", False, json.dumps(created)[:300])
        return
    prefab = prefab_of(scene, crate) or {}
    check("inspect reports the prefab", prefab.get("guid") == PREFAB_GUID and prefab.get("path") == "Assets/McpCrate.prefab"
          and prefab.get("isInstanceRoot") is True, json.dumps(prefab))
    check("inspect lists the overrides", prefab.get("instanceHasOverrides") is True and len(prefab.get("overrides") or []) > 0, json.dumps(prefab))

    bad = client.call("apply_prefab", {"sceneId": scene["sceneId"], "entityId": "1"})
    check("apply_prefab rejects an unknown entity", bad["isError"], text_of(bad)[:300])
    applied = client.call("apply_prefab", {"sceneId": scene["sceneId"], "entityId": crate})
    check("apply_prefab writes the overrides", not applied["isError"] and applied["structuredContent"].get("changed") is True
          and applied["structuredContent"].get("prefab") == "Assets/McpCrate.prefab", text_of(applied)[:300])
    with open(prefab_path, encoding="utf-8") as file:
        saved = json.load(file)
    root = next((e for e in saved.get("Entities", []) if not e.get("parentUuid")), {})
    check("the .prefab has the applied position", abs(root.get("Transform2D", {}).get("posX", 0) - 3) < 1e-4, json.dumps(root)[:300])
    prefab = prefab_of(scene, crate) or {}
    check("no overrides after apply_prefab", not prefab.get("overrides") and prefab.get("instanceHasOverrides") is False, json.dumps(prefab))
    again = client.call("apply_prefab", {"sceneId": scene["sceneId"], "entityId": crate})
    check("apply_prefab without overrides changes nothing", not again["isError"] and again["structuredContent"].get("changed") is False, text_of(again)[:300])

    apply([{"op": "property.set", "entity": {"id": crate}, "component": "Transform2D", "property": "Position", "value": [5, 0]}],
          "override the instance again")
    prefab = prefab_of(scene, crate) or {}
    check("the new override is listed", len(prefab.get("overrides") or []) > 0, json.dumps(prefab))
    apply([{"op": "prefab.revert", "entity": {"id": crate}}], "prefab.revert of the whole instance")
    prefab = prefab_of(scene, crate) or {}
    check("no overrides after prefab.revert", not prefab.get("overrides"), json.dumps(prefab))

    entities = client.call("list_entities", {"sceneId": scene["sceneId"], "name": "Lid"})
    lid = next((e["id"] for e in entities.get("structuredContent", {}).get("entities", []) if (e.get("prefab") or {}).get("instanceRootId") == crate), None)
    check("list_entities reports the child's instance root", lid is not None, text_of(entities)[:400])
    apply([{"op": "prefab.unpack", "entity": {"id": lid or crate}}], "prefab.unpack from a child")
    check("the instance is unpacked", prefab_of(scene, crate) is None)
    apply([{"op": "history.undo"}], "undo the unpack")
    check("undo restores the instance", (prefab_of(scene, crate) or {}).get("guid") == PREFAB_GUID)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--funke", default=os.path.join(REPO, "bin", "Release-windows-x86_64", "Funke-CLI", "funke.exe"))
    parser.add_argument("--project", help="default: a 2D template project created in bin-int/_agent/McpSmokeProject")
    parser.add_argument("--out", default=os.path.join(REPO, "bin-int", "_agent", "mcp"))
    parser.add_argument("--keep-open", action="store_true")
    options = parser.parse_args()
    os.makedirs(options.out, exist_ok=True)
    if not options.project:
        # The template's scene has a camera, which screenshots need.
        options.project = os.path.join(REPO, "bin-int", "_agent", "McpSmokeProject")
        if not os.path.exists(os.path.join(options.project, "project.json")):
            subprocess.run([options.funke, "create", "McpSmokeProject", "--path", os.path.dirname(options.project),
                            "--no-git", "--no-register"], check=True)
        else:
            # After an engine rebuild the project's Funke-ScriptCore (and its build output) is stale and C# reloads
            # are refused; refresh and compile as Run.ps1 does.
            subprocess.run([options.funke, "package", "refresh", "--project", options.project], check=True, capture_output=True)
            csproj = next((f for f in os.listdir(options.project) if f.endswith(".csproj")), None)
            if csproj:
                subprocess.run(["dotnet", "build", os.path.join(options.project, csproj), "-c", "Release", "-nologo", "-v", "q"],
                               check=True, capture_output=True)

    # A two-entity prefab for the prefab tools, rewritten each run because apply_prefab changes it. The .meta goes
    # first so an open editor doesn't give the file a random GUID.
    prefab_path = os.path.join(options.project, "Assets", "McpCrate.prefab")
    write_file(prefab_path + ".meta", json.dumps({"AssetGUID": PREFAB_GUID, "uuid": PREFAB_GUID, "kind": "Prefab"}, indent=2))
    write_file(prefab_path, json.dumps({"version": 1, "type": "Prefab", "Entities": [
        {"uuid": "1001", "name": "McpCrate", "Transform2D": {"posX": 0.0, "posY": 0.0, "rotation": 0.0, "scaleX": 1.0, "scaleY": 1.0}},
        {"uuid": "1002", "name": "Lid", "parentUuid": "1001",
         "Transform2D": {"posX": 0.0, "posY": 0.5, "rotation": 0.0, "scaleX": 1.0, "scaleY": 1.0}},
    ]}, indent=2))

    failures = []

    def check(label, condition, detail=""):
        print(("ok    " if condition else "FAIL  ") + label + (f"  ({detail})" if detail and not condition else ""))
        if not condition:
            failures.append(label)

    client = Client(options.funke, options.project, os.path.join(options.out, "funke-mcp.stderr.log"))
    launched_pid = None
    try:
        # Protocol.
        init = client.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                             "clientInfo": {"name": "McpSmoke", "version": "1"}})["result"]
        check("initialize echoes a supported version", init["protocolVersion"] == "2025-06-18", init["protocolVersion"])
        check("initialize advertises tools", "tools" in init["capabilities"])
        check("initialize has instructions", len(init.get("instructions", "")) > 50)
        newest = client.request("initialize", {"protocolVersion": "1999-01-01"})["result"]["protocolVersion"]
        check("unknown version gets the newest", newest == "2025-11-25", newest)
        client.request("initialize", {"protocolVersion": "2025-06-18"})
        client.notify("notifications/initialized")
        check("ping", client.request("ping").get("result") == {})
        client.send_raw("{not json")
        check("parse error", client.receive(10).get("error", {}).get("code") == -32700)
        check("unknown method", client.request("resources/list").get("error", {}).get("code") == -32601)
        check("unknown tool", client.request("tools/call", {"name": "nope"}).get("error", {}).get("code") == -32602)
        client.send_raw(json.dumps([{"jsonrpc": "2.0", "id": "a", "method": "ping"}, {"jsonrpc": "2.0", "method": "notifications/x"}]))
        batch = client.receive(10)
        check("batch answers requests only", isinstance(batch, list) and len(batch) == 1 and batch[0]["id"] == "a")

        tools = client.request("tools/list")["result"]["tools"]
        names = {tool["name"] for tool in tools}
        check("tools/list has every tool", names == EXPECTED_TOOLS, f"missing {EXPECTED_TOOLS - names}, extra {names - EXPECTED_TOOLS}")
        check("schemas are objects", all(tool["inputSchema"].get("type") == "object" for tool in tools))
        bad = client.call("exec", {"comand": "help"})
        check("unknown argument is a tool error", bad["isError"] and "unknown argument" in text_of(bad))
        bad = client.call("tap", {"x": "left", "y": 0.5})
        check("wrong argument type is a tool error", bad["isError"] and "must be a number" in text_of(bad), text_of(bad))
        bad = client.call("tap", {"y": 0.5})
        check("missing argument is a tool error", bad["isError"] and "'x' is required" in text_of(bad), text_of(bad))
        bad = client.call("click", {"x": 0.5, "y": 0.5, "button": "side"})
        check("enum is checked", bad["isError"] and "one of" in text_of(bad), text_of(bad))

        # Editor.
        before = {e["pid"] for e in client.call("list_editors")["structuredContent"]["editors"]}
        opened = client.call("open_editor", {"project": options.project, "waitSeconds": 240}, timeout=300)
        check("open_editor", not opened["isError"], text_of(opened))
        pid = int(opened["structuredContent"]["pid"])
        if pid not in before:
            launched_pid = pid
        status = client.call("editor_status", {"pid": pid})
        check("editor_status", not status["isError"] and status["structuredContent"]["state"] == "edit", text_of(status)[:300])

        scenes = client.call("list_scenes")
        check("list_scenes", not scenes["isError"], text_of(scenes)[:300])
        scene = (scenes.get("structuredContent", {}).get("scenes") or [None])[0]
        if scene:
            entities = client.call("list_entities", {"sceneId": scene["sceneId"], "limit": 5})
            check("list_entities", not entities["isError"], text_of(entities)[:300])
            schema = client.call("component_schema", {"component": "Transform2D"})
            check("component_schema", not schema["isError"], text_of(schema)[:300])
            batch = {
                "schemaVersion": 1, "requestId": f"mcp-smoke-{time.time_ns()}",
                "target": {"editorSessionId": scene["editorSessionId"], "context": "edit",
                           "sceneId": scene["sceneId"], "sceneInstanceId": scene["sceneInstanceId"]},
                "expectedRevision": scene["revision"], "expectedSchemaRevision": scene["schemaRevision"],
                "dryRun": True,
                "operations": [{"op": "entity.create", "localId": "probe", "name": "McpProbe"}],
            }
            applied = client.call("apply_changes", {"batch": batch})
            check("apply_changes dry run", not applied["isError"], text_of(applied)[:300])
            # A real, undoable edit: an orange sprite in the middle of the screen.
            batch["requestId"] += "-real"
            batch["dryRun"] = False
            batch["operations"] += [
                {"op": "component.add", "entity": {"localId": "probe"}, "component": "Transform2D"},
                {"op": "property.set", "entity": {"localId": "probe"}, "component": "Transform2D", "property": "Position", "value": [0, 0]},
                {"op": "component.add", "entity": {"localId": "probe"}, "component": "SpriteRenderer"},
                {"op": "property.set", "entity": {"localId": "probe"}, "component": "SpriteRenderer", "property": "Color", "value": [1, 0.4, 0, 1]},
            ]
            applied = client.call("apply_changes", {"batch": batch})
            check("apply_changes creates a sprite", not applied["isError"], text_of(applied)[:300])
        else:
            check("list_scenes returns a scene", False, text_of(scenes)[:300])

        played = client.call("play", {"size": "540x960", "seconds": 1})
        check("play", not played["isError"], text_of(played)[:300])
        shot = client.call("screenshot")
        images = images_of(shot)
        check("screenshot returns an image", not shot["isError"] and len(images) == 1, text_of(shot)[:300])
        if images:
            data = base64.b64decode(images[0]["data"])
            with open(os.path.join(options.out, "screenshot.png"), "wb") as file:
                file.write(data)
            check("screenshot is the surface size", png_size(data) == (540, 960), str(png_size(data)))
            if scene:
                r, g, b, _ = png_pixel(data, 270, 480)
                check("screenshot shows the new sprite", r > 200 and 70 < g < 140 and b < 60, f"centre pixel {(r, g, b)}")
        small = client.call("screenshot", {"maxDimension": 320, "format": "jpeg"})
        check("screenshot scales and encodes jpeg", not small["isError"] and images_of(small)[0]["mimeType"] == "image/jpeg"
              and "shown at 180x320" in text_of(small), text_of(small))
        check("tap", not client.call("tap", {"x": 0.5, "y": 0.5})["isError"])
        check("tap in pixels", not client.call("tap", {"x": 270, "y": 480, "pixels": True})["isError"])
        check("click", not client.call("click", {"x": 0.25, "y": 0.25, "button": "right"})["isError"])
        check("drag", not client.call("drag", {"x1": 0.2, "y1": 0.8, "x2": 0.2, "y2": 0.2, "duration": 0.2})["isError"])
        check("key", not client.call("key", {"key": "Space"})["isError"])
        check("unknown key is a tool error", client.call("key", {"key": "NoSuchKey"})["isError"])
        scripted = client.call("run_input", {"script": {"steps": [{"at": "0.1s", "key": "Space"},
                                                                  {"at": "0.2s", "command": "help"},
                                                                  {"at": "0.3s", "screenshot": "mcp-input.png"}]}})
        check("run_input attaches its screenshot", not scripted["isError"] and len(images_of(scripted)) == 1, text_of(scripted)[:400])
        check("pause", not client.call("pause")["isError"])
        check("step", not client.call("step", {"frames": 3})["isError"])
        check("resume", not client.call("resume")["isError"])
        check("wait", not client.call("wait", {"seconds": 0.2})["isError"])
        executed = client.call("exec", {"command": "help"})
        check("exec", not executed["isError"] and len(text_of(executed)) > 20, text_of(executed)[:300])
        failed = client.call("exec", {"command": "no.such.command"})
        check("failed console command is a tool error", failed["isError"])
        logs = client.call("logs", {"tail": 20})
        check("logs", not logs["isError"] and "next:" in text_of(logs), text_of(logs)[-300:])
        check("stop", not client.call("stop")["isError"])
        check("select", not client.call("select", {"clear": True})["isError"])
        if scene:
            fresh = client.call("list_scenes")["structuredContent"]["scenes"][0]
            undo = client.call("apply_changes", {"batch": {
                "schemaVersion": 1, "requestId": f"mcp-smoke-undo-{time.time_ns()}",
                "target": {"editorSessionId": fresh["editorSessionId"], "context": "edit",
                           "sceneId": fresh["sceneId"], "sceneInstanceId": fresh["sceneInstanceId"]},
                "expectedRevision": fresh["revision"], "expectedSchemaRevision": fresh["schemaRevision"],
                "operations": [{"op": "history.undo"}]}})
            check("apply_changes undoes the sprite", not undo["isError"], text_of(undo)[:300])
            left = client.call("list_entities", {"sceneId": fresh["sceneId"], "name": "McpProbe"})
            check("the sprite is gone after undo", "McpProbe" not in text_of(left), text_of(left)[:300])
            prefab_checks(client, check, prefab_path)

        if launched_pid and not options.keep_open:
            # Another server instance did not open this editor, so it must not close it.
            other = Client(options.funke, options.project, os.path.join(options.out, "funke-mcp-2.stderr.log"))
            try:
                other.request("initialize", {"protocolVersion": "2025-06-18"})
                foreign = other.call("close_editor", {"pid": launched_pid})
                check("close_editor refuses editors it did not open", foreign["isError"] and "not opened by this MCP server" in text_of(foreign), text_of(foreign))
            finally:
                other.close()
            if scene:
                fresh = client.call("list_scenes")["structuredContent"]["scenes"][0]
                client.call("apply_changes", {"batch": {
                    "schemaVersion": 1, "requestId": f"mcp-smoke-dirty-{time.time_ns()}",
                    "target": {"editorSessionId": fresh["editorSessionId"], "context": "edit",
                               "sceneId": fresh["sceneId"], "sceneInstanceId": fresh["sceneInstanceId"]},
                    "expectedRevision": fresh["revision"], "expectedSchemaRevision": fresh["schemaRevision"],
                    "operations": [{"op": "entity.create", "localId": "u", "name": "Unsaved"}]}})
                refused = client.call("close_editor")
                check("close_editor refuses unsaved work", refused["isError"] and "unsaved work" in text_of(refused), text_of(refused))
            client.call("play", {"seconds": 0.2})
            closed = client.call("close_editor", {"discard": True})
            check("close_editor stops Play mode and closes", not closed["isError"] and closed["structuredContent"].get("closed") is True, text_of(closed))
            check("the editor process has ended", not any(e["pid"] == launched_pid for e in client.call("list_editors")["structuredContent"]["editors"]))
            launched_pid = None
    except Exception as error:  # noqa: BLE001 - report any failure as a failed check
        check("no exception", False, repr(error))
    finally:
        client.close()
        if launched_pid and not options.keep_open:
            # Only when close_editor did not get to run or failed.
            subprocess.run(["taskkill", "/PID", str(launched_pid), "/F"], capture_output=True)
            print(f"killed the editor this script opened (pid {launched_pid})")

    print(f"\n{len(failures)} failed" if failures else "\nall checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
