#!/usr/bin/env python3
"""Boot an existing validation image without modifying it."""
import argparse
from pathlib import Path
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument("image", type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
out = root / "tests/lan/evidence/image-boot"
out.mkdir(parents=True, exist_ok=True)
serial = out / "serial.log"
serial.unlink(missing_ok=True)
with (out / "qemu.log").open("w") as error:
    proc = subprocess.Popen([
        "qemu-system-i386", "-accel", "tcg", "-m", "128", "-smp", "1",
        "-snapshot", "-drive", f"file={args.image.resolve()},format=raw,if=ide",
        "-vga", "std", "-display", "none", "-serial", f"file:{serial}",
        "-netdev", "user,id=net", "-device", "rtl8139,netdev=net", "-no-shutdown",
    ], stdout=error, stderr=error)
    try:
        deadline = time.monotonic() + 120
        while time.monotonic() < deadline:
            text = serial.read_text(errors="replace") if serial.exists() else ""
            if "[PANIC]" in text or "PAGE FAULT" in text:
                raise RuntimeError("kernel failure during boot")
            if "[BKBOOT] DESKTOP RELEASED" in text:
                print("Validation image boot to Vision desktop: PASS")
                break
            if proc.poll() is not None:
                raise RuntimeError("QEMU exited before desktop")
            time.sleep(1)
        else:
            raise TimeoutError("Vision desktop did not start")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
