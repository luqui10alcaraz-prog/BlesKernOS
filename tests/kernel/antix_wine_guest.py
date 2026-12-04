#!/usr/bin/env python3
"""Serial worker for the disposable antiX Wine comparison disk."""

from collections import Counter
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from Xlib import X, display, error


ENV = {**os.environ, "DISPLAY": ":0", "WINEDEBUG": "-all",
       "WINEPREFIX": str(Path.home() / ".wine-bk-benchmark"), "WINEARCH": "win32"}
TOKEN = "BlesKernOS startup input 2468"
TARGETS = {
    "notepad": (r"(^| - )Notepad$", "windows/system32/notepad.exe", "80"),
    "wordpad": (r"(^| - )WordPad$", "Program Files/Windows NT/Accessories/wordpad.exe", "160"),
}


def emit(event, **fields):
    print(json.dumps({"event": event, "guest_ns": time.monotonic_ns(), **fields}), flush=True)


def run(*args, **options):
    return subprocess.run(args, env=ENV, timeout=options.pop("timeout", 20), **options)


def output(*args):
    return run(*args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True).stdout


def wait_for(probe, label, timeout=45):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = probe()
        if value:
            return value
        time.sleep(0.08)
    raise TimeoutError(label)


def window(connection, title):
    root = connection.screen().root
    clients = root.get_full_property(connection.intern_atom("_NET_CLIENT_LIST"), X.AnyPropertyType)
    if clients is None:
        return None
    for window_id in reversed(clients.value):
        client = connection.create_resource_object("window", int(window_id))
        try:
            name = client.get_wm_name() or ""
            if re.search(title, name, re.IGNORECASE) and client.get_attributes().map_state == X.IsViewable:
                return str(window_id)
        except error.BadWindow:
            continue
    return None


def wine_processes():
    processes = {}
    for entry in Path("/proc").iterdir():
        if not entry.name.isdecimal():
            continue
        try:
            stat = (entry / "stat").read_text()
        except (FileNotFoundError, ProcessLookupError, PermissionError):
            continue
        name = stat.split("(", 1)[1].rsplit(")", 1)[0]
        if name.startswith("wine") or name.lower().endswith(".exe"):
            fields = stat.rsplit(")", 1)[1].split()
            processes[entry.name] = {
                "comm": name, "minflt": int(fields[7]), "majflt": int(fields[9]),
                "utime": int(fields[11]), "stime": int(fields[12]),
                "threads": int(fields[17]), "rss_pages": int(fields[21]),
            }
    return processes


def resources():
    return {
        "meminfo": Path("/proc/meminfo").read_text(),
        "vmstat": Path("/proc/vmstat").read_text(),
        "stat": Path("/proc/stat").read_text(),
        "diskstats": Path("/proc/diskstats").read_text(),
        "wine_processes": wine_processes(),
    }


def mark(stage, app, mode, start):
    observed = time.monotonic_ns()
    emit(stage, app=app, mode=mode, launch_ns=start, observed_ns=observed,
         resources=resources())


def summarize_trace(path, launch_ns, window_ns):
    calls = Counter()
    call = re.compile(r"^\s*\d+\s+(\d+)\.(\d+)\s+(\w+)\(")
    with path.open(errors="replace") as stream:
        for line in stream:
            match = call.match(line)
            if match:
                seconds, fraction, name = match.groups()
                timestamp = int(seconds) * 10**9 + int(fraction.ljust(9, "0"))
                if launch_ns <= timestamp <= window_ns:
                    calls[name] += 1
    if not calls:
        raise RuntimeError("strace did not record syscalls between launch and window")
    return dict(calls.most_common())


