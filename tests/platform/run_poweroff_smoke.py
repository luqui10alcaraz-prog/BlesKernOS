#!/usr/bin/env python3
"""Test guest ACPI S5 through the user API on a disposable disk-image copy."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from bfs4_update import Editor

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--image', required=True, type=Path)
parser.add_argument('--out', required=True, type=Path)
parser.add_argument('--machine', default='pc', choices=['pc', 'q35'])
parser.add_argument('--accel', default='tcg')
parser.add_argument('--cpu', default='pentium3')
parser.add_argument('--no-acpi', action='store_true', help='expect a clean fallback halt with no guessed ports')
parser.add_argument('--gui', action='store_true', help='click the real Vision menu instead of running the API fixture')
parser.add_argument('--vision-object', type=Path, help='optional isolated rebuilt Vision object to install in the test copy')
parser.add_argument('--timeout', default=150, type=int)
args = parser.parse_args()
if args.gui and args.no_acpi:
    parser.error('--gui and --no-acpi are separate test cases')
output = args.out.resolve()
output.mkdir(parents=True, exist_ok=True)
original = args.image.resolve()
image = output / 'shutdown-test.img'
if image == original:
    raise ValueError('test output must differ from the source image')
def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()
before = digest(original)
subprocess.run(['cp', '--reflink=auto', str(original), str(image)], check=True)
program = output / 'poweroff_smoke.o'
if not args.gui:
    subprocess.run(['gcc', '-m32', '-march=pentium3', '-mfpmath=387', '-mno-sse', '-mno-sse2',
                '-ffreestanding', '-fno-builtin', '-nostdlib', '-nostdinc', '-Os', '-fno-pic',
                '-fno-pie', '-fno-stack-protector', '-I' + str(ROOT), '-I' + str(ROOT / 'kernel/libc/include'),
                    '-c', str(ROOT / 'tests/userland/poweroff_smoke.c'), '-o', str(program)], check=True)
editor = Editor(image)
if args.vision_object:
    editor.update('/SYSTEM/SERVICES/VISION.BEX', args.vision_object.read_bytes())
if args.gui:
    editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI', b'')
else:
    editor.update('/SYSTEM/PROGRAMS/POWERTEST.BEX', program.read_bytes())
    editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
                  b'4|1|1|10|0|1|3000|Shutdown test|/SYSTEM/PROGRAMS/POWERTEST.BEX||ACPI S5 test\n')
editor.finish()
serial = output / 'serial.log'
serial.unlink(missing_ok=True)
command = ['qemu-system-i386', '-machine', args.machine, '-accel', args.accel, '-cpu', args.cpu,
           '-smp', '1', '-m', '256', '-drive', f'file={image},format=raw,if=ide', '-snapshot',
           '-vga', 'std', '-display', 'none', '-serial', f'file:{serial}', '-nic', 'none', '-no-reboot']
if args.no_acpi:
    command += ['-no-acpi']
qmp_path = Path('/tmp/bk-poweroff-' + str(os.getpid()) + '.sock')
connection = stream = None
if args.gui:
    qmp_path.unlink(missing_ok=True)
    command += ['-qmp', f'unix:{qmp_path},server=on,wait=off', '-no-shutdown']
with (output / 'qemu.log').open('w') as error:
    process = subprocess.Popen(command, stderr=error)
    try:
        deadline = time.monotonic() + args.timeout
        clean_fallback = False
        gui_shutdown = False
        if args.gui:
            from PIL import Image, ImageChops
            while time.monotonic() < deadline:
                log = serial.read_text(errors='replace') if serial.exists() else ''
                if 'DESKTOP RELEASED' in log:
                    break
                assert process.poll() is None, 'QEMU exited before desktop'
                time.sleep(0.2)
            assert 'DESKTOP RELEASED' in log
            connection = socket.socket(socket.AF_UNIX)
            connection.settimeout(10)
            connection.connect(str(qmp_path))
            stream = connection.makefile('rwb', buffering=0)
            stream.readline()

            def qmp(name, arguments=None):
                stream.write((json.dumps({'execute': name, 'arguments': arguments or {}}) + '\n').encode())
                while True:
                    line = stream.readline()
                    if not line:
                        raise RuntimeError('QMP disconnected')
                    response = json.loads(line)
                    if 'error' in response:
                        raise RuntimeError(response)
                    if 'return' in response:
                        return response['return']

            def hmp(text):
                return qmp('human-monitor-command', {'command-line': text})

            def shot(name):
                path = output / (name + '.ppm')
                qmp('screendump', {'filename': str(path)})
                with Image.open(path) as original_shot:
                    result = original_shot.convert('RGB')
                    result.save(path.with_suffix('.png'))
                path.unlink()
                return result

            position = [0, 0]

            def click(x, y):
                while position != [x, y]:
                    dx = max(-35, min(35, x - position[0]))
                    dy = max(-35, min(35, y - position[1]))
                    hmp(f'mouse_move {dx} {dy}')
                    position[0] += dx
                    position[1] += dy
                    time.sleep(0.04)
                time.sleep(0.2)
                hmp('mouse_button 1')
                time.sleep(0.15)
                hmp('mouse_button 0')
                time.sleep(0.5)

            qmp('qmp_capabilities')
            time.sleep(1)
            desktop = shot('desktop')
            width, height = desktop.size
            for _ in range(45):
                hmp('mouse_move -40 -40')
                time.sleep(0.025)
            # Centered CDE deskbar uses a 620x52 design in all desktop sizes.
            # These are the Start button and last menu row centers.
            click(width // 2 + 2, height - 26)
            opened = shot('shutdown-menu')
            assert ImageChops.difference(desktop, opened).crop(
                (max(0, width // 2 - 110), max(0, height - 350),
                 min(width, width // 2 + 110), height - 60)).getbbox(), 'Start menu did not open'
            click(width // 2 + 2, height - 73)
            while time.monotonic() < deadline:
                if qmp('query-status').get('status') == 'shutdown':
                    gui_shutdown = True
                    break
                time.sleep(0.2)
        while time.monotonic() < deadline and process.poll() is None and not gui_shutdown:
            log = serial.read_text(errors='replace') if serial.exists() else ''
            if args.no_acpi and '[POWER] No se pudo solicitar ACPI S5' in log:
                clean_fallback = True
                break
            time.sleep(0.2)
        log = serial.read_text(errors='replace') if serial.exists() else ''
        if not args.gui:
            assert '[POWEROFFTEST] requesting shutdown through Ring 3 API' in log, 'fixture did not run'
        assert '[TASK] excepcion' not in log and '[PANIC]' not in log, 'guest exception'
        assert '[POWEROFFTEST] FAIL' not in log, 'shutdown returned to user mode'
        if args.no_acpi:
            assert clean_fallback and process.poll() is None, 'expected a clean halt without ACPI'
        else:
            assert '[POWER] ACPI S5 PM1a=' in log, 'ACPI S5 was not requested'
            assert gui_shutdown if args.gui else process.poll() == 0, 'guest did not shut QEMU down successfully'
        assert digest(original) == before, 'source image changed'
        result = {'passed': True, 'machine': args.machine, 'cpu': args.cpu, 'ram_mib': 256,
                  'no_acpi': args.no_acpi, 'source_sha256': before, 'source_unchanged': True,
                  'acpi_s5_powered_off': not args.no_acpi, 'fallback_halted': clean_fallback,
                  'request_path': 'Vision menu' if args.gui else 'Ring 3 API fixture'}
        (output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        print(json.dumps(result), flush=True)
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)
        if stream:
            stream.close()
        if connection:
            connection.close()
        qmp_path.unlink(missing_ok=True)
        image.unlink(missing_ok=True)
