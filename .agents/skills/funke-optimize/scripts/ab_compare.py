#!/usr/bin/env python3
"""Compare runs of an old and a new build and print a before/after table in Markdown.

    ab_compare.py --base old1.csv old2.csv old3.csv --new new1.csv new2.csv new3.csv
    ab_compare.py --base-values 217,221,214 --new-values 84,86,83 --label "Level start" --unit ms

CSV files are FUNKE_FRAME_TRACE captures. Each run counts once: a row compares the median of the runs'
own values, so one long run cannot outvote the others. Lower is better for every row.
"""
from __future__ import annotations

import argparse
import csv
import statistics
import sys
from pathlib import Path

WAITS = ("GPU.SurfaceAcquire", "VSync")  # time spent waiting for the display or a busy GPU
MIN_RUNS = 3


def percentile(values: list[float], share: float) -> float:
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, round(share * (len(ordered) - 1)))]


def read_trace(path: str, warmup: int) -> dict[str, float]:
    with open(path, newline="", encoding="utf-8-sig") as file:
        rows = list(csv.DictReader(file))
    if not rows or "interval_ms" not in rows[0]:
        raise ValueError(f"{path}: not a frame trace (no interval_ms column)")
    rows = rows[warmup:-1]  # the last frame has no next frame, so its interval is empty
    if len(rows) < 30:
        raise ValueError(f"{path}: only {len(rows)} frames left after {warmup} warmup frames")

    def column(name: str) -> list[float]:
        return [float(row[name] or 0) for row in rows]

    interval = column("interval_ms")
    result = {
        "Frame time, median (ms)": statistics.median(interval),
        "Frame time, slowest 5 % (ms)": percentile(interval, 0.95),
        "Frame time, slowest 1 % (ms)": percentile(interval, 0.99),
        "CPU work, median (ms)": statistics.median(column("work_ms")),
    }
    for name in rows[0]:
        if name.endswith(".sum"):
            result[name[:-4]] = statistics.median(column(name))
    return result


def verdict(base: list[float], new: list[float], min_gain: float) -> str:
    before, after = statistics.median(base), statistics.median(new)
    if min(len(base), len(new)) < MIN_RUNS:
        return "too few runs"
    if before == after:
        return "same"
    if before and abs(after - before) / before * 100 < min_gain:
        return "too small"
    if min(base) <= max(new) and min(new) <= max(base):
        return "within noise"
    return "faster" if after < before else "slower"


def number(value: float) -> str:
    return f"{value:,.0f}" if abs(value) >= 1000 else f"{value:.4g}"


def row(label: str, base: list[float], new: list[float], min_gain: float) -> str:
    before, after = statistics.median(base), statistics.median(new)
    change = f"{(after - before) / before * 100:+.1f} %" if before else "n/a"
    spread = f"{number(min(base))}–{number(max(base))} / {number(min(new))}–{number(max(new))}"
    return f"| {label} | {number(before)} | {number(after)} | {change} | {spread} | {verdict(base, new, min_gain)} |"


def wait_warning(side: str, runs: list[dict[str, float]]) -> str | None:
    frame = statistics.median(run["Frame time, median (ms)"] for run in runs)
    wait = statistics.median(sum(run.get(name, 0.0) for name in WAITS) for run in runs)
    if wait < frame / 2:
        return None
    return (f"warning: {side} waits {wait:.2f} of {frame:.2f} ms for the display or the GPU. "
            "Lift the frame cap and measure again; if it is lifted, the GPU is the limit.")


def values(text: str) -> list[float]:
    return [float(part) for part in text.split(",") if part.strip()]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", nargs="+", default=[], help="frame traces of the old build")
    parser.add_argument("--new", nargs="+", default=[], help="frame traces of the new build")
    parser.add_argument("--base-values", type=values, help="old results, comma separated")
    parser.add_argument("--new-values", type=values, help="new results, comma separated")
    parser.add_argument("--label", default="Result", help="row name for --base-values/--new-values")
    parser.add_argument("--unit", default="", help="unit for --base-values/--new-values")
    parser.add_argument("--warmup", type=int, default=120, help="frames to drop at the start of a trace (default 120)")
    parser.add_argument("--min-gain", type=float, default=5.0, help="smallest change in percent that counts (default 5)")
    parser.add_argument("--top", type=int, default=8, help="scopes and passes with the largest change to list (default 8)")
    args = parser.parse_args()
    if bool(args.base) != bool(args.new) or bool(args.base_values) != bool(args.new_values):
        parser.error("both sides are needed")
    if not args.base and not args.base_values:
        parser.error("give --base/--new or --base-values/--new-values")

    if len(set(args.base)) != len(args.base) or len(set(args.new)) != len(args.new):
        parser.error("the same file is listed twice on one side; every run needs its own trace")

    lines, notes = [], []
    if args.base_values:
        label = f"{args.label} ({args.unit})" if args.unit else args.label
        lines.append(row(label, args.base_values, args.new_values, args.min_gain))
    if args.base:
        try:
            base = [read_trace(path, args.warmup) for path in args.base]
            new = [read_trace(path, args.warmup) for path in args.new]
        except (OSError, ValueError) as error:
            print(f"error: {error}", file=sys.stderr)
            return 2
        notes += filter(None, (wait_warning("old build", base), wait_warning("new build", new)))
        shared = [name for name in base[0] if all(name in run for run in base + new)]

        def side(runs: list[dict[str, float]], name: str) -> list[float]:
            return [run[name] for run in runs]

        def change(name: str) -> float:
            before, after = statistics.median(side(base, name)), statistics.median(side(new, name))
            return abs(after - before) / max(before, after) if max(before, after) else 0.0

        summary, details = shared[:4], shared[4:]
        lines += [row(name, side(base, name), side(new, name), args.min_gain) for name in summary]
        # A scope that moved by less than 1 % of the frame does not explain the result; counters are far above that.
        floor = 0.01 * statistics.median(side(base, "Frame time, median (ms)"))

        def moved(name: str) -> bool:
            difference = abs(statistics.median(side(base, name)) - statistics.median(side(new, name)))
            return difference >= floor and change(name) * 100 >= args.min_gain

        details = sorted(filter(moved, details), key=change, reverse=True)
        gone = [name for name in details if statistics.median(side(new, name)) == 0]
        if gone:
            notes.append(f"warning: no longer runs at all: {', '.join(gone)}. Check that the picture and the behaviour did not change.")
        lines += [row(f"`{name}`", side(base, name), side(new, name), args.min_gain) for name in details[: args.top]]
        missing = sorted({name for run in base + new for name in run} - set(shared))
        if missing:
            notes.append(f"note: not in every run, left out: {', '.join(missing[:10])}{' …' if len(missing) > 10 else ''}")

    print("| Measured | Before | After | Change | Runs before / after (min–max) | Verdict |")
    print("|---|---:|---:|---:|---|---|")
    print("\n".join(lines))
    for note in notes:
        print(note)
    return 0


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except AttributeError:
        pass
    sys.exit(main())
