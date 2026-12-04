#!/usr/bin/env python3
"""Analyze native Benchmark V2 TXT files without mistaking partial work for FPS.

The case raw clock and inclusive TSC scopes are kept separate. Comparison
rejects changed framebuffer dimensions/depth, benchmark version, clock source
or trace instrumentation; changed driver names are expected and are reported.
"""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import re


def nearest(values, percentile):
    """Nearest-rank percentile, matching perfbench_stats.h for p95/p99."""
    if not values:
        return None
    values = sorted(values)
    return values[max(0, math.ceil(percentile * len(values) / 100) - 1)]


def distribution(values):
    if not values:
        return None
    ordered = sorted(values)
    return {"samples": len(values), "min": ordered[0],
            "median": ordered[len(ordered) // 2],
            "p95": nearest(values, 95), "p99": nearest(values, 99),
            "max": ordered[-1], "mean": sum(values) / len(values),
            "total": sum(values)}


def fields(text):
    result = {}
    for line in text.splitlines():
        match = re.match(r"^([^:\n]+):\s*(.*?)\s*$", line)
        if match:
            key, value = match.groups()
            result[key] = int(value) if re.fullmatch(r"\d+", value) else value
    return result


def decode(raw):
    if raw.startswith((b"\xff\xfe", b"\xfe\xff")):
        return raw.decode("utf-16")
    try:
        return raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        return raw.decode("cp1252")


def parse_report(path):
    path = Path(path)
    raw = path.read_bytes()
    text = decode(raw).replace("\r\n", "\n")
    marker = "[BENCHMARK V2 - MEDICIONES]"
    if marker not in text or "[FIN BENCHMARK V2]" not in text:
        raise ValueError(f"{path}: incomplete or unsupported native report")
    detail = text.split(marker, 1)[1].split("[FIN BENCHMARK V2]", 1)[0]
    header = fields(detail.split("\nCaso:", 1)[0])
    trace_match = re.search(r"\[TRAZA POR MUESTRA V(\d+)\]", detail)
    trace_version = int(trace_match.group(1)) if trace_match else 0
    case_text = re.split(r"\[TRAZA POR MUESTRA V\d+\]|\[GUI ANIMADA", detail)[0]
    chunks = re.split(r"(?:^|\n)Caso:\s*", case_text)[1:]
    cases = []
    for index, chunk in enumerate(chunks):
        name, _, rest = chunk.partition("\n")
        data = fields(rest)
        samples = [int(value) for value in str(data.get("raw_us", "")).split(",") if value]
        operations = data.get("operaciones/lote", 1)
        if not isinstance(operations, int) or operations < 1:
            raise ValueError(f"{path}: invalid batch count for {name}")
        if len(samples) != data.get("muestras"):
            raise ValueError(f"{path}: truncated samples for {name}")
        stats = distribution(samples)
        normalized = {key: value // operations for key, value in stats.items()
                      if key in ("min", "median", "p95", "p99", "max")} if stats else {}
        expected = {"min": "min_us", "median": "mediana_us", "p95": "p95_us",
                    "p99": "p99_us", "max": "max_us"}
        for key, field in expected.items():
            if key in normalized and data.get(field) != normalized[key]:
                raise ValueError(f"{path}: {name}: {field} differs from raw samples")
        work_bytes = data.get("bytes/operacion", 0)
        elapsed = sum(samples)
        case = {"index": index, "name": name, "status": data.get("Estado"),
                "note": data.get("Nota"), "flags": data.get("flags", 0),
                "operations_per_batch": operations, "work_bytes": work_bytes,
                "warmups": data.get("calentamientos"), "errors": data.get("errores"),
                "samples": len(samples), "operation_us": normalized,
                "raw_batch_us": stats, "phases_inclusive_tsc": {},
                "useful_MB_s": (work_bytes * operations * len(samples) / elapsed
                                if elapsed and work_bytes else None)}
        if case["flags"] & 1:
            case["workload_fps_ceiling_median"] = 1e6 / normalized["median"] if normalized.get("median") else None
            case["workload_fps_ceiling_p95"] = 1e6 / normalized["p95"] if normalized.get("p95") else None
            case["over_16_667ms"] = sum(value > 16667 for value in samples)
            case["over_33_333ms"] = sum(value > 33333 for value in samples)
        cases.append(case)
    if not cases:
        raise ValueError(f"{path}: no benchmark cases")
    if trace_match:
        trace_section = detail[trace_match.end():].split("[GUI ANIMADA", 1)[0]
        trace_header = fields(trace_section.split("caso,muestra,", 1)[0])
        phases = {}
        for line in trace_section.splitlines():
            if not re.match(r"^\d+,", line):
                continue
            row = next(csv.reader([line]))
            if len(row) != 10:
                raise ValueError(f"{path}: malformed trace record")
            case_index, sample, lba, sectors = map(int, row[:4])
            if not 0 <= case_index < len(cases) or not 0 <= sample < cases[case_index]["samples"]:
                raise ValueError(f"{path}: trace points outside case samples")
            key = case_index, row[4]
            records = phases.setdefault(key, {})
            if sample in records:
                raise ValueError(f"{path}: duplicate phase for sample")
            records[sample] = dict(zip(("calls", "us", "units", "polls", "timeouts"), map(int, row[5:])))
        for (case_index, phase), records in phases.items():
            data = {key: distribution([record[key] for record in records.values()])
                    for key in ("calls", "us", "units", "polls", "timeouts")}
            data["coverage_samples"] = len(records)
            us = data["us"]["total"]
            # BitBlt_envio times CPU command submission, not GPU execution.
            # Its units cannot be divided by its time as memory bandwidth.
            data["MB_s_during_phase"] = data["units"]["total"] / us if us and phase == "RAM_VRAM_16_32" else None
            cases[case_index]["phases_inclusive_tsc"][phase] = data
    else:
        trace_header = {}
    gui_match = re.search(r"\[GUI ANIMADA[^\]]*\]", detail)
    gui = fields(detail[gui_match.end():]) if gui_match else {}
    intervals = gui.pop("Intervalos callbacks ms (resolucion PIT, max 128)", None)
    if intervals:
        gui["callback_intervals_ms_PIT_resolution"] = distribution(
            [int(value) for value in str(intervals).split(",")])
    result = {"path": str(path), "sha256": hashlib.sha256(raw).hexdigest(),
              "benchmark": header, "trace_version": trace_version,
              "trace_header": trace_header, "cases": cases, "gui": gui,
              "limitations": [
                  "Case totals use the report clock; phase durations use calibrated TSC.",
                  "Phases are inclusive and overlapping: never add all phase times.",
                  "A presentation workload ceiling is not desktop FPS or physical refresh.",
                  "With 31 samples p99 equals maximum; batches average operations.",
                  "Logical output palette depth and external application load are not exported; keep both unchanged manually.",
                  "The TXT alone does not measure 3D screensaver render stages."]}
    if header.get("Ancho") and header.get("Alto") and header.get("Bpp"):
        frame_bytes = header["Ancho"] * header["Alto"] * ((header["Bpp"] + 7) // 8)
        result["frame_size_bytes"] = frame_bytes
        result["one_full_frame_transfer_MB_s_for_fps"] = {
            str(fps): frame_bytes * fps / 1e6 for fps in (15, 20, 30, 60)}
    return result


def compare(before, after):
    criteria = ("Version", "Ancho", "Alto", "Bpp", "Reloj", "PIT Hz")
    mismatches = [key for key in criteria if before["benchmark"].get(key) != after["benchmark"].get(key)]
    if before["trace_version"] != after["trace_version"]:
        mismatches.append("trace_version")
    if mismatches:
        raise ValueError("incomparable reports: " + ", ".join(mismatches))
    rows = []
    by_name = {case["name"]: case for case in after["cases"]}
    if len(by_name) != len(after["cases"]):
        raise ValueError("duplicate case names in after report")
    for first in before["cases"]:
        second = by_name.get(first["name"])
        if second is None:
            raise ValueError(f"missing after case: {first['name']}")
        if any(first[key] != second[key] for key in ("work_bytes", "flags", "warmups")):
            raise ValueError(f"changed workload: {first['name']}")
        usable = first["status"] == second["status"] == "OK" and not (first["errors"] or second["errors"])
        row = {"name": first["name"], "usable": usable,
               "samples_before_after": [first["samples"], second["samples"]],
               "before_us": first["operation_us"], "after_us": second["operation_us"]}
        row["latency_change_percent"] = {
            key: (second["operation_us"][key] / first["operation_us"][key] - 1) * 100
            if usable and first["operation_us"].get(key) else None for key in ("median", "p95")}
        rows.append(row)
    if len(rows) != len(after["cases"]):
        raise ValueError("after report has additional cases")
    changes = {}
    for key in ("Driver", "GFX capabilities"):
        first_value, second_value = before["benchmark"].get(key), after["benchmark"].get(key)
        if first_value != second_value:
            changes[key] = {"before": first_value, "after": second_value}
    return {"before_sha256": before["sha256"], "after_sha256": after["sha256"],
            "before_driver": before["benchmark"].get("Driver"),
            "after_driver": after["benchmark"].get("Driver"),
            "reported_driver_or_capability_changes": changes,
            "same_profile_and_instrumentation": True, "cases": rows,
            "gui_before": before["gui"], "gui_after": after["gui"],
            "note": "Negative latency change is faster. Identical workload shape does not prove identical external load; repeat at least three runs on the same hardware."}


def markdown(report):
    header = report["benchmark"]
    lines = ["# Native C600 benchmark analysis", "",
             f"Source: `{report['path']}`; SHA256 `{report['sha256']}`.", "",
             f"Driver `{header.get('Driver')}`, {header.get('Ancho')}×{header.get('Alto')}×{header.get('Bpp')}; "
             f"clock {header.get('Reloj')}; PIT {header.get('PIT Hz')} Hz.", "",
             "| Workload | Median ms | p95 ms | Useful MB/s | p95 ceiling FPS¹ |", "| --- | ---: | ---: | ---: | ---: |"]
    for case in report["cases"]:
        stats = case["operation_us"]
        rate = case["useful_MB_s"]
        fps = case.get("workload_fps_ceiling_p95")
        median_ms = f"{stats['median'] / 1000:.3f}" if stats else "—"
        p95_ms = f"{stats['p95'] / 1000:.3f}" if stats else "—"
        rate_text = f"{rate:.2f}" if rate is not None else "—"
        fps_text = f"{fps:.2f}" if fps is not None else "—"
        lines.append(f"| {case['name']} | {median_ms} | {p95_ms} | {rate_text} | {fps_text} |")
    lines += ["", "¹ Isolated workload including fill and flush/fence; does not measure desktop FPS or monitor refresh.", "",
              "## Inclusive TSC phase medians", "",
              "| Case | Phase | Median ms | p95 ms | Calls/sample median | Polls/sample median | Timeouts total |",
              "| --- | --- | ---: | ---: | ---: | ---: | ---: |"]
    for case in report["cases"]:
        for phase, stats in case["phases_inclusive_tsc"].items():
            lines.append(f"| {case['name']} | {phase} | {stats['us']['median']/1000:.3f} | "
                         f"{stats['us']['p95']/1000:.3f} | {stats['calls']['median']} | "
                         f"{stats['polls']['median']} | {stats['timeouts']['total']} |")
    lines += ["", "Do not add overlapping inclusive phases. Main case totals and scopes use different clocks.", "",
              "## Animated desktop", "", "```json", json.dumps(report["gui"], indent=2, ensure_ascii=False), "```", "",
              "## Limits", ""] + [f"- {note}" for note in report["limitations"]]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("--after", type=Path, help="Compare only matching workload profiles")
    parser.add_argument("--json-out", type=Path)
    parser.add_argument("--markdown-out", type=Path)
    args = parser.parse_args()
    try:
        before = parse_report(args.report)
        output = compare(before, parse_report(args.after)) if args.after else before
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    encoded = json.dumps(output, indent=2, ensure_ascii=False) + "\n"
    if args.json_out:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(encoded, encoding="utf-8")
    else:
        print(encoded, end="")
    if args.markdown_out:
        if args.after:
            parser.error("--markdown-out currently expects a single report; comparison is JSON")
        args.markdown_out.parent.mkdir(parents=True, exist_ok=True)
        args.markdown_out.write_text(markdown(before), encoding="utf-8")


if __name__ == "__main__":
    main()
