"""Summarize FUNKE_HEAP_TRACE captures and correlate them with FUNKE_FRAME_TRACE rows (PERF-15).

Usage: HeapTraceReport.py <capture root>   (one sub-directory per scenario with heap/, frames.csv, checks.json)
Writes <root>/report.json and <root>/report.md. Native heap numbers count HeapAlloc/HeapReAlloc calls and
requested bytes; managed/GC numbers come from the fixture's own checks.json and are reported separately.
"""

import csv
import json
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path

# Frames inside these modules or symbols are the allocator, not the caller.
ALLOCATOR_MODULES = {"ntdll.dll", "kernelbase.dll", "kernel32.dll", "ucrtbase.dll", "vcruntime140.dll",
                     "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll"}
ALLOCATOR_SYMBOLS = re.compile(r"^(operator new|operator delete|malloc|calloc|realloc|_malloc_base|_calloc_base|"
                               r"_realloc_base|_aligned_|std::|fmt::v\d+::|fmt::detail|`|__std_|_Allocate|tlsf_)")
# The measurement itself: writing the frame trace, the heap trace and fixture screenshots.
# GpuTimer only runs because FUNKE_FRAME_TRACE enables GPU pass timestamps.
INSTRUMENTATION = re.compile(r"FrameTrace::|HeapTrace::|ScreenCapture::|RunAutomation::RunStep|GpuTimer::")
INSTRUMENTATION_LABEL = "Instrumentation (frame/heap trace, GPU pass timers, screenshots)"
# Steady windows used in the November report (rows of frames.csv).
STEADY_ROWS = [(30, 139), (170, 234), (365, 439)]
TIME_SCOPES = ["Scripts", "Rendering", "UpdateScenes", "ManagedSceneSystem", "Renderer2D.Collect", "Renderer2D.Submit",
               "Renderer2D.Upload", "Text.GeometryAndSubmit", "UI.CollectAndDraw", "UILayout", "Scene.Activate",
               "Scene.Teardown", "Assets.Request", "Assets.Publish", "Assets.Pump", "Scripts.Snapshot", "SwapBuffers",
               "Renderer3D.RenderScene"]


def parse_frame(text):
    module, _, rest = text.partition("!")
    symbol = rest.split(" (", 1)[0]
    return module, symbol


def area_of(stack):
    """Caller (first non-allocator frame), engine owner (first Funke:: frame) and a coarse subsystem label."""
    caller = engine = None
    for entry in stack:
        module, symbol = parse_frame(entry)
        if caller is None and module.lower() not in ALLOCATOR_MODULES and not ALLOCATOR_SYMBOLS.match(symbol):
            caller = entry
        if engine is None and symbol.startswith("Funke::"):
            engine = entry
        if caller and engine:
            break
    modules = [parse_frame(e)[0].lower() for e in stack]
    symbols = " ".join(parse_frame(e)[1] for e in stack)
    if any(INSTRUMENTATION.search(parse_frame(e)[1]) for e in stack):
        label = INSTRUMENTATION_LABEL
    elif engine:
        parts = [p for p in re.split(r"::", parse_frame(engine)[1].split("(")[0]) if p and p != "Funke" and "anonymous" not in p]
        owner = parts[-2] if len(parts) >= 2 and parts[-2][:1].isupper() else (parts[-1] if parts else "?")
        label = "Funke::" + owner
    elif any(m.startswith("coreclr") or m.startswith("clrjit") for m in modules):
        label = "CoreCLR runtime (native)"
    elif "dawn" in symbols or "tint::" in symbols:
        label = "Dawn/Tint"
    elif any(m.startswith(("d3d12", "amdxc", "atidx", "dxgi", "d3d11", "dxcore", "nvwgf", "igd")) for m in modules):
        label = "D3D12/driver"
    elif any(m.startswith("sdl3") for m in modules):
        label = "SDL"
    else:
        label = (parse_frame(caller)[0] if caller else "?")
    return caller or (stack[0] if stack else "?"), engine, label


def read_csv(path):
    with path.open(newline="") as file:
        return list(csv.DictReader(file))


