#!/usr/bin/env python3
"""Compare Wine lifecycle runs without silently mixing different fixtures."""
import argparse
import json
import re
from pathlib import Path

ARTIFACT_KEYS = (
    "base_image_sha256", "kernel_sha256", "kernel_elf_sha256",
    "fixture_sha256", "probe_sha256", "launcher_sha256", "vision_sha256",
    "fresh_prefix", "disk_bus", "swap_mib", "swap_image_sha256",
)
RESULT_KEYS = ("ram_mib", "smp", "accel", "cpu", "disk_bus", "fresh_prefix")
COUNTERS = (
    "rd_operations", "wr_operations", "flush_operations", "rd_bytes", "wr_bytes",
    "rd_total_time_ns", "wr_total_time_ns", "flush_total_time_ns",
    "failed_rd_operations", "failed_wr_operations", "failed_flush_operations",
)

def load(folder):
    artifact = json.loads((folder/"artifacts.json").read_text(encoding="utf-8-sig"))
    result = json.loads((folder/"result.json").read_text(encoding="utf-8-sig"))
    if result["result"] != "PASS" or len(result["cycles"]) != 1:
        raise ValueError("expected one completed PASS lifecycle cycle")
    resources = result["first_launch_resources"]
    begin, end = (resources[s] for s in ("launch_marker", "first_surface_marker"))
    def primary(sample):
        rows = [r for r in sample["query_blockstats"] if r.get("device") in ("ide0-hd0", "osdisk")]
        if len(rows) != 1:
            raise ValueError("expected one primary boot disk in QMP counters")
        return rows[0]
    b, e = primary(begin), primary(end)
    if b["device"] != e["device"]:
        raise ValueError("primary disk changed during run")
    metrics = {k: e["stats"][k]-b["stats"][k] for k in COUNTERS}
    metrics["host_qemu_cpu_seconds"] = round(end["host_qemu_cpu_seconds"]-begin["host_qemu_cpu_seconds"], 4)
    if any(v < 0 for v in metrics.values()):
        raise ValueError("counters went backwards")
    cycle = result["cycles"][0]
    markers = re.findall(r"\[WINE:TIME\] first-surface ms=(\d+) title=([^\r\n]+)",
                         (folder/"boot.log").read_text(encoding="utf-8", errors="replace"))
    if len(markers) != 1 or markers[0][1].strip().lower() != "notepad.exe":
        raise ValueError("expected exactly one Notepad first-surface marker")
    if int(markers[0][0]) != cycle["first_surface_ms"]:
        raise ValueError("first-surface time does not match guest log")
    metrics["first_surface_guest_ms"] = cycle["first_surface_ms"]
    interactive = cycle.get("interactive_timing")
    if interactive is not None:
        for key in ("launch_observed_to_first_typed_glyph_host_ms", "first_key_to_glyph_host_ms"):
            value = interactive[key]
            if not isinstance(value, (int,float)) or not 0 < value < float("inf"):
                raise ValueError("invalid interactive timing: " + key)
            metrics[key] = value
    metrics["cleanup_host_seconds"] = result["cycles"][0]["normal_close_to_launcher_cleanup_host_seconds"]
    if (not result["cycles"][0]["keyboard_clipboard_verified"]
            or result["cycles"][0]["normal_exit_code"] != 0
            or not result["cycles"][0]["close_memory_samples_complete"]):
        raise ValueError("lifecycle validation incomplete")
    for stage in ("baseline", "open-1", "closed-1", "closed-late-1"):
        samples = [r for r in result["samples"]["global_samples"] if r["stage"] == stage]
        if len(samples) != 1:
            raise ValueError("missing or ambiguous memory sample: " + stage)
        metrics["ram_"+stage+"_bytes"] = samples[0]["physical_pages_bytes"]
    for key in ("disk_bus", "fresh_prefix"):
        if artifact[key] != result[key]:
            raise ValueError("artifact/result metadata disagreement: " + key)
    config = {**{k: artifact[k] for k in ARTIFACT_KEYS},
              **{k: result[k] for k in RESULT_KEYS}}
    config["interactive_timing_method"] = interactive["method"] if interactive is not None else None
    return config, metrics

def compare(control, candidate, vary):
    ca, cm = load(control)
    ta, tm = load(candidate)
    differences = {k: [ca[k], ta[k]] for k in ca if ca[k] != ta[k]}
    allowed = set(vary)
    if "kernel" in allowed:
        allowed.remove("kernel")
        allowed.update(("kernel_sha256", "kernel_elf_sha256"))
    unexpected = sorted(set(differences)-allowed)
    if unexpected:
        raise ValueError("uncontrolled differences: " + ", ".join(unexpected))
    if any(k.endswith("_sha256") for k in differences if k.startswith("kernel")):
        if not {"kernel_sha256", "kernel_elf_sha256"} <= set(differences):
            raise ValueError("kernel binary/ELF change is inconsistent")
    return {
        "configuration": ca,
        "declared_differences": differences,
        "metrics": {k: {"control": v, "candidate": tm[k],
                        "delta": round(tm[k]-v, 4),
                        "delta_percent": round((tm[k]-v)*100/v, 2) if v else None}
                    for k,v in cm.items()},
        "limitations": [
            "QMP counters include all guest activity on the primary disk between observed markers.",
            "Guest first-surface marker is not first painted pixel; host CPU seconds are not wall time.",
            "Matching recorded configuration does not establish host load equality or statistical significance.",
            "First typed glyph is host-observed and includes input/screenshot overhead; runner diagnostic flags are not fully recorded.",
            "One run per side; no causal claim from this report alone.",
        ],
    }

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("control", type=Path)
    p.add_argument("candidate", type=Path)
    p.add_argument("--vary", action="append",
                   choices=("kernel", "disk_bus", "base_image_sha256"), default=[])
    p.add_argument("--output", type=Path)
    a=p.parse_args()
    try:
        report=compare(a.control,a.candidate,a.vary)
    except (OSError, KeyError, ValueError) as exc:
        p.error(str(exc))
    text=json.dumps(report,indent=2)+"\n"
    if a.output:
        with a.output.open("x",encoding="utf-8") as f:
            f.write(text)
    print(text,end="")

if __name__ == "__main__":
    main()
