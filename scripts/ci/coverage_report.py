from __future__ import annotations

import argparse
import json
from pathlib import Path


def summarize_lcov(text: str, commit: str) -> dict:
    files = []
    totals = {"linesFound": 0, "linesHit": 0, "functionsFound": 0, "functionsHit": 0}
    fields = {"LF": "linesFound", "LH": "linesHit", "FNF": "functionsFound", "FNH": "functionsHit"}
    for block in text.split("end_of_record"):
        record = {}
        for line in block.splitlines():
            key, _, value = line.partition(":")
            if key == "SF":
                record["path"] = value.replace("\\", "/")
            elif key in fields:
                record[fields[key]] = int(value)
        if "path" not in record:
            continue
        path = record["path"]
        parts = path.split("/")
        engine = any(part.startswith("Funke-") for part in parts)
        platform = any(parent == "platforms" and module.startswith("Funke.Platform.")
                       for parent, module in zip(parts, parts[1:]))
        if not (engine or platform) or any(part in {"External", "vendor", "Tests"} for part in parts):
            raise ValueError(f"Unexpected source in filtered coverage: {path}")
        for found, hit in [("linesFound", "linesHit"), ("functionsFound", "functionsHit")]:
            if found not in record or hit not in record or not 0 <= record[hit] <= record[found]:
                raise ValueError(f"Invalid or missing coverage counters: {path}")
        for key in totals:
            totals[key] += record[key]
        files.append(record)
    if not files or not totals["linesHit"] or not totals["functionsHit"]:
        raise ValueError("Coverage must contain executed first-party lines and functions")
    totals["linePercent"] = 100 * totals["linesHit"] / totals["linesFound"]
    totals["functionPercent"] = 100 * totals["functionsHit"] / totals["functionsFound"]
    return {
        "schemaVersion": 1, "commit": commit, "configuration": "Debug-linux-x86_64-coverage",
        "suite": "Funke-Engine-Tests", "totals": totals, "files": files,
        "excluded": ["External", "vendor", "Tests", "/usr"],
        "scope": "Only files present in the instrumented native Engine test run; not whole-product coverage.",
        "unmeasured": ["C# assemblies", "separate Editor/Launcher/CLI test runs", "real GPU and managed interop runtime paths"],
    }


DEFAULT_BASELINE = Path(__file__).with_name("coverage-baseline.json")
METRICS = [("linePercent", "Line"), ("functionPercent", "Function")]


def read_baseline(text: str) -> dict:
    baseline = json.loads(text)
    if baseline.get("schemaVersion") != 1 or not baseline.get("commit"):
        raise ValueError("Coverage baseline needs schemaVersion 1 and a commit")
    for key, _ in METRICS:
        value, tolerance = baseline.get("totals", {}).get(key), baseline.get("tolerancePoints", {}).get(key)
        if not isinstance(value, (int, float)) or not 0 < value <= 100:
            raise ValueError(f"Coverage baseline has no valid {key}")
        # A tolerance this wide would hide the regressions the gate exists for.
        if not isinstance(tolerance, (int, float)) or not 0 <= tolerance <= 1:
            raise ValueError(f"Coverage baseline tolerance for {key} must be 0-1 percentage points")
    return baseline


def compare_to_baseline(report: dict, baseline: dict) -> list[str]:
    failures = []
    for key, label in METRICS:
        current, reference = report["totals"][key], baseline["totals"][key]
        tolerance = baseline["tolerancePoints"][key]
        if current < reference - tolerance:
            failures.append(f"{label} coverage {current:.3f}% is {reference - current:.3f} points below baseline "
                            f"{reference:.3f}% from {baseline['commit'][:12]} (tolerance {tolerance} points)")
    return failures


def baseline_from_report(report: dict, tolerance_points: dict, calibration: str) -> dict:
    totals = report["totals"]
    return {
        "schemaVersion": 1, "commit": report["commit"], "configuration": report["configuration"],
        "suite": report["suite"], "files": len(report["files"]),
        "totals": {key: round(totals[key], 4) for key in ("linePercent", "functionPercent")}
                  | {key: totals[key] for key in ("linesHit", "linesFound", "functionsHit", "functionsFound")},
        "tolerancePoints": tolerance_points, "calibration": calibration,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--summary", type=Path)
    parser.add_argument("--baseline", type=Path, default=DEFAULT_BASELINE,
                        help="Committed coverage baseline with tolerances (default: %(default)s)")
    parser.add_argument("--no-baseline", action="store_true", help="Report coverage without the regression gate")
    parser.add_argument("--write-baseline", type=Path,
                        help="Write this run as the new baseline, keeping the tolerances of --baseline")
    args = parser.parse_args()
    try:
        report = summarize_lcov(args.input.read_text(encoding="utf-8"), args.commit)
        baseline = None if args.no_baseline else read_baseline(args.baseline.read_text(encoding="utf-8"))
    except (ValueError, OSError) as error:
        parser.exit(1, f"Coverage evidence failed: {error}\n")
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    totals = report["totals"]
    summary = (f"\n## Native coverage\n\nCommit: `{args.commit}`\n\n"
               f"Lines: {totals['linePercent']:.2f}% ({totals['linesHit']}/{totals['linesFound']}); "
               f"functions: {totals['functionPercent']:.2f}% "
               f"({totals['functionsHit']}/{totals['functionsFound']}).\n\n{report['scope']}\n")
    failures = []
    if baseline:
        failures = compare_to_baseline(report, baseline)
        reference = baseline["totals"]
        summary += (f"\nBaseline `{baseline['commit'][:12]}`: lines {reference['linePercent']:.2f}%, functions "
                    f"{reference['functionPercent']:.2f}%; tolerance {baseline['tolerancePoints']['linePercent']} / "
                    f"{baseline['tolerancePoints']['functionPercent']} points. "
                    + ("**Regression:** " + "; ".join(failures) if failures else "Within tolerance.") + "\n")
    if args.summary:
        with args.summary.open("a", encoding="utf-8") as output:
            output.write(summary)
    print(summary)
    if args.write_baseline:
        if not baseline:
            parser.exit(1, "--write-baseline needs the current --baseline for its tolerances\n")
        new = baseline_from_report(report, baseline["tolerancePoints"], baseline["calibration"])
        args.write_baseline.write_text(json.dumps(new, indent=2) + "\n", encoding="utf-8")
        return 0
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