def short(entry, width=150):
    if entry is None:
        return "-"
    module, symbol = parse_frame(entry)
    location = entry.split(" (", 1)[1].rstrip(")") if " (" in entry else ""
    if location:
        location = re.sub(r"^.*[\\/](Funke-[^\\/]+|vendor|Tests)[\\/]", r"\1/", location.replace("\\", "/"))
    text = f"{symbol} [{module}]" + (f" {location}" if location else "")
    return text if len(text) <= width else text[: width - 3] + "..."


def analyse(directory):
    heap = directory / "heap"
    summary = json.loads((heap / "heap-summary.json").read_text())
    sites = {s["site"]: s for s in json.loads((heap / "heap-sites.json").read_text())}
    for site in sites.values():
        site["caller"], site["engine"], site["area"] = area_of(site["stack"])
    heap_frames = {int(r["frame"]): r for r in read_csv(heap / "heap-frames.csv")}
    site_frames = read_csv(heap / "heap-site-frames.csv")
    trace = read_csv(directory / "frames.csv") if (directory / "frames.csv").exists() else []
    trace_by_frame = {int(r["frame"]): r for r in trace}
    first_traced = int(trace[0]["frame"]) if trace else None
    last_traced = int(trace[-1]["frame"]) if trace else None

    def bucket(frame):
        if first_traced is None:
            return "untraced"
        if frame < first_traced:
            return "startup"
        if frame > last_traced:
            return "tail+shutdown"
        return "traced"

    buckets = defaultdict(lambda: {"allocations": 0, "bytes": 0})
    for frame, row in heap_frames.items():
        b = buckets[bucket(frame)]
        b["allocations"] += int(row["allocations"])
        b["bytes"] += int(row["bytes"])

    by_site_traced = defaultdict(lambda: [0, 0])
    by_site_startup = defaultdict(lambda: [0, 0])
    by_frame_site = defaultdict(list)
    by_area_traced = defaultdict(lambda: [0, 0])
    instrumentation = defaultdict(lambda: [0, 0])
    for row in site_frames:
        site, frame, count, size = int(row["site"]), int(row["frame"]), int(row["allocations"]), int(row["bytes"])
        where = bucket(frame)
        if where == "traced" and sites[site]["area"] == INSTRUMENTATION_LABEL:
            instrumentation[frame][0] += count
            instrumentation[frame][1] += size
            by_area_traced[INSTRUMENTATION_LABEL][0] += count
            by_area_traced[INSTRUMENTATION_LABEL][1] += size
        elif where == "traced":
            by_site_traced[site][0] += count
            by_site_traced[site][1] += size
            by_area_traced[sites[site]["area"]][0] += count
            by_area_traced[sites[site]["area"]][1] += size
            by_frame_site[frame].append((size, count, site))
        elif where == "startup":
            by_site_startup[site][0] += count
            by_site_startup[site][1] += size

    def site_row(site, count, size):
        s = sites[site]
        return {"site": site, "allocations": count, "bytes": size, "area": s["area"], "caller": short(s["caller"]),
                "engine": short(s["engine"]), "framesSeen": s["framesSeen"], "maxFrameAllocations": s["maxFrameAllocations"]}

    def top(table, key, n=10):
        return [site_row(site, *v) for site, v in sorted(table.items(), key=lambda kv: -kv[1][key])[:n]]

    windows = []
    for first_row, last_row in STEADY_ROWS:
        if len(trace) <= last_row:
            continue
        frames = [int(trace[i]["frame"]) for i in range(first_row, last_row + 1)]
        counts = [int(heap_frames.get(f, {}).get("allocations", 0)) for f in frames]
        sizes = [int(heap_frames.get(f, {}).get("bytes", 0)) for f in frames]
        main = [int(heap_frames.get(f, {}).get("main_allocations", 0)) for f in frames]
        windows.append({"rows": [first_row, last_row], "frames": [frames[0], frames[-1]],
                        "allocationsMedian": statistics.median(counts), "allocationsMax": max(counts),
                        "bytesMedian": statistics.median(sizes), "bytesMax": max(sizes),
                        "mainAllocationsMedian": statistics.median(main),
                        "intervalMsMedian": statistics.median(float(trace[i]["interval_ms"] or 0) for i in range(first_row, last_row + 1))})

    def scopes(frame):
        row = trace_by_frame.get(frame)
        if not row:
            return {}
        values = {name: float(row.get(name + ".sum") or 0) for name in TIME_SCOPES if row.get(name + ".sum")}
        return dict(sorted(((k, round(v, 3)) for k, v in values.items() if v > 0), key=lambda kv: -kv[1])[:4])

    def net(frame, column):
        index = 0 if column == "allocations" else 1
        return int(heap_frames[frame][column]) - instrumentation[frame][index]

    steady = set()
    for first_row, last_row in STEADY_ROWS:
        if len(trace) > last_row:
            steady.update(int(trace[i]["frame"]) for i in range(first_row, last_row + 1))
    per_steady = defaultdict(lambda: [0, 0])
    for frame in steady:
        for size, count, site in by_frame_site.get(frame, []):
            per_steady[site][0] += count
            per_steady[site][1] += size
    steady_sites = [dict(site_row(site, *v), allocationsPerFrame=round(v[0] / len(steady), 2), bytesPerFrame=round(v[1] / len(steady)))
                    for site, v in sorted(per_steady.items(), key=lambda kv: -kv[1][0])[:10]] if steady else []

    traced_frames = [f for f in heap_frames if bucket(f) == "traced"]
    peaks = []
    for frame in sorted(traced_frames, key=lambda f: -net(f, "bytes"))[:5]:
        row = trace_by_frame.get(frame, {})
        tops = sorted(by_frame_site[frame], reverse=True)[:3]
        peaks.append({"frame": frame, "row": trace.index(row) if row in trace else None,
                      "allocations": net(frame, "allocations"), "bytes": net(frame, "bytes"),
                      "instrumentationBytes": instrumentation[frame][1],
                      "intervalMs": row.get("interval_ms"), "workMs": row.get("work_ms"), "scopes": scopes(frame),
                      "topSites": [site_row(site, count, size) for size, count, site in tops]})
    count_peak = max(traced_frames, key=lambda f: net(f, "allocations"), default=None)

    managed = None
    checks_path = directory / "checks.json"
    if checks_path.exists():
        checks = json.loads(checks_path.read_text())
        if "checkpoints" in checks:
            managed = [{k: c.get(k) for k in ("frame", "phase", "managedBytes", "gcPauseMs")} for c in checks["checkpoints"]]
        else:
            managed = {"results": [{k: r.get(k) for k in ("cycle", "stage", "frame", "managedBytes", "gcPauseMs", "gen0", "gen1", "gen2")}
                                   for r in checks.get("results", [])],
                       "final": {k: checks.get(k) for k in ("managedBytes", "gcPauseMs", "gen0", "gen1", "gen2")}}
    phases = [line.split("REMAINING_", 1)[1].strip() for line in
              (directory / "process.log").read_text(errors="replace").splitlines() if "REMAINING_" in line] \
        if (directory / "process.log").exists() else []

    return {
        "scenario": directory.name, "summary": summary, "buckets": dict(buckets),
        "trace": {"firstFrame": first_traced, "lastFrame": last_traced, "rows": len(trace)},
        "steadyWindows": windows,
        "areasTraced": [{"area": a, "allocations": v[0], "bytes": v[1]} for a, v in sorted(by_area_traced.items(), key=lambda kv: -kv[1][0])[:12]],
        "topSitesTracedByCount": top(by_site_traced, 0), "topSitesTracedByBytes": top(by_site_traced, 1),
        "topSitesStartupByBytes": top(by_site_startup, 1, 5),
        "steadySitesPerFrame": steady_sites,
        "peakFramesByBytes": peaks,
        "peakFrameByCount": None if count_peak is None else {
            "frame": count_peak, "allocations": net(count_peak, "allocations"),
            "bytes": net(count_peak, "bytes"), "scopes": scopes(count_peak),
            "topSites": [site_row(site, count, size) for size, count, site in sorted(by_frame_site[count_peak], key=lambda t: -t[1])[:3]]},
        "instrumentationFrames": {f: v for f, v in instrumentation.items() if v[0]},
        "managed": managed, "fixtureLog": phases,
    }


