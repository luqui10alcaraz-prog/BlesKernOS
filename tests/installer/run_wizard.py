#!/usr/bin/env python3
"""Drive graphical setup in QEMU using a disposable clone of the CD bootstrap."""
import argparse
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import time


def until(condition, timeout, label):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        value = condition()
        if value:
            return value
        time.sleep(.25)
    raise TimeoutError(label)


def process_cpu_seconds(pid):
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(") ", 1)[1].split()
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")


def screenshot_pixels(path):
    with path.open("rb") as image:
        if image.readline().strip() != b"P6":
            raise ValueError(f"Bad screenshot {path}")
        width, height = map(int, image.readline().split())
        image.readline()
        return width, height, image.read()


def client_geometry(path):
    width, height, pixels = screenshot_pixels(path)
    if width < 640 or height < 480:
        raise RuntimeError(f"Unsupported screen {width}x{height}")
    for row in range(height // 2):
        start = row * width * 3
        line = pixels[start:start + width * 3]
        for gold in (bytes((224, 184, 76)), bytes((204, 204, 51))):
            first = line.find(gold * 450)
            if first >= 0 and first % 3 == 0:
                break
        else:
            continue
        x = first // 3
        end = x + 450
        while end < width and line[end * 3:end * 3 + 3] == gold:
            end += 1
        y = row - 50
        for lower in range(row + 210, height):
            offset = 3 * (lower * width + x + 2)
            if pixels[offset:offset + 3] == bytes((128, 128, 128)):
                return x, y, end - x, lower - y + 44
    raise RuntimeError("Wizard header and footer could not be located")


def expect_step(path, x, y, step):
    width, _, pixels = screenshot_pixels(path)
    row = y + 52 + 37 + step * 24 + 4
    pos = 3 * (row * width + x + 10)
    r, g, b = pixels[pos:pos + 3]
    if r != 0 or g < 100 or g != b:
        raise RuntimeError(f"Active step {step} is absent in {path}")


def active_step(path, x, y, step):
    try:
        expect_step(path, x, y, step)
        return True
    except RuntimeError:
        return False


def lan_queries(path, expected_ip, workgroup, sharing):
    data = path.read_bytes()
    orders = {b"\xd4\xc3\xb2\xa1": "<", b"\xa1\xb2\xc3\xd4": ">"}
    order = orders[data[:4]]
    packets = 0
    offset = 24
    while offset + 16 <= len(data):
        length = struct.unpack_from(order + "I", data, offset + 8)[0]
        frame = data[offset + 16:offset + 16 + length]
        offset += 16 + length
        if len(frame) < 68 or frame[12:14] != b"\x08\x00" or frame[23] != 17:
            continue
        udp = 14 + 4 * (frame[14] & 15)
        if struct.unpack_from("!H", frame, udp + 2)[0] != 37291:
            continue
        packet = frame[udp + 8:]
        if (len(packet) >= 26 and packet.startswith(b"BKLN\x01\x00\x01") and
                packet[14:18] == socket.inet_aton(expected_ip) and
                packet[26:26 + packet[22]] == b"BLES-PC" and
                packet[26 + packet[22]:26 + packet[22] + packet[23]] == workgroup.encode() and
                (not sharing or int.from_bytes(packet[18:22], "big") & 1)):
            packets += 1
    return packets


class Monitor:
    def __init__(self, sock):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(30)
        self.sock.connect(str(sock))
        self.stream = self.sock.makefile("rwb", buffering=0)
        self.stream.readline()
        self.command("qmp_capabilities")
        self.pointer = (0, 0)

    def command(self, name, **arguments):
        self.stream.write((json.dumps({"execute": name, "arguments": arguments}) + "\n").encode())
        while line := self.stream.readline():
            reply = json.loads(line)
            if "error" in reply:
                raise RuntimeError(reply["error"])
            if "return" in reply:
                return reply["return"]
        raise EOFError(name)

    def hmp(self, command):
        return self.command("human-monitor-command", **{"command-line": command})

    def home_pointer(self):
        for _ in range(24):
            self.hmp("mouse_move -45 -45")
            time.sleep(.015)
        self.pointer = (0, 0)

    def click(self, x, y):
        px, py = self.pointer
        while (px, py) != (x, y):
            dx = max(-40, min(40, x - px))
            dy = max(-40, min(40, y - py))
            self.hmp(f"mouse_move {dx} {dy}")
            px, py = px + dx, py + dy
            time.sleep(.02)
        self.pointer = px, py
        self.hmp("mouse_button 1")
        time.sleep(.12)
        self.hmp("mouse_button 0")
        time.sleep(.65)

    def type(self, value):
        self.hmp("sendkey end")
        for _ in range(32):
            self.hmp("sendkey backspace")
            time.sleep(.05)
        for char in value:
            keys = {".": "dot", "-": "minus", ":": "shift-semicolon"}
            self.hmp("sendkey " + keys.get(char, char))
            time.sleep(.08)

    def screen(self, directory, name):
        path = directory / (name + ".ppm")
        self.command("screendump", filename=str(path))
        return path

    def rtc_date(self):
        path = []
        for line in self.hmp("info qom-tree").splitlines():
            if not line.lstrip().startswith("/"):
                continue
            level = (len(line) - len(line.lstrip())) // 2
            name, kind = line.strip().rsplit(" (", 1)
            path[level:] = [name]
            if kind == "mc146818rtc)":
                return self.command("qom-get", path="".join(path), property="date")
        raise RuntimeError("QEMU RTC object not found")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--disk", required=True, type=Path)
    p.add_argument("--iso", type=Path)
    p.add_argument("--out", required=True, type=Path)
    p.add_argument("--ram", type=int, default=128)
    p.add_argument("--stage2", type=Path, help="use an alternate 4096-byte Stage 2 on the disposable disk")
    p.add_argument("--timeout", type=int, default=10800)
    p.add_argument("--profile", choices=("minimal", "typical", "complete", "custom"), default="typical")
    p.add_argument("--network", choices=("dhcp", "static", "off"), default="dhcp")
    p.add_argument("--action", choices=("walk", "install", "cancel", "missing-media"), default="install")
    p.add_argument("--adjust-clock", action="store_true")
    p.add_argument("--workgroup", default="WORKGROUP")
    p.add_argument("--share", choices=("off", "read", "write"), default="off")
    args = p.parse_args()
    if args.action != "missing-media" and not args.iso:
        p.error("--iso required except for --action missing-media")

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    disk = out / "installed-disk.img"
    subprocess.run(["cp", "--reflink=auto", "--sparse=always", str(args.disk.resolve(strict=True)), str(disk)],
                   check=True)
    if args.stage2:
        stage2 = args.stage2.read_bytes()
        if len(stage2) != 4096:
            raise ValueError("Stage 2 must be 4096 bytes")
        with disk.open("r+b") as boot_disk:
            boot_disk.seek(512)
            boot_disk.write(stage2)
    sock = Path("/tmp") / f"bles-wizard-{os.getpid()}.sock"
    serial = out / "serial.log"
    command = [
        "qemu-system-i386", "-accel", "tcg", "-cpu", "pentium3", "-smp", "1",
        "-m", str(args.ram), "-display", "none", "-vga", "std", "-boot", "c",
        "-drive", f"file={disk},format=raw,if=ide,index=0",
        "-netdev", "user,id=lan", "-device", "e1000,netdev=lan", "-rtc", "base=utc",
        "-object", f"filter-dump,id=lan-capture,netdev=lan,file={out / 'lan.pcap'}",
        "-serial", f"file:{serial}", "-qmp", f"unix:{sock},server=on,wait=off",
        "-no-shutdown",
    ]
    if args.iso and args.action != "missing-media":
        command += ["-drive", f"file={args.iso.resolve(strict=True)},format=raw,if=ide,index=2,media=cdrom,readonly=on"]
    (out / "command.json").write_text(json.dumps(command, indent=2) + "\n")

    started = time.monotonic()
    serial_cursor = 0
    with (out / "qemu.log").open("w") as log:
        guest = subprocess.Popen(command, stdout=log, stderr=log)

        def guest_log(title):
            if guest.poll() is not None:
                raise RuntimeError(f"Guest exited while waiting for {title}")
            text = serial.read_text(errors="replace")[serial_cursor:] if serial.exists() else ""
            if "[PANIC]" in text:
                raise RuntimeError(f"Guest panic while waiting for {title}")
            return text

        monitor = None
        try:
            until(sock.exists, 30, "QMP socket")
            monitor = Monitor(sock)
            until(lambda: "[SETUP] Asistente grafico iniciado" in guest_log("SETUP"), 240, "SETUP")
            time.sleep(5)
            screen = monitor.screen(out, "01-bienvenida")
            x, y, cw, ch = client_geometry(screen)
            expect_step(screen, x, y, 0)
            monitor.home_pointer()

            def next_page(name, step=None):
                monitor.click(x + cw - 180, y + ch - 25)
                screen = monitor.screen(out, name)
                if step is not None:
                    expect_step(screen, x, y, step)

            if args.action == "cancel":
                monitor.click(x + cw - 72, y + ch - 25)
                monitor.screen(out, "02-confirmar-cancelacion")
                monitor.click(x + cw - 72, y + ch - 25)
                until(lambda: monitor.command("query-status")["status"] == "shutdown", 45, "clean shutdown")
                result = {"outcome": "cancelled_before_extraction"}
            else:
                next_page("02-licencia", 1)
                monitor.click(x + 168, y + 308)
                next_page("03-identidad", 2)
                next_page("04-regional", 3)
                if args.adjust_clock:
                    right = x + cw - 220
                    monitor.click(right + 10, y + 287)
                    monitor.click(right + 30, y + 262)
                    monitor.type("2027-03-14")
                    monitor.click(right + 145, y + 262)
                    monitor.type("12:10:00")
                    monitor.click(right + 140, y + 163)
                    monitor.click(x + 170, y + 323)
                    monitor.screen(out, "04-reloj-ajustado")
                next_page("05-componentes", 4)
                profile = ("minimal", "typical", "complete", "custom").index(args.profile)
                monitor.click(x + 162 + profile % 2 * 189, y + 132 + profile // 2 * 25)
                if args.profile == "custom":
                    monitor.click(x + 166, y + 226)
                monitor.screen(out, "05-seleccion")
                next_page("06-red", 5)
                if args.network == "off":
                    monitor.click(x + 166, y + 136)
                elif args.network == "static":
                    monitor.click(x + cw - 80, y + 128)
                    monitor.click(x + 166, y + 160)
                    for i, value in enumerate(("10.0.2.42", "255.255.255.0", "10.0.2.2", "10.0.2.3", "0.0.0.0")):
                        monitor.click(x + 315, y + (186 + i * 20))
                        monitor.type(value)
                    monitor.click(x + cw - 80, y + 128)
                if args.workgroup != "WORKGROUP":
                    monitor.click(x + 350, y + 189)
                    monitor.type(args.workgroup)
                if args.share != "off":
                    monitor.click(x + 167, y + 268)
                    if args.share == "write":
                        monitor.click(x + 167, y + 318)
                monitor.screen(out, "06-red-elegida")
                next_page("08-resumen", 6)
                if args.action == "walk":
                    monitor.click(x + cw - 288, y + ch - 25)
                    previous = monitor.screen(out, "08-atras")
                    expect_step(previous, x, y, 5)
                    next_page("08-resumen-restaurado", 6)
                    result = {"outcome": "walked_reversible_summary"}
                else:
                    next_page("09-instalando")
                    if args.action == "missing-media":
                        until(lambda: "[SETUP:APP] error: Inserte el CD" in guest_log("missing media"),
                              30, "missing CD error")
                        time.sleep(1)
                        screen = monitor.screen(out, "10-cd-ausente")
                        expect_step(screen, x, y, 7)
                        if "[SETUP:BKL3] extract request" in guest_log("missing media"):
                            raise RuntimeError("Extraction started without the required CD")
                        monitor.click(x + cw - 288, y + ch - 25)
                        monitor.click(x + cw - 72, y + ch - 25)
                        monitor.click(x + cw - 72, y + ch - 25)
                        until(lambda: monitor.command("query-status")["status"] == "shutdown",
                              45, "clean shutdown after missing CD")
                        result = {"outcome": "missing_media"}
                    else:
                        until(lambda: "[SETUP:BKL3] extract request" in guest_log("package start"),
                              45, "package extraction started")
                        extract_started = time.monotonic()
                        extract_cpu_start = process_cpu_seconds(guest.pid)
                        until(lambda: active_step(monitor.screen(out, "09-extraccion"), x, y,
                                                  7),
                              30, "visible extraction page")
                        until(lambda: "[SETUP:APP] installation complete; worker done" in guest_log("extraction"),
                              args.timeout, "packages and finalization")
                        elapsed = time.monotonic() - started
                        extraction_seconds = time.monotonic() - extract_started
                        extraction_cpu_seconds = process_cpu_seconds(guest.pid) - extract_cpu_start
                        time.sleep(3)
                        monitor.screen(out, "10-completo")
                        serial_cursor = len(serial.read_text(errors="replace"))
                        next_page("11-reinicio")
                        until(lambda: "[BKBOOT] DESKTOP RELEASED" in guest_log("installed boot"),
                              300, "installed desktop")
                        if "[SETUP] START.INI solicita" in guest_log("installed boot"):
                            raise RuntimeError("Guest returned to the installation wizard")
                        if args.network == "off":
                            marker = "[NET] Configuracion automatica desactivada"
                        else:
                            marker = "[NET] Configuracion IPv4="
                            if args.network == "static":
                                marker += "10.0.2.42"
                        until(lambda: marker in guest_log("IP configuration"), 60, marker)
                        rtc = monitor.rtc_date() if args.adjust_clock else None
                        if rtc and (rtc["tm_year"], rtc["tm_mon"], rtc["tm_mday"], rtc["tm_hour"]) != (127, 2, 14, 15):
                            raise RuntimeError(f"Unexpected RTC after reboot: {rtc}")
                        if args.network != "off":
                            address = "10.0.2.42" if args.network == "static" else "10.0.2.15"
                            queries = until(lambda: lan_queries(out / "lan.pcap", address, args.workgroup, args.share != "off"),
                                            60, "LAN discovery query from installed identity")
                        else:
                            queries = 0
                        time.sleep(3)
                        screen = monitor.screen(out, "12-escritorio")
                        width, height, _ = screenshot_pixels(screen)
                        monitor.home_pointer()
                        monitor.click(width // 2, height - 25)
                        monitor.screen(out, "13-menu-apagar")
                        monitor.click(width // 2, height - 74)
                        until(lambda: monitor.command("query-status")["status"] == "shutdown",
                              45, "installed OS powered off")
                        result = {"outcome": "installed_boot_and_shutdown",
                                  "seconds_to_completion": round(elapsed, 3),
                                  "seconds_extraction_and_finalization": round(extraction_seconds, 3),
                                  "qemu_cpu_seconds_during_extraction": round(extraction_cpu_seconds, 3),
                                  "lan_queries": queries, "rtc_after_reboot": rtc}
            (out / "result.json").write_text(json.dumps({**vars(args), **result}, default=str, indent=2) + "\n")
        finally:
            if monitor:
                try:
                    monitor.command("quit")
                except (OSError, EOFError):
                    pass
            if guest.poll() is None:
                try:
                    guest.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    guest.terminate()
                    guest.wait(timeout=15)
            sock.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
