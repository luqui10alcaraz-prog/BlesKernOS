#!/usr/bin/env python3
"""Summarize repeated Wine lifecycle controls and their guest startup stages."""
import argparse
import json
import re
import statistics
from pathlib import Path

from compare_wine_io import load


STAGES = ("x-ready", "prefix-ready", "theme-ready", "target-begin",
          "target-spawned", "first-surface")
MARKER = re.compile(r"^\[WINE:TIME\] ([\w-]+) ms=(\d+)\b", re.MULTILINE)


def startup_stages(log, surface_ms):
    markers = [(stage, int(ms)) for stage, ms in MARKER.findall(log)
               if stage in STAGES]
    if tuple(stage for stage, _ in markers) != STAGES:
        raise ValueError("startup markers are missing, repeated, or out of order")
    times = [0, *(ms for _, ms in markers)]
    if times[-1] != surface_ms or times != sorted(times):
        raise ValueError("guest startup timestamps disagree")
    return {stage: end - begin
            for stage, begin, end in zip(STAGES, times, times[1:])}


def summarize(folders):
    reference = None
    runs, failures = [], []
    seen = set()
    for folder in folders:
        if folder.resolve() in seen:
            raise ValueError(f"repeated run directory: {folder}")
        seen.add(folder.resolve())
        try:
            config, metrics = load(folder)
            if config["interactive_timing_method"] is None:
                raise ValueError("missing verified first-glyph timing")
            if any((folder / name).exists() for name in
                   ("startup-cpu.jsonl", "startup-io-timeline.jsonl")):
                raise ValueError("diagnostic samples belong in a separate run")
            log = (folder / "boot.log").read_text(encoding="utf-8", errors="replace")
            stages = startup_stages(log, metrics["first_surface_guest_ms"])
        except (OSError, KeyError, ValueError) as exc:
            failure = {"path": str(folder), "reason": str(exc)}
            artifact = folder / "failure.json"
            if artifact.is_file():
                failure["diagnostics"] = str(artifact)
            failures.append(failure)
            continue
        if reference is None:
            reference = config
        elif config != reference:
            raise ValueError(f"configuration changed across repetitions: {folder}")
        metrics.update({f"guest_stage_{stage}_ms": ms for stage, ms in stages.items()})
        runs.append({"path": str(folder), "metrics": metrics})

    summary = {}
    if runs:
        for key in runs[0]["metrics"]:
            values = [run["metrics"][key] for run in runs]
            summary[key] = {"median": statistics.median(values),
                            "min": min(values), "max": max(values)}
    return {"configuration": reference, "attempted": len(folders),
            "completed": len(runs), "failures": failures, "runs": runs,
            "metrics": summary}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        report = summarize(args.runs)
        body = json.dumps(report, indent=2) + "\n"
        if args.output:
            with args.output.open("x", encoding="utf-8") as output:
                output.write(body)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(body, end="")
    return 2 if report["failures"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