def markdown(results):
    lines = ["# Native heap profiles (FUNKE_HEAP_TRACE)", "",
             "Counts are HeapAlloc/HeapReAlloc calls and requested bytes (not live memory, not GPU/VirtualAlloc/GC heap).",
             "Peaks and top sites exclude the measurement's own allocations (frame-trace export and its GPU pass timers, heap trace, screenshots); they are listed as an area.", ""]
    for r in results:
        s = r["summary"]
        lines += [f"## {r['scenario']}", "",
                  f"Total {s['allocations']:,} allocations / {s['bytes']:,} bytes in {s['sites']:,} stacks "
                  f"(dropped {s['droppedSiteAllocations']} / {s['droppedSiteFrames']}); traced frames {r['trace']['firstFrame']}..{r['trace']['lastFrame']}.", ""]
        for name, b in r["buckets"].items():
            lines.append(f"- {name}: {b['allocations']:,} allocations / {b['bytes']:,} bytes")
        lines += ["", "| Steady rows | Frames | Allocs/frame median (max) | Bytes/frame median (max) | Main-thread allocs median | Interval ms median |", "|---|---|---|---|---|---|"]
        for w in r["steadyWindows"]:
            lines.append(f"| {w['rows'][0]}-{w['rows'][1]} | {w['frames'][0]}-{w['frames'][1]} | {w['allocationsMedian']:g} ({w['allocationsMax']}) | "
                         f"{w['bytesMedian']:,.0f} ({w['bytesMax']:,}) | {w['mainAllocationsMedian']:g} | {w['intervalMsMedian']:.3f} |")
        lines += ["", "Areas (traced frames):", ""] + [f"- {a['area']}: {a['allocations']:,} / {a['bytes']:,} B" for a in r["areasTraced"]]
        lines += ["", "| Top sites by count (traced) | Allocs | Bytes | Frames seen | Engine frame |", "|---|---:|---:|---:|---|"]
        for t in r["topSitesTracedByCount"][:8]:
            lines.append(f"| {t['caller']} | {t['allocations']:,} | {t['bytes']:,} | {t['framesSeen']} | {t['engine']} |")
        lines += ["", "| Top sites by bytes (traced) | Allocs | Bytes | Engine frame |", "|---|---:|---:|---|"]
        for t in r["topSitesTracedByBytes"][:5]:
            lines.append(f"| {t['caller']} | {t['allocations']:,} | {t['bytes']:,} | {t['engine']} |")
        lines += ["", "| Steady-row sites (excl. instrumentation) | Allocs/frame | Bytes/frame | Engine frame |", "|---|---:|---:|---|"]
        for t in r["steadySitesPerFrame"][:8]:
            lines.append(f"| {t['caller']} | {t['allocationsPerFrame']:g} | {t['bytesPerFrame']:,} | {t['engine']} |")
        lines += ["", "Peak frames by bytes:", ""]
        for p in r["peakFramesByBytes"]:
            lines.append(f"- frame {p['frame']} (row {p['row']}): {p['allocations']:,} allocs / {p['bytes']:,} B, interval {p['intervalMs']} ms, scopes {p['scopes']}")
            for t in p["topSites"]:
                lines.append(f"  - {t['allocations']:,} / {t['bytes']:,} B {t['caller']} <- {t['engine']}")
        if r["peakFrameByCount"]:
            p = r["peakFrameByCount"]
            lines.append(f"- most allocations: frame {p['frame']}: {p['allocations']:,} allocs / {p['bytes']:,} B, scopes {p['scopes']}")
            for t in p["topSites"]:
                lines.append(f"  - {t['allocations']:,} / {t['bytes']:,} B {t['caller']} <- {t['engine']}")
        lines += ["", "Startup (before the first traced frame), top bytes:", ""]
        for t in r["topSitesStartupByBytes"]:
            lines.append(f"- {t['allocations']:,} / {t['bytes']:,} B {t['caller']} <- {t['engine']}")
        lines += ["", f"Managed/GC (fixture checks.json, separate from the native heap): `{json.dumps(r['managed'])}`", ""]
    return "\n".join(lines) + "\n"


def main():
    root = Path(sys.argv[1])
    results = [analyse(d) for d in sorted(root.iterdir()) if (d / "heap/heap-summary.json").exists()]
    (root / "report.json").write_text(json.dumps(results, indent=2))
    (root / "report.md").write_text(markdown(results), encoding="utf-8")
    print(root / "report.md")


if __name__ == "__main__":
    main()
