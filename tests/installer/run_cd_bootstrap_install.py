#!/usr/bin/env python3
"""Exercise CD bootstrap install only on a newly created disposable disk."""
import argparse
import hashlib
import json
import os
import socket
import subprocess
import time
from pathlib import Path


def sha(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--iso', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--disk-mib', type=int, default=1536)
    p.add_argument('--timeout', type=int, default=1800)
    a = p.parse_args()
    if a.disk_mib < 1024 or a.disk_mib > 8192:
        p.error('disposable disk size must be 1024-8192 MiB')
    iso = a.iso.resolve(strict=True)
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    disk, serial = out/'fresh-disk.img', out/'serial.log'
    qmp_path = Path('/tmp') / ('bk-cd-bootstrap-' + str(os.getpid()) + '.sock')
    if qmp_path.exists():raise FileExistsError(qmp_path)
    with disk.open('xb') as stream:
        stream.truncate(a.disk_mib * 1024 * 1024)
    before = sha(iso)
    command = ['qemu-system-i386', '-accel', 'tcg', '-cpu', 'pentium3',
               '-smp', '1', '-m', '256', '-display', 'none', '-vga', 'std',
               '-drive', f'file={disk},format=raw,if=ide,index=0',
               '-drive', f'file={iso},format=raw,if=ide,index=2,media=cdrom,readonly=on',
               '-boot', 'd', '-serial', f'file:{serial}', '-nic', 'none',
               '-qmp', f'unix:{qmp_path},server=on,wait=off', '-no-reboot', '-no-shutdown']
    (out/'command.json').write_text(json.dumps(command,indent=2)+'\n')
    events, started = [], time.monotonic()
    with (out/'qemu.log').open('w') as log:
        proc = subprocess.Popen(command, stdout=log, stderr=log)
        try:
            while not qmp_path.exists():
                if proc.poll() is not None: raise RuntimeError('QEMU exited before QMP')
                if time.monotonic()-started > 30: raise TimeoutError('QMP')
                time.sleep(.1)
            sock = socket.socket(socket.AF_UNIX);sock.settimeout(30);sock.connect(str(qmp_path))
            stream = sock.makefile('rwb',buffering=0);stream.readline()
            def qmp(name, args=None):
                stream.write((json.dumps({'execute':name,'arguments':args or {}})+'\n').encode())
                while True:
                    response=json.loads(stream.readline())
                    if 'error' in response:raise RuntimeError(response['error'])
                    if 'return' in response:return response['return']
            qmp('qmp_capabilities')
            def screen():
                path=out/'vga.bin'
                qmp('pmemsave',{'val':0xb8000,'size':4000,'filename':str(path)})
                raw=path.read_bytes();return '\n'.join(bytes(raw[y*160:y*160+160:2]).decode('cp437') for y in range(25))
            def wait_screen(marker, timeout=120):
                end=time.monotonic()+timeout
                while time.monotonic()<end:
                    if proc.poll() is not None:raise RuntimeError('QEMU exited')
                    text=screen();(out/'screen-latest.txt').write_text(text,encoding='utf-8')
                    if marker in text:
                        events.append({'screen':marker,'host_seconds':round(time.monotonic()-started,3)})
                        qmp('screendump',{'filename':str(out/f'vga-{len(events):02}.ppm')})
                        return
                    if 'Error al' in text or '[PANIC]' in (serial.read_text(errors='replace') if serial.exists() else ''):
                        raise RuntimeError('installer error; inspect screen-latest.txt and serial.log')
                    time.sleep(.5)
                raise TimeoutError('screen: '+marker)
            def key(value):
                qmp('human-monitor-command',{'command-line':'sendkey '+value})
                time.sleep(.25)
            wait_screen('Bienvenido');key('ret')
            wait_screen('Seleccione el dispositivo de destino')
            text=screen()
            if 'ata0' not in text or '1536 MiB' not in text and a.disk_mib==1536:
                raise RuntimeError('expected newly created target not displayed')
            key('ret');wait_screen('Opciones del disco');key('f')
            wait_screen('Opciones de formato');key('a')
            wait_screen('Confirmacion destructiva')
            for char in 'borrar':key(char)
            key('ret');wait_screen('Instalacion completada',a.timeout)
            (out/'screen-complete.txt').write_text(screen(),encoding='utf-8')
            qmp('quit');proc.wait(timeout=20);sock.close()
            after=sha(iso)
            result={'result':'PASS','scope':'bootstrap copy to fresh virtual disk; first boot and complete installation not yet verified',
                    'iso_sha256':before,'iso_unchanged':before==after,
                    'disk_mib':a.disk_mib,'events':events}
            (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
            print(json.dumps(result,indent=2))
            if before!=after:raise RuntimeError('ISO changed')
        finally:
            if proc.poll() is None:proc.terminate();proc.wait(timeout=20)
            qmp_path.unlink(missing_ok=True)


if __name__=='__main__':main()
