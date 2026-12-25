"""Writes Tests/Input/<name>.json from short lines: "<seconds> cmd <command>", "<seconds> shot <name>", "<seconds> key <Key>", "<seconds> quit".
The line "skip" clicks through what Nell says at the beginning, from second 5.0 to 5.85."""
import json, pathlib, sys
def make(name, text):
    steps = []; last = 0.
    for line in filter(None, (l.strip() for l in text.splitlines())):
        if line == "skip": steps += [{"at": round(5 + i * .05, 2), "command": "talk next"} for i in range(18)]; last = 5.85; continue
        at, kind, *rest = line.split(" "); s = {"at": float(at)}
        if kind == "cmd": s["command"] = " ".join(rest)
        elif kind == "shot": s["screenshot"] = rest[0] if rest else "t" + at.replace(".", "_")
        elif kind == "key": s["key"] = rest[0]
        else: s.update(json.loads(" ".join([kind, *rest])))
        steps.append(s); last = s["at"]
    if not any("quit" in s for s in steps): steps.append({"at": last + .4, "quit": True})
    pathlib.Path(__file__).with_name("Input").joinpath(name + ".json").write_bytes(json.dumps({**({} if __import__("os").environ.get("STEP") == "" else {"fixedStep": 60}), "steps": steps}, indent=1).encode())
if __name__ == "__main__": make(sys.argv[1], sys.stdin.read())
