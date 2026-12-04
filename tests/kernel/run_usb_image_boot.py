#!/usr/bin/env python3
"""Boot an existing USB image read-only through a disposable QEMU snapshot."""
import argparse
import hashlib
import json
import subprocess
import time
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as src:
        for block in iter(lambda: src.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--image', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--ram', type=int, default=256)
    parser.add_argument('--timeout', type=int, default=180)
    args = parser.parse_args()
    image = args.image.resolve(strict=True)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    serial = out / 'boot.log'
    before = sha256(image)
    command = ['qemu-system-i386', '-accel', 'tcg', '-cpu', 'pentium3',
               '-smp', '1', '-m', str(args.ram), '-snapshot',
               '-drive', f'file={image},format=raw,if=none,id=osdisk',
               '-device', 'piix3-usb-uhci,id=usb',
               '-device', 'usb-storage,bus=usb.0,drive=osdisk,bootindex=1',
               '-vga', 'std', '-display', 'none', '-serial', f'file:{serial}',
               '-monitor', 'none', '-nic', 'none', '-no-reboot', '-no-shutdown']
    (out / 'command.json').write_text(json.dumps(command, indent=2) + '\n')
    started = time.monotonic()
    status = 'timeout'
    with (out / 'qemu.log').open('w') as qemu_log:
        proc = subprocess.Popen(command, stdout=qemu_log, stderr=qemu_log)
        try:
            while time.monotonic() - started < args.timeout:
                log = serial.read_text(errors='replace') if serial.exists() else ''
                if '[PANIC]' in log or 'PAGE FAULT' in log:
                    status = 'guest-fault'
                    break
                if '[BKBOOT] VISION ONLINE' in log and '[RAM:IDLE]' in log:
                    status = 'desktop-idle'
                    break
                if proc.poll() is not None:
                    status = 'qemu-exited'
                    break
                time.sleep(.5)
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)
    after = sha256(image)
    result = {'status': status, 'image_sha256_before': before,
              'image_sha256_after': after, 'image_unchanged': before == after,
              'elapsed_host_seconds': round(time.monotonic() - started, 3),
              'scope': 'UHCI emulation to desktop idle; no Wine or clean shutdown test'}
    (out / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))
    if status != 'desktop-idle' or before != after:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
