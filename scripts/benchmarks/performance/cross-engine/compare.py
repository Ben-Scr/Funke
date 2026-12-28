"""Capture validation and summary shared by the two runners."""
import csv
import hashlib
import itertools
import json
import math
import statistics
from pathlib import Path

import numpy as np
from PIL import Image

from scenes import W, H, layout


def sha(path):
    with open(path, "rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def city_mask(data):
    mask = np.zeros((H, W), dtype=bool)
    for x,y,z,w,h,d,_ in data["boxes"]:
        # A 45-degree downward view projects both height and depth onto screen Y.
        center = H/2 - (y-z)*72/math.sqrt(2)
        half = (h+d)*36/math.sqrt(2)
        left, right = [round(W/2 + (x+sign*w/2)*72) for sign in (-1,1)]
        mask[round(center-half):round(center+half),left:right] = True
    return mask


def validate_traffic(first, final, case):
    with Image.open(first) as a, Image.open(final) as b:
        changed = np.max(np.abs(np.asarray(a.convert("RGB"), dtype=int) -
                                np.asarray(b.convert("RGB"), dtype=int)), axis=2) > 10
    data = layout(case)
    lanes = np.zeros_like(changed)
    visible = 0
    for i in data["traffic"][::2]:
        x,y,z,*_ = data["boxes"][i]
        cx,cy = round(W/2 + x*72),round(H/2 - (y-z)*72/math.sqrt(2))
        area = np.s_[cy-10:cy+18,cx-4:cx+5]
        lanes[area] = True
        visible += int(changed[area].sum() >= 5)
    if visible < 240 or changed[~lanes].sum() > 100:
        raise ValueError(f"{final}: unexpected motion, {visible} vehicles visible")


def validate_image(path, case, frame=None):
    """Match the whole image against the analytical mask, independently of the other engine."""
    data = layout(case)
    with Image.open(path) as image:
        if image.size != (W, H):
            raise ValueError(f"{path}: unexpected resolution {image.size}")
        light = np.asarray(image.convert("L"))
    actual = light > 127
    if "boxes" in data:
        if np.count_nonzero(city_mask(data) != (light > 12)) > 100 or np.unique(light).size < 10:
            raise ValueError(f"{path}: expected full district silhouette and material palette")
        return 0
    mask = np.zeros((H, W), dtype=bool)
    half = data["side"] // 2
    if case.startswith("animation") and frame != 1:
        half //= 2
    for x, y in data["xy"]:
        mask[y-half:y+half, x-half:x+half] = True
    if "lights" in data:
        if np.count_nonzero(light[~mask] > 12) > 100:
            raise ValueError(f"{path}: light outside geometry")
        for x,y,_ in data["lights"]:
            cx,cy = round(W/2+x*72),round(H/2-y*72)
            center = light[cy-30:cy+30,cx-30:cx+30].mean()
            edge = light[cy-30:cy+30,cx+130:cx+160].mean()
            if center < 100 or center < edge + 25:
                raise ValueError(f"{path}: missing light or attenuation near {cx},{cy}")
        return 0
    if "walls" in data and frame != 1:
        for start in range(0, 712, 178):
            shelf = actual[start:start+178]
            fraction = shelf.sum() / mask[start:start+178].sum()
            if not .95 <= fraction <= 1.02 or not shelf[163:167].any() or shelf[:40].any():
                raise ValueError(f"{path}: missing bodies or failed contact on shelf {start}")
        return 0
    shift = 0
    if case.startswith("scripts"):
        shift = int(np.argmax(actual.any(axis=0))) - int(np.argmax(mask.any(axis=0)))
        if abs(shift - (0 if frame == 1 else 5)) > 1:
            raise ValueError(f"{path}: script movement was {shift}px")
        mask = np.roll(mask,shift,axis=1)
    if case.startswith("fall-"):
        shift = int(np.argmax(actual.any(axis=1))) - int(np.argmax(mask.any(axis=1)))
        expected = 0.5 * 10.8 * (frame / 50) ** 2
        if abs(shift - expected) > 4:
            raise ValueError(f"{path}: expected drop {expected:.1f}px, measured {shift}px")
        mask = np.roll(mask, shift, axis=0)
    errors = int(np.count_nonzero(mask != actual))
    if errors:
        raise ValueError(f"{path}: {errors} unexpected pixels after {shift}px vertical offset")
    return shift


def pairs(cases, repeats, players=("funke","godot")):
    orders = list(itertools.permutations(players))
    for i in range(repeats):
        for j, case in enumerate(cases):
            for engine in orders[(i+j) % len(orders)]:
                yield i, case, engine


def record(output, results, repeat, case, engine, samples, path, shift, **extra):
    if not samples or not all(math.isfinite(x) and x > 0 for x in samples):
        raise ValueError("Missing or invalid frame intervals")
    ordered = sorted(samples)
    row = dict(run=repeat, case=case, engine=engine, frames=len(samples),
               mean=statistics.fmean(samples), p50=statistics.median(samples),
               p95=ordered[math.ceil(.95*len(samples))-1],
               p99=ordered[math.ceil(.99*len(samples))-1], worst=max(samples),
               over_60hz=sum(x > 1000/60 for x in samples), shift_px=shift,
               image_sha256=sha(path), **extra)
    results.append(row)
    with (output / "intervals.csv").open("a", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        if f.tell() == 0:
            writer.writerow(["run","case","engine","frame","interval_ms"])
        writer.writerows((repeat, case, engine, i, round(x, 6)) for i, x in enumerate(samples))
    with (output / "runs.csv").open("a", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=row, lineterminator="\n")
        if f.tell() == 0:
            writer.writeheader()
        writer.writerow(row)
    print(repeat, case, engine, round(row["p50"], 3), round(row["p99"], 3), flush=True)


def summarize(output, results, cases, repeats, players=("funke","godot")):
    summary = {}
    for case in cases:
        summary[case] = {}
        for engine in players:
            rows = [r for r in results if r["case"] == case and r["engine"] == engine]
            if sorted(r["run"] for r in rows) != list(range(repeats)):
                raise ValueError(f"Incomplete capture for {case} {engine}")
            metrics = {k: round(statistics.median(r[k] for r in rows), 5)
                       for k in ("mean", "p50", "p95", "p99", "worst", "over_60hz", "peak_mib", "first_image_ms")
                       if k in rows[0] and all(r[k] is not None for r in rows)}
            metrics["p50_mad"] = round(statistics.median(abs(r["p50"]-metrics["p50"]) for r in rows), 5)
            metrics["mean_range"] = [round(fn(r["mean"] for r in rows), 5) for fn in (min, max)]
            summary[case][engine] = metrics
    (output / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary, indent=2))
