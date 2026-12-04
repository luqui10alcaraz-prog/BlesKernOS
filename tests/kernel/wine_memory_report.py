#!/usr/bin/env python3
"""Summarize paused-VM frame captures without summing overlapping process views."""
import argparse
from collections import Counter, defaultdict
from hashlib import file_digest
import json
import re
import sys
from pathlib import Path

PAGE = 4096
COMPONENT_FILES = {
    "wineboot": "wineboot.exe.so", "services": "services.exe.so", "explorer": "explorer.exe.so",
    "rpcss": "rpcss.exe.so", "combase": "combase.dll.so", "plugplay": "plugplay.exe.so",
    "eventlog": "wevtsvc.dll.so", "notepad": "notepad.exe.so",
}


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def ledger(snapshot):
    allocator = snapshot["allocator"]
    pool = allocator["pool_physical_pages_by_owner"]
    heap = allocator["heap_payload_bytes"]
    ledger = {f"heap:{tag}": size for tag, size in heap.items()}
    ledger["heap:headers"] = allocator["heap_header_bytes"]
    ledger.update({f"pool:{owner}": count * PAGE for owner, count in pool.items()})
    ledger["pool:unattributed"] = allocator["unattributed_pool_pages"] * PAGE
    if min(ledger.values()) < 0:
        raise ValueError("negative owner charge")
    total = allocator["global_used_bytes_reconstructed"]
    if sum(ledger.values()) != total:
        raise ValueError("allocator ledger does not close")
    if snapshot["vm_pool_bitmap_frames_used"] != snapshot["vm_pool_frames_used"]:
        raise ValueError("VM bitmap and allocator counter disagree")
    return ledger


