"""Check a recorded matrix using only Python's standard library."""
import argparse
import csv
import hashlib
import itertools
import json
import math
from pathlib import Path
import statistics

from scenes import CASES
from workloads import EXTENDED, MANAGED


def check(condition, message):
    if not condition:
        raise ValueError(message)


def verify(root):
    meta = json.loads((root / "metadata.json").read_text())
    summary = json.loads((root / "summary.json").read_text())
    frames, repeats = meta["frames"], meta["repeats"]
    check(frames > 0 and repeats > 0 and summary and set(summary) <= set(CASES+EXTENDED+MANAGED), "Invalid matrix")
    players = meta.get("players", ["funke","godot"])
    check(players in (["funke","godot"], ["baseline","funke","godot"]), "Unexpected players")
    expected = {(str(i), case, player): [] for case in summary
                for player in players for i in range(repeats)}
    with (root / "intervals.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            key = row["run"], row["case"], row["engine"]
            samples = expected[key]
            value = float(row["interval_ms"])
            check(int(row["frame"]) == len(samples) and math.isfinite(value) and value > 0,
                  f"Invalid frame in {key}")
            samples.append(value)
    metrics = {}
    orders = {}
    with (root / "runs.csv").open(newline="") as stream:
        for row in csv.DictReader(stream):
            key = row["run"], row["case"], row["engine"]
            orders.setdefault(key[:2], []).append(key[2])
            samples = sorted(expected.pop(key))
            check(len(samples) == frames == int(row["frames"]), f"Frame count mismatch in {key}")
            calculated = dict(mean=statistics.fmean(samples), p50=statistics.median(samples),
                              p95=samples[math.ceil(.95*frames)-1], p99=samples[math.ceil(.99*frames)-1],
                              worst=samples[-1], over_60hz=sum(x > 1000/60 for x in samples))
            for field, value in calculated.items():
                check(abs(value - float(row[field])) < .000001, f"Incorrect {field} in {key}")
            metrics.setdefault(key[1:], []).append(calculated)
            local = root / "-".join(key)
            if local.is_dir():
                name = (f"at-{meta['warmup']+frames+5}f.png" if "driver" in meta and key[2] != "godot"
                        else "frame.png")
                digest = hashlib.sha256((local / name).read_bytes()).hexdigest()
                check(row["image_sha256"] == digest, f"Screenshot changed in {key}")
    check(not expected, "Missing runs")
    if "baseline" in players:
        for case in summary:
            sequence = [tuple(orders[str(i),case]) for i in range(repeats)]
            check(repeats % 6 == 0 and all(sequence.count(p) == repeats // 6 for p in itertools.permutations(players)),
                  f"Unbalanced launch order for {case}")
    for (case, engine), runs in metrics.items():
        reported = summary[case][engine]
        for field in runs[0]:
            value = statistics.median(r[field] for r in runs)
            check(abs(value - reported[field]) < .000006, f"Incorrect {field} for {case} {engine}")
        for fn, bound in zip((min, max), reported["mean_range"], strict=True):
            check(abs(fn(r["mean"] for r in runs) - bound) < .000006, f"Range mismatch in {case}")
    count = len(metrics) * repeats
    print(f"{root} passed with {count} runs and {frames*count} intervals")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folders", type=Path, nargs="+")
    for folder in parser.parse_args().folders:
        verify(folder)
