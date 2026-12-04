#!/usr/bin/env python3
"""Test terminal capture and export on a disposable BFS4 image in QEMU."""
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from benchmark_desktop_latency import QMP, free_port
from bfs4_update import Editor
from bfs4_journal import START, crc, header, require_checkpoint
from lbs_kernel import install_kernel


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(data)
    return h.hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, required=True)
    p.add_argument('--kernel-dir', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--qemu', default='qemu-system-i386')
    p.add_argument('--wine', action='store_true',
                   help='also run the pre-staged CLASSICBASE fixture and diagnostic launcher')
    p.add_argument('--fixture', type=Path, help='install CLASSICBASE fixture into the copied image')
    p.add_argument('--probe', type=Path, help='install the fixture memory probe')
    p.add_argument('--usb-mbr', type=Path, help='boot a USB image constructed with this MBR')
    p.add_argument('--quiet', action='store_true', help='verify RAM-only capture with COM1 muted')
    p.add_argument('--sample', action='store_true', help='verify that a compact diagnostic sample is exported')
    p.add_argument('--shutdown', action='store_true',
                   help='after export, request guest shutdown and check its BFS4 checkpoint')
    args = p.parse_args()
    if args.quiet and args.wine:
        p.error('--quiet requires a separate Wine observation mechanism')
    source = args.image.resolve(strict=True)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    before = digest(source)
    image = out / 'guest.img'
    shutil.copyfile(source, image)
    install_kernel(image, args.kernel_dir.resolve(strict=True))
    editor = Editor(image)
    try:
        startup = b'4|1|1|10|0|1|1000|Terminal|/SYSTEM/PROGRAMS/SHELL.BEX||Trace test\n'
        if args.wine:
            if args.fixture:
                editor.update('/SYSTEM/PROGRAMS/CLASSICBASE.BEX', args.fixture.read_bytes())
            else:
                editor.find('/SYSTEM/PROGRAMS/CLASSICBASE.BEX')
            if args.probe:
                editor.mkdir('/SYSTEM/TEST')
                editor.update('/SYSTEM/TEST/CLASSICPROBE.ELF', args.probe.read_bytes())
            startup += b'5|1|1|11|0|1|30000|Wine baseline|/SYSTEM/PROGRAMS/CLASSICBASE.BEX||Trace test\n'
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI', startup)
        editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI', b'enabled=0\ntimeout=300\n')
        editor.finish()
    finally:
        editor.fd.close()
    boot_image = image
    if args.usb_mbr:
        boot_image = out / 'guest-usb.img'
        subprocess.run([sys.executable, str(ROOT / 'tools/build_usb_image.py'),
                        str(boot_image), str(image), str(args.usb_mbr.resolve(strict=True))], check=True)
    serial = out / 'serial.log'
    port = free_port()
    disk_args = (['-drive', f'file={boot_image},format=raw,if=none,id=osdisk',
                  '-device', 'piix3-usb-uhci,id=usb',
                  '-device', 'usb-storage,bus=usb.0,drive=osdisk,bootindex=1']
                 if args.usb_mbr else ['-drive', f'file={image},format=raw,if=ide'])
    command = [args.qemu, '-accel', 'tcg,thread=single', '-cpu', 'pentium3',
               '-smp', '1', '-m', '256', '-vga', 'std', '-display', 'none',
               *disk_args, '-boot', 'c',
               '-serial', f'file:{serial}', '-qmp', f'tcp:127.0.0.1:{port},server=on,wait=off',
               '-nic', 'none', '-no-reboot', '-no-shutdown']
    (out / 'command.json').write_text(json.dumps(command, indent=2), encoding='utf-8')
    qmp = None
    with (out / 'qemu.log').open('w') as log:
        proc = subprocess.Popen(command, stdout=log, stderr=log)
        try:
            def read():
                return serial.read_text(errors='replace') if serial.exists() else ''

            def wait_for(marker, start=0, timeout=180):
                end = time.monotonic() + timeout
                while time.monotonic() < end:
                    text = read()
                    if marker in text[start:]:
                        return
                    if proc.poll() is not None or '[PANIC]' in text:
                        raise RuntimeError('guest stopped: ' + text[-3000:])
                    time.sleep(.1)
                raise TimeoutError('missing ' + marker + ': ' + read()[-3000:])

            wait_for('Flechas: historial.')
            qmp = QMP(port)
            time.sleep(1)
            commands = [('perfmon on', 'contadores reiniciados')] if args.sample else []
            commands += [('winelog start quiet' if args.quiet else 'winelog start', 'captura circular iniciada'),
                         ('echo TRACE_MARKER', 'TRACE_MARKERTRACE_MARKER')]
            if args.sample:
                commands.append(('winelog sample baseline', '[WDIAG:END] baseline'))
                if args.wine:
                    commands.append(('winelog sample during', '[WDIAG:END] during'))
            first_save = len(commands)
            commands += [('winelog save /TRACE.TXT', 'bytes guardados en /TRACE.TXT'),
                         ('winelog save /TRACE.TXT', 'exportacion fallida')]
            for index, (command_text, expected) in enumerate(commands):
                if args.wine and (command_text == 'winelog sample during' or
                                  (index == first_save and not args.sample)):
                    # Save before Wine's first window can steal Terminal focus.
                    wait_for('[WINE:TIME] target-spawned', timeout=240)
                    if args.sample:
                        time.sleep(4)
                start = len(read())
                for char in command_text:
                    key = {' ': 'spc', '_': 'shift-minus', '/': 'slash', '.': 'dot'}.get(
                        char, 'shift-' + char.lower() if char.isupper() else char)
                    qmp.hmp('sendkey ' + key)
                    time.sleep(.065)
                qmp.hmp('sendkey ret')
                if args.quiet and command_text != 'perfmon on' and index < first_save:
                    # These messages intentionally do not reach COM1.
                    time.sleep(1.5)
                    continue
                wait_for(expected, start)
                if index < len(commands) - 1 and not (args.quiet and index == first_save):
                    wait_for('bles@bleskernos:/>', start)
                    time.sleep(.5)
                elif args.quiet and index == first_save:
                    time.sleep(2)
            if args.shutdown:
                # QMP quit alone can interrupt a BFS4 metadata transaction.
                # Request the guest's normal shutdown on the terminal, then
                # wait for QEMU to report ACPI shutdown before examining disk.
                for char in 'shutdown':
                    qmp.hmp('sendkey ' + char)
                    time.sleep(.065)
                qmp.hmp('sendkey ret')
                end = time.monotonic() + 60
                while time.monotonic() < end:
                    if qmp.call('query-status')['status'] == 'shutdown':
                        break
                    if proc.poll() is not None:
                        raise RuntimeError('QEMU exited before shutdown was observed')
                    time.sleep(.25)
                else:
                    raise TimeoutError('guest did not reach ACPI shutdown')
            try:
                qmp.call('quit')
            except (ConnectionError, json.JSONDecodeError):
                # Some QEMU versions close QMP before returning the quit reply.
                if proc.wait(timeout=20):
                    raise
            if proc.wait(timeout=20):
                raise RuntimeError('QEMU exited with an error')
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=20)
    if args.usb_mbr:
        # The guest wrote the partition in the USB copy. Extract it only after
        # QEMU has stopped, so the BFS4 reader sees the committed state.
        with boot_image.open('rb') as source_usb, image.open('wb') as partition:
            require_checkpoint(source_usb, 2048 + 4096)
            checkpoint = header(source_usb, 2048 + 4096)
            source_usb.seek(2048 * 512)
            shutil.copyfileobj(source_usb, partition, 1024 * 1024)
        if checkpoint:
            # Relocate a clean checkpoint in the extracted copy only.
            raw = bytearray(checkpoint[1])
            struct.pack_into('<II', raw, 20, 4096, image.stat().st_size // 512)
            struct.pack_into('<I', raw, 508, crc(raw[:508]))
            with image.open('r+b') as partition:
                for bank in range(2):
                    partition.seek((START + bank) * 512)
                    partition.write(raw)
    elif args.shutdown:
        with image.open('rb') as partition:
            require_checkpoint(partition)
    editor = Editor(image)
    try:
        captured = bytes(editor.contents('/TRACE.TXT'))
    finally:
        editor.fd.close()
    if b'TRACE_MARKER' not in captured:
        if not args.wine:
            raise AssertionError('export does not contain the test marker')
    if args.wine and b'[WINE:TIME] target-spawned' not in captured:
        raise AssertionError('export does not contain Wine target-spawn timing')
    if args.sample and not all(marker in captured for marker in
                               (b'[WDIAG:CPU] elapsed_ms=', b'[WDIAG:PAGER] faults=',
                                b'[WDIAG:SERVER] cpu_ticks=', b'[WDIAG:SWAP] enabled=',
                                b'[WDIAG:END] baseline')):
        raise AssertionError('export does not contain a complete diagnostic sample')
    if args.sample and args.wine and b'[WDIAG:END] during' not in captured:
        raise AssertionError('export does not contain the sample during Wine startup')
    if args.quiet and (b'COM1 silenciado' not in captured or
                       'TRACE_MARKER' in serial.read_text(errors='replace')):
        raise AssertionError('quiet capture did not suppress COM1 output')
    (out / 'TRACE.TXT').write_bytes(captured)
    after = digest(source)
    if before != after:
        raise AssertionError('source image changed')
    (out / 'result.json').write_text(json.dumps({
        'passed': True, 'capture_bytes': len(captured), 'source_sha256': before,
        'source_unchanged': True, 'wine_trace': args.wine, 'usb_uhci': bool(args.usb_mbr),
        'quiet_serial': args.quiet, 'guest_shutdown_observed': args.shutdown,
        'checkpoint_checked_after_stop': bool(args.usb_mbr or args.shutdown),
        'scope': 'terminal and exclusive VFS export in QEMU TCG'},
        indent=2) + '\n', encoding='utf-8')
    print('PASS trace capture/export and existing-file protection')


if __name__ == '__main__':
    main()