def summarize(directory, image=None):
    timeline = read(directory / "memory-timeline.json")
    snapshots = {s["stage"]: read(directory / f"frame-owners-{s['stage']}.json") for s in timeline}
    base = ledger(snapshots["baseline"])
    boot = (directory / "boot.log").read_text(errors="replace")
    serial = {
        match[1]: int(match[2])
        for match in re.finditer(r"^\[WINEMEM\] stage=(\S+) pid=0 status=0 .*?\bsystem_bytes=(\d+)",
                                 boot, re.M)
    }
    stages = []
    for observation in timeline:
        stage = observation["stage"]
        snap = snapshots[stage]
        allocation = ledger(snap)
        used = sum(allocation.values())
        if used != observation["used_bytes"]:
            raise ValueError(f"timeline disagrees with allocation ledger at {stage}")
        changes = [
            {"component": key, "delta_bytes": allocation.get(key, 0) - base.get(key, 0)}
            for key in sorted(allocation.keys() | base.keys())
        ]
        processes = []
        for process in snap["processes"]:
            pid = process["pid"]
            images = {row["path"] for row in snap["file_mappings"]
                      if pid in row["pids"] and row["path"].lower().endswith((".exe", ".exe.so"))}
            processes.append({**process, "resident_pe_image_candidates": sorted(images)})
        stages.append({**observation, "accounted_bytes": allocation,
                       "delta_from_baseline": sorted(changes, key=lambda row: -row["delta_bytes"]),
                       "managed_unique_physical_bytes": snap["allocator"]["managed_unique_physical_pages"] * PAGE,
                       "installed_ram_bytes": snap["allocator"].get("installed_ram_bytes"),
                       "outside_allocator_capacity_bytes": snap["allocator"].get("outside_allocator_capacity_bytes"),
                       "managed_free_bytes": snap["allocator"].get("managed_free_bytes_reconstructed"),
                       "unattributed_pool_bytes": allocation["pool:unattributed"],
                       "nearby_guest_counter_bytes": serial.get(stage),
                       "delta_from_nearby_guest_counter_bytes": used - serial[stage] if stage in serial else None,
                       "kernel_audit_since_boot": snap.get("kernel_audit_since_boot"),
                       "graphics_buffers": snap.get("graphics_buffers"),
                       "known_task_stack_heap_payload_bytes": snap.get("known_task_stack_heap_payload_bytes"),
                       "pager_metadata_detail": snap.get("pager_metadata_detail"),
                       "processes": processes, "file_mappings": snap["file_mappings"]})
    startup = [s for s in stages if s["stage"] == "launcher" or s["stage"].startswith("startup-")
               or s["stage"] == "first-surface"]
    result_path = directory / "result.json"
    result = read(result_path) if result_path.exists() else {}
    qemu = read(directory / "qemu-command.json")
    settings = {flag[1:]: qemu[qemu.index(flag)+1]
                for flag in ("-accel", "-cpu", "-smp", "-m", "-vga")}
    settings["disk_bus"] = result.get("disk_bus")
    resources = result.get("first_launch_resources", {})
    launch, surface = (resources.get(stage) for stage in ("launch_marker", "first_surface_marker"))
    startup_resources = None
    if launch and surface:
        start_devices = {row["device"]: row["stats"] for row in launch["query_blockstats"]}
        end_devices = {row["device"]: row["stats"] for row in surface["query_blockstats"]}
        if start_devices.keys() != end_devices.keys():
            raise ValueError(f"block devices changed during launch: {directory}")
        startup_resources = {
            "host_qemu_cpu_seconds": surface["host_qemu_cpu_seconds"] - launch["host_qemu_cpu_seconds"],
            "block_devices": {
                device: {key: stats[key] - start_devices[device][key]
                         for key in ("rd_bytes", "rd_operations", "wr_bytes", "wr_operations")}
                for device, stats in end_devices.items()
            },
        }
    artifacts = read(directory / "artifacts.json")
    reopen_peaks = {}
    for cycle in (row["cycle"] for row in result.get("cycles", []) if row["cycle"] > 1):
        samples = [s for s in stages if s["stage"] in (f"reopen-launcher-{cycle}", f"reopen-surface-{cycle}")
                   or s["stage"].startswith(f"reopen-startup-{cycle}-")]
        if samples:
            reopen_peaks[str(cycle)] = max(samples, key=lambda row: row["used_bytes"])["stage"]
    first_components = {}
    for stage in stages:
        files = {mapping["path"].lower().rsplit("/", 1)[-1]: mapping for mapping in stage["file_mappings"]}
        for component, filename in COMPONENT_FILES.items():
            if filename in files:
                first_components.setdefault(component, {"stage": stage["stage"], "pids": files[filename]["pids"]})
        for component, task_name in (("wineserver", "wineserver"), ("tinyx", "xfbdev")):
            pids = [process["pid"] for process in stage["processes"]
                    if any(task["name"].casefold() == task_name for task in process["tasks"])]
            if pids:
                first_components.setdefault(component, {"stage": stage["stage"], "pids": pids})
    inventory = None
    if image is not None:
        with image.open("rb") as stream:
            if file_digest(stream, "sha256").hexdigest() != artifacts["base_image_sha256"]:
                raise ValueError(f"inventory image differs from test input: {image}")
        inventory = installed_usage(image, boot, snapshots)
    return {"artifacts": artifacts,
            "lifecycle": result.get("result"), "cycles": result.get("cycles"),
            "guest_configuration": settings,
            "observed_first_launch_resources": startup_resources,
            "installed_loader_inventory": inventory,
            "first_sample_with_component": first_components,
            "sampled_startup_peak": max(startup, key=lambda row: row["used_bytes"])["stage"] if startup else None,
            "sampled_reopen_peaks": reopen_peaks,
            "stages": stages}