def measure(connection, app, mode, trace=None):
    file = Path(f"/tmp/bk-wine-{app}-{mode}.rtf" if app == "wordpad"
                else f"/tmp/bk-wine-{app}-{mode}.txt")
    file.unlink(missing_ok=True)
    before = resources()
    server = any(p["comm"].startswith("wineserver") for p in before["wine_processes"].values())
    if server != (mode == "live"):
        raise RuntimeError(f"unexpected wineserver state for {mode}: {before['wine_processes']}")
    emit("before", app=app, mode=mode, resources=before)
    title, executable, editor_y = TARGETS[app]
    target_path = Path(ENV["WINEPREFIX"]) / "drive_c" / executable
    if not target_path.is_file():
        raise FileNotFoundError(target_path)
    with Path(f"/tmp/bk-wine-{mode}.log").open("w") as log:
        command = ["wine", str(target_path)]
        if trace:
            command = ["strace", "-D", "-f", "-ttt", "-T", "-qq", "-s", "0",
                       "-o", str(trace), "--", *command]
        start = time.monotonic_ns()
        launch_ns = time.time_ns()
        process = subprocess.Popen(command, env=ENV, stdout=log, stderr=log)
        try:
            target = wait_for(lambda: window(connection, title), f"{app} mapped window", 150)
            window_ns = time.time_ns()
            mark("window", app, mode, start)
            run("xdotool", "windowraise", target, "windowfocus", target, check=True)
            run("xdotool", "mousemove", "--window", target, "85", editor_y, "click", "1", check=True)
            run("xdotool", "type", "--clearmodifiers", "--delay", "20", TOKEN, check=True)
            # Click File, then use its Save accelerator. A dialog requires the mouse
            # click to open the menu and the keyboard to invoke its selected action.
            run("xdotool", "mousemove", "--window", target, "16", "10",
                "click", "1", check=True)
            time.sleep(0.5)
            run("xdotool", "key", "s", check=True)
            dialog = wait_for(lambda: window(connection, "^Save As$"), "Save As after File menu input")
            mark("input", app, mode, start)
            run("xdotool", "windowraise", dialog, "windowfocus", dialog, check=True)
            run("xdotool", "key", "ctrl+a", check=True)
            run("xdotool", "type", "--delay", "1", "Z:" + str(file).replace("/", "\\"), check=True)
            run("xdotool", "key", "Return", check=True)
            wait_for(lambda: file.exists() and TOKEN.encode() in file.read_bytes(),
                     "saved document with typed characters")
            run("xdotool", "windowraise", target, "windowfocus", target, "key", "alt+F4", check=True)
            status = process.wait(timeout=30)
            if status:
                raise RuntimeError(f"{app} exited with status {status}")
        except Exception:
            log.flush()
            emit("wine-log", text=Path(log.name).read_text(errors="replace")[-4000:])
            raise
    mark("closed", app, mode, start)
    return launch_ns, window_ns


def main():
    wait_for(lambda: run("xprop", "-root", "_NET_SUPPORTING_WM_CHECK",
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0,
             "X desktop", 180)
    wait_for(lambda: "window id" in output("xprop", "-root", "_NET_SUPPORTING_WM_CHECK"),
             "window manager", 90)
    run("xrandr", "-s", "800x600", check=True)
    time.sleep(4)
    emit("ready")
    request = json.loads(sys.stdin.readline())
    if request.get("initialize") is True:
        run("wineboot", "-u", timeout=240, check=True)
        run("wineserver", "-k")
        run("wineserver", "-w", timeout=120, check=True)
        if not (Path(ENV["WINEPREFIX"]) / "system.reg").is_file():
            raise RuntimeError("Wine failed to initialize the 32-bit prefix")
        emit("done", version=output("wine", "--version").strip())
        return
    app = request["app"]
    if app not in TARGETS:
        raise ValueError(app)
    if not (Path(ENV["WINEPREFIX"]) / "system.reg").is_file():
        raise RuntimeError("stage the initialized Wine prefix before benchmarking")
    emit("swap", table=Path("/proc/swaps").read_text())
    connection = display.Display(ENV["DISPLAY"])
    try:
        trace = Path("/tmp/bk-wine-startup.strace") if request.get("strace") else None
        launch_ns, window_ns = measure(connection, app, "cold", trace)
        run("wineserver", "-k")
        run("wineserver", "-w", timeout=120, check=True)
        if trace:
            emit("trace", calls=summarize_trace(trace, launch_ns, window_ns))
            emit("done")
            return
        measure(connection, app, "cached")
        run("wineserver", "-k")
        run("wineserver", "-w", timeout=120, check=True)
        # Debian's command wrapper supplies -p0. Start the i386 server
        # directly before the live condition so it persists without clients.
        warmup_start = time.monotonic_ns()
        run("/usr/lib/wine/wineserver32", "-p", check=True)
        run("wine", "cmd.exe", "/c", "exit", timeout=150, check=True)
        emit("warmup", elapsed_ns=time.monotonic_ns() - warmup_start, resources=resources())
        measure(connection, app, "live")
    finally:
        connection.close()
    emit("done")


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        emit("failure", error=f"{type(error).__name__}: {error}", resources=resources())
        raise
