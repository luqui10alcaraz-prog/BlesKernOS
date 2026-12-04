#!/usr/bin/env python3
"""Boot a staged antiX RAW disk with TCG and record serial Wine measurements."""

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import socket
from statistics import median
import subprocess
import tempfile
import time


def connect(path, process):
    deadline = time.monotonic() + 20
    while process.poll() is None and time.monotonic() < deadline:
        client = socket.socket(socket.AF_UNIX)
        try:
            client.connect(str(path))
        except (FileNotFoundError, ConnectionRefusedError):
            client.close()
            time.sleep(0.05)
        else:
            client.settimeout(400)
            return client
    raise RuntimeError(f"QEMU did not open {path.name}")


@contextmanager
def monitor(path, process):
    with connect(path, process) as connection, connection.makefile("rb") as replies:
        json.loads(replies.readline())

        def execute(command, **arguments):
            request = {"execute": command, "arguments": arguments}
            connection.sendall((json.dumps(request) + "\n").encode())
            while reply := replies.readline():
                message = json.loads(reply)
                if "error" in message:
                    raise RuntimeError(str(message["error"]))
                if "return" in message:
                    return message["return"]
            raise RuntimeError(f"QMP disconnected during {command}")

        execute("qmp_capabilities")
        yield execute


def benchmark(args, out):
    out.mkdir()
    result = {"result": "FAIL", "app": args.app, "ram_mib": args.ram, "strace": args.strace,
              "qemu_cpu_ticks_per_second": os.sysconf("SC_CLK_TCK"), "runs": {}}
    started = time.monotonic_ns()
    with tempfile.TemporaryDirectory(prefix="antix-wine-") as sockets:
        serial_path, qmp_path = (Path(sockets) / name for name in ("serial", "qmp"))
        command = [
            args.qemu, "-accel", "tcg", "-cpu", "pentium3", "-smp", "1", "-m", str(args.ram),
            "-drive", f"file={args.image.resolve()},format=raw,if=ide",
            "-display", "none", "-vga", "std", "-nodefaults", "-nic", "none",
            "-serial", f"unix:{serial_path},server=on,wait=on",
            "-qmp", f"unix:{qmp_path},server=on,wait=off", "-no-reboot",
        ]
        if not args.initialize:
            command.append("-snapshot")
        (out / "qemu-command.json").write_text(json.dumps(command, indent=2) + "\n")
        with (out / "qemu.log").open("w") as qemu_log, (out / "serial.log").open("wb") as log:
            process = subprocess.Popen(command, stdout=qemu_log, stderr=qemu_log)
            try:
                with (connect(serial_path, process) as serial, serial.makefile("rb") as events,
                      monitor(qmp_path, process) as qmp):
                    while line := events.readline():
                        log.write(line)
                        log.flush()
                        try:
                            event = json.loads(line)
                        except (UnicodeError, ValueError):
                            continue
                        if not isinstance(event, dict):
                            continue
                        name = event.get("event")
                        if name == "ready":
                            request = {"app": args.app, "initialize": args.initialize, "strace": args.strace}
                            serial.sendall((json.dumps(request) + "\n").encode())
                        if name in ("before", "window", "input", "closed"):
                            event["host_elapsed_ns"] = time.monotonic_ns() - started
                            event["qemu_cpu_ticks"] = read_cpu_ticks(process.pid)
                            event["qemu_disk"] = qmp("query-blockstats")
                            result["runs"].setdefault(event["mode"], {})[name] = event
                        if name == "swap":
                            result["guest_swaps"] = event["table"]
                        if name == "warmup":
                            result["warmup"] = event
                        if name == "trace":
                            result["syscalls_to_window"] = event["calls"]
                        if name == "failure":
                            result["guest_failure_resources"] = event.get("resources")
                            raise RuntimeError(event["error"])
                        if name == "done":
                            if args.initialize:
                                result["version"] = event["version"]
                                qmp("system_powerdown")
                                if process.wait(timeout=90) != 0:
                                    raise RuntimeError("QEMU did not shut down cleanly")
                            else:
                                modes = ("cold",) if args.strace else ("cold", "cached", "live")
                                if not all("closed" in result["runs"].get(mode, {}) for mode in modes):
                                    raise RuntimeError("guest finished without the requested lifecycles")
                                if args.strace and not result.get("syscalls_to_window"):
                                    raise RuntimeError("guest finished without a strace summary")
                            result["result"] = "PASS"
                            break
                    else:
                        raise RuntimeError("guest serial connection ended before completion")
            except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
                result["error"] = str(error)
                if process.poll() is None:
                    try:
                        with monitor(qmp_path, process) as qmp:
                            qmp("screendump", filename=str((out / "failure.ppm").resolve()))
                    except (OSError, RuntimeError) as screenshot_error:
                        result["screenshot_error"] = str(screenshot_error)
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
                (out / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(out, result["result"], result.get("error", ""), flush=True)
    return result


def read_cpu_ticks(pid):
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])


