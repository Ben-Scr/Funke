"""Export Funke scope means and check deterministic images for three-player desktop runs."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import statistics

from verify import check, verify


SCOPES = ("Scripts.Snapshot", "Scripts", "GPU.SurfaceAcquire", "GPU.FrameSubmit",
          "GPU.SurfacePresent", "Renderer2D.Collect", "Renderer2D.Upload", "Renderer2D.Begin",
          "Renderer2D.Submit")


def export(root):
    verify(root)
    meta = json.loads((root / "metadata.json").read_text())
    check("baseline" in meta.get("players", []) and "driver" in meta, "Expected a three-player desktop run")
    start = meta["warmup"]
    end = start + meta["frames"]
    shots = ("at-1f.png", f"at-{end+5}f.png")
    records, captures = [], {}
    with (root / "runs.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            if row["engine"] == "godot":
                continue
            folder = root / "-".join(row[k] for k in ("run", "case", "engine"))
            with (folder / "trace.csv").open(newline="") as source:
                frames = list(csv.DictReader(source))[start:end]
            check(len(frames) == meta["frames"], f"Incomplete trace in {folder}")
            record = {k: row[k] for k in ("case", "run", "engine")}
            for scope in SCOPES:
                record[scope] = statistics.fmean(float(f[scope + ".sum"]) for f in frames)
            for column, scope in (("scripts_ms", "Scripts"), ("acquire_ms", "GPU.SurfaceAcquire")):
                check(abs(record[scope] - float(row[column])) < .000001, f"Incorrect {column} in {folder}")
            for name in shots:
                digest = hashlib.sha256((folder / name).read_bytes()).hexdigest()
                record[name] = digest
                check(captures.setdefault((row["case"], name), digest) == digest,
                      f"Reference image changed at {folder / name}")
            records.append(record)
    with (root / "scopes.csv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=records[0], lineterminator="\n")
        writer.writeheader()
        writer.writerows(records)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+")
    for folder in parser.parse_args().folders:
        export(folder)
