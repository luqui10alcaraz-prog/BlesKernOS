#!/usr/bin/env python3
"""Compare native and Wine memory states on isolated, identically configured guests."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

from wine_dll_profile import capture, load_layout

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from bfs4_update import Editor
from lbs_kernel import install_kernel

STARTUP = (b'4|1|1|10|0|1|30000|Memory audit|/SYSTEM/PROGRAMS/MEMORY2.BEX||'
           b'Memory audit fixture\n')
SCREENSAVER = b'enabled=0\ntimeout=3600\npath=/SYSTEM/SCREENS/SSPIPES.SCV\n'
WINE_MODES = ('notepad', 'wordpad', 'warmup')


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def stage(base, kernel, directory, launcher, fixtures, modes, vision):
    images = {}
    for mode in modes:
        image = directory / (mode + '.img')
        subprocess.run(['cp', '--reflink=auto', '--sparse=always', base, image], check=True)
        install_kernel(image, kernel)
        editor = Editor(image, timestamp=1795953600)
        try:
            editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI', SCREENSAVER)
            editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI', STARTUP if mode in WINE_MODES else b'')
            if vision is not None and mode != 'terminal':
                editor.update('/SYSTEM/SERVICES/VISION.BEX', vision.read_bytes())
            if mode == 'terminal':
                editor.update('/SYSTEM/USER/CONFIG/RECOVERY.NEXT', b'audit\n')
            elif mode in WINE_MODES:
                editor.update('/SYSTEM/PROGRAMS/MEMORY2.BEX', (fixtures / (mode + '.o')).read_bytes())
                editor.update('/WINEGATE/bin/wine-launch.ELF', launcher.read_bytes())
            editor.finish()
        finally:
            editor.fd.close()
        images[mode] = image
    return images


def measure(mode, image, out, ram, kernel, timeout):
    out.mkdir()
    _, symbol = load_layout(out, kernel)
    tick_address = symbol('kernel_ticks')[0]
    with tempfile.TemporaryDirectory(prefix='bk-mem2-') as temporary:
        tmp = Path(temporary)
        endpoint = tmp / 'qmp.sock'
        serial = out / 'boot.log'
        argv = ['qemu-system-i386', '-accel', 'tcg,thread=single', '-cpu', 'pentium3',
                '-smp', '1', '-m', str(ram), '-drive', f'file={image},format=raw,if=ide',
                '-snapshot', '-vga', 'std', '-display', 'none', '-nic', 'none',
                '-serial', f'file:{serial}', '-qmp', f'unix:{endpoint},server=on,wait=off',
                '-no-reboot', '-no-shutdown']
        (out / 'command.json').write_text(json.dumps(argv, indent=2) + '\n')
        with (out / 'qemu.log').open('w') as log, subprocess.Popen(argv, stdout=log, stderr=log) as vm:
            def wait(predicate, description, duration=timeout):
                end = time.monotonic() + duration
                while time.monotonic() < end:
                    if vm.poll() is not None:
                        raise RuntimeError(f'QEMU exited {vm.returncode}')
                    if value := predicate():
                        return value
                    time.sleep(.25)
                raise TimeoutError(description)

            try:
                wait(endpoint.exists, 'QMP socket', 60)
                with socket.socket(socket.AF_UNIX) as sock:
                    sock.settimeout(90)
                    sock.connect(str(endpoint))
                    with sock.makefile('rwb', buffering=0) as stream:
                        json.loads(stream.readline())

                        def cmd(name, arguments=None):
                            stream.write((json.dumps({'execute': name, 'arguments': arguments or {}}) + '\n').encode())
                            while True:
                                reply = json.loads(stream.readline())
                                if 'error' in reply:
                                    raise RuntimeError(reply['error'])
                                if 'return' in reply:
                                    return reply['return']

                        def marker(pattern):
                            def observe():
                                text = serial.read_text(errors='replace') if serial.exists() else ''
                                if '[PANIC]' in text or '[WINE] application failed' in text or '[MEM2] launch accepted=0' in text:
                                    raise RuntimeError('Guest workload failed. See boot.log.')
                                return re.search(pattern, text)
                            return wait(observe, pattern)

                        def ticks():
                            target = tmp / 'ticks.bin'
                            cmd('pmemsave', {'val': tick_address, 'size': 4, 'filename': str(target)})
                            return struct.unpack('<I', target.read_bytes())[0]

                        def sample(name):
                            before = ticks()
                            result = capture(out, name, ram, kernel, cmd, inspect_contents=True)
                            with (out / 'samples.jsonl').open('a') as ledger:
                                ledger.write(json.dumps({'name': name, 'guest_tick_before_capture': before,
                                                         'guest_tick_after_capture': ticks(),
                                                         'qemu_blockstats': cmd('query-blockstats')}) + '\n')
                            return result

                        def settle(start, guest_ticks=3000):
                            wait(lambda: ((ticks() - start) & 0xffffffff) >= guest_ticks,
                                 f'{guest_ticks} guest timer ticks')

                        cmd('qmp_capabilities')
                        if mode == 'terminal':
                            marker(r'\[RECOVERY\] consola solicitada')
                            settle(ticks(), 300)
                            sample('terminal')
                        else:
                            marker(r'\[BKBOOT\] DESKTOP RELEASED')
                            start = ticks()
                            sample('vision-fresh')
                            settle(start)
                            sample('vision-stable-30s')
                            if mode == 'warmup':
                                marker(r'\[WINE:WARMUP\] mode=core server=0 prime=0')
                                marker(r'warmup-ready')
                                settle(ticks(), 300)
                                sample('wine-initialized')
                            elif mode in ('notepad', 'wordpad'):
                                marker(r'\[WINE:TIME\] first-surface ms=\d+ title=' + mode + r'\.exe')
                                settle(ticks())
                                sample(mode + '-stable-30s')
                                cmd('send-key', {'keys': [{'type': 'qcode', 'data': key}
                                                          for key in ('alt', 'f4')],
                                                 'hold-time': 150})
                                marker(r'\[WINE:DESKTOP\] rootless app status=0')
                                settle(ticks())
                                sample('wine-closed-30s')
            finally:
                if vm.poll() is None:
                    vm.terminate()
                    try:
                        vm.wait(timeout=20)
                    except subprocess.TimeoutExpired:
                        vm.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'kernel', 'out', 'launcher', 'fixtures'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--ram', required=True, nargs='+', type=int)
    parser.add_argument('--modes', nargs='+', choices=('terminal', 'desktop', *WINE_MODES),
                        default=('terminal', *WINE_MODES))
    parser.add_argument('--timeout', type=int, default=240)
    parser.add_argument('--vision', type=Path, help='install the specified Vision service on the disposable copy')
    args = parser.parse_args()
    out, base, kernel = args.out.resolve(), args.base.resolve(), args.kernel.resolve()
    out.mkdir(parents=True)
    base_hash = digest(base)
    (out / 'identity.json').write_text(json.dumps({
        'base': str(base), 'base_sha256': base_hash, 'kernel': str(kernel),
        'kernel_sha256': digest(kernel / 'kernel.bin'),
        'launcher_sha256': digest(args.launcher),
        'vision_override_sha256': digest(args.vision) if args.vision else None,
        'fixture_sha256_by_mode': {mode: digest(args.fixtures / (mode + '.o'))
                                   for mode in args.modes if mode in WINE_MODES},
    }, indent=2) + '\n')
    with tempfile.TemporaryDirectory(prefix='bk-mem2-disks-', dir=out) as staging:
        images = stage(base, kernel, Path(staging), args.launcher, args.fixtures, args.modes, args.vision)
        for ram in args.ram:
            for mode in args.modes:
                run = out / str(ram) / mode
                run.parent.mkdir(exist_ok=True)
                try:
                    measure(mode, images[mode], run, ram, kernel / 'kernel.elf', args.timeout)
                except (OSError, ValueError, RuntimeError, AssertionError, struct.error,
                        subprocess.SubprocessError) as error:
                    (run / 'failure.json').write_text(json.dumps({'error': str(error)}, indent=2) + '\n')
                    print(f'{ram} MiB {mode}: {error}', file=sys.stderr, flush=True)
    assert digest(base) == base_hash


if __name__ == '__main__':
    main()