def installed_usage(image, boot, snapshots):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
    import bfs4
    from bfs4_update import Editor

    trace = Counter(path.replace("\\", "/").rsplit("/", 1)[-1].casefold()
                    for path in re.findall(r'trace:loaddll:[^\n]*?\bLoaded L"([^"\r\n]+)"', boot))
    resident = defaultdict(dict)
    for stage, snapshot in snapshots.items():
        for row in snapshot["file_mappings"]:
            if row["resident_bytes"]:
                resident[row["path"].casefold()][stage] = row
    editor = Editor(image)
    inventory = []
    counts = Counter()
    try:
        children = defaultdict(list)
        for node in editor.inodes.values():
            if node[0] != 1:
                children[node[1]].append(node)
        pending = [(editor.find("/OPT/WINE"), "/OPT/WINE")]
        while pending:
            inode, prefix = pending.pop()
            for node in children[inode]:
                name = node[27].split(b"\0", 1)[0].decode()
                path = f"{prefix}/{name}"
                mode = node[3] & 0o170000
                if mode == bfs4.MODE_DIR:
                    pending.append((node[0], path))
                elif mode == bfs4.MODE_FILE:
                    views = resident.get(path.casefold(), {})
                    stable = views.get("stable-30s", {})
                    loads = trace[name.casefold().removesuffix(".so")]
                    if stable:
                        state = "resident_at_stable_sample"
                    elif views:
                        state = "resident_in_other_samples"
                    elif loads:
                        state = "same_pe_basename_in_load_trace"
                    else:
                        state = "no_sampled_mapping_or_pe_name_in_trace"
                    counts[state] += 1
                    inventory.append({"path": path, "observation": state,
                                      "logical_bytes": node[2],
                                      "bfs4_extent_bytes": sum(n for _, n in editor.extents(node))*bfs4.BLOCK,
                                      "stable_resident_bytes": stable.get("resident_bytes", 0),
                                      "stable_private_pte_dirty_bytes": stable.get("private_pte_dirty_bytes", 0),
                                      "max_observed_resident_bytes": max((row["resident_bytes"] for row in views.values()), default=0),
                                      "resident_stages": list(views), "same_pe_basename_load_events": loads})
    finally:
        editor.fd.close()
    return {"scope": "Regular files in /OPT/WINE. PE traces identify a basename, not an exact ELF path. "
                     "No observation is not a claim about all phases or workloads.",
            "counts": dict(counts), "files": sorted(inventory, key=lambda row: row["path"])}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", action="append", required=True, metavar="PROFILE=DIRECTORY")
    parser.add_argument("--image", action="append", default=[], metavar="PROFILE=BASE_IMAGE",
                        help="cross-reference installed files against samples and loader trace")
    parser.add_argument("--require-stable-module", action="append", default=[], metavar="FILENAME",
                        help="require a mapped module in every 30-second snapshot")
    parser.add_argument("--compare-kernels", action="store_true",
                        help="compare different kernels on the exact same base image")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    images = {profile: Path(path) for profile, path in (entry.split("=", 1) for entry in args.image)}
    runs = {}
    for item in args.run:
        profile, directory = item.split("=", 1)
        runs[profile] = summarize(Path(directory), images.get(profile))
        if args.require_stable_module:
            stable = next((stage for stage in runs[profile]["stages"] if stage["stage"] == "stable-30s"), None)
            if stable is None:
                raise ValueError(f"{profile} has no 30-second capture")
            resident = {row["path"].rsplit("/", 1)[-1].casefold() for row in stable["file_mappings"]
                        if row["resident_bytes"]}
            missing = {name.casefold() for name in args.require_stable_module} - resident
            if missing:
                raise ValueError(f"{profile} is missing stable modules: {', '.join(sorted(missing))}")
    if images.keys() - runs.keys():
        parser.error("each image requires a matching run")
    compared_input = "base_image_sha256" if args.compare_kernels else "kernel_sha256"
    matching = (compared_input, "launcher_sha256", "fixture_sha256", "vision_sha256", "probe_sha256",
                "fresh_prefix", "disk_bus")
    for key in matching:
        if len({run["artifacts"][key] for run in runs.values()}) != 1:
            raise ValueError(f"runs use different {key}")
    settings = [run["guest_configuration"] for run in runs.values()]
    if any(config != settings[0] for config in settings[1:]):
        raise ValueError("runs use different guest configurations")
    report = {
        "scope": "Paused snapshots of managed memory. Pool owners and heap charges form a ledger. "
                 "Process and module views overlap the ledger and each other. "
                 "The startup peak is a sampled lower bound.",
        "runs": runs,
        "required_stable_modules": args.require_stable_module,
        "compared_kernels": args.compare_kernels,
    }
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