def counters(sample, file):
    result = {}
    for line in sample["resources"][file].splitlines():
        name, *value = line.split()
        if value and value[0].isdecimal():
            result[name.removesuffix(":")] = int(value[0])
    return result


def measure_resources(run, tick_rate):
    before, window, opened, closed = (run[stage] for stage in ("before", "window", "input", "closed"))
    metrics = {"qemu_cpu_to_window_s": (window["qemu_cpu_ticks"] - before["qemu_cpu_ticks"]) / tick_rate}
    for name, event in (("before", before), ("window", window), ("open", opened), ("closed", closed)):
        metrics[f"available_ram_{name}_kib"] = counters(event, "meminfo")["MemAvailable"]
        processes = event["resources"]["wine_processes"]
        metrics[f"wine_processes_{name}"] = len(processes)
        metrics[f"wine_threads_{name}"] = sum(process["threads"] for process in processes.values())
    for file, keys in (("vmstat", ("pgfault", "pgmajfault", "pswpin", "pswpout")),
                       ("stat", ("ctxt", "processes"))):
        start, end = counters(before, file), counters(window, file)
        for key in keys:
            metrics[f"guest_{key}_to_window"] = end[key] - start[key]
    start, end = (event["qemu_disk"][0]["stats"] for event in (before, window))
    for name in ("rd_operations", "wr_operations", "flush_operations", "rd_bytes", "wr_bytes"):
        metrics[f"ide_{name}_to_window"] = end[name] - start[name]
    return metrics


def summarize(results):
    summary = {}
    for mode in ("cold", "cached", "live"):
        valid = [r for r in results if "closed" in r["runs"].get(mode, {})]
        passed = [r["runs"][mode] for r in valid]
        metrics = {}
        for event in ("window", "input"):
            samples = [(r[event].get("observed_ns", r[event]["guest_ns"]) - r[event]["launch_ns"]) / 1e6
                       for r in passed]
            metrics[f"{event}_ms"] = {"samples": samples, "median": median(samples) if samples else None}
        resources = [measure_resources(r["runs"][mode], r["qemu_cpu_ticks_per_second"]) for r in valid]
        resource_medians = {key: median(r[key] for r in resources) for key in resources[0]} if resources else {}
        summary[mode] = {"successful": len(passed), "attempted": len(results),
                         "resource_medians": resource_medians, **metrics}
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--app", choices=["notepad", "wordpad"], default="notepad")
    parser.add_argument("--ram", type=int, choices=[64, 128, 192, 256, 512], default=192)
    parser.add_argument("--repetitions", type=int, default=5)
    parser.add_argument("--qemu", default="qemu-system-i386")
    parser.add_argument("--strace", action="store_true",
                        help="diagnostic syscall counts for a cold cycle, excluded from timing summaries")
    parser.add_argument("--initialize", action="store_true",
                        help="write the prefix to an explicitly staged control.raw copy")
    args = parser.parse_args()
    if args.repetitions < 1:
        parser.error("--repetitions must be positive")
    if args.initialize and args.strace:
        parser.error("--initialize and --strace are separate experiments")
    if args.initialize and args.image.resolve().name != "control.raw":
        parser.error("initialization requires a disposable copy named control.raw")
    args.out.mkdir(parents=True)
    repetitions = 1 if args.initialize else args.repetitions
    results = []
    for attempt in range(1, repetitions + 1):
        results.append(benchmark(args, args.out / f"r{attempt:02d}"))
        if not (args.initialize or args.strace):
            summary = {"planned_repetitions": repetitions, "modes": summarize(results)}
            (args.out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    return 0 if all(r["result"] == "PASS" for r in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
