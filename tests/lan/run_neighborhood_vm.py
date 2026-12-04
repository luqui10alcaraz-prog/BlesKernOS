#!/usr/bin/env python3
"""Boot the native LAN browser on a disposable BFS4 image."""
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor

out=ROOT/'tests/lan/evidence/neighborhood'
out.mkdir(parents=True,exist_ok=True)
(out/'result.json').unlink(missing_ok=True)
with tempfile.TemporaryDirectory(prefix='lan-neighborhood-',dir=ROOT/'build') as temp:
    image=Path(temp)/'disk.img'
    shutil.copyfile(ROOT/'build/ethernet-diagnostic-v3.img',image)
    editor=Editor(image)
    for guest,host in {
        '/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX':'build/programs/network_neighborhood.o',
        '/SYSTEM/SERVICES/VISION.BEX':'build/system/services/vision.o',
        '/ICONS/NETWORK.BMP':'assets/icons/NETWORK.BMP',
    }.items(): editor.update(guest,(ROOT/host).read_bytes())
    editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
        b'4|1|1|30|0|0|90000|LAN browser|/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX||LAN browser test\n')
    editor.remove('/SYSTEM/USER/CONFIG/RECOVERY.NEXT')
    editor.finish()
    serial=out/'serial.log';serial.unlink(missing_ok=True)
    with (out/'qemu.log').open('w') as error:
        proc=subprocess.Popen(['qemu-system-i386','-accel','tcg','-m','128','-smp','1','-vga','std',
            '-drive',f'file={image},format=raw,if=ide','-netdev','user,id=net',
            '-device','rtl8139,netdev=net','-display','none','-serial',f'file:{serial}',
            '-qmp','tcp:127.0.0.1:45220,server=on,wait=off','-no-shutdown'],stdout=error,stderr=error)
        try:
            deadline=time.monotonic()+120
            while time.monotonic()<deadline:
                text=serial.read_text(errors='replace') if serial.exists() else ''
                if proc.poll() is not None: raise RuntimeError('QEMU exited')
                if '[DESKBAR:SELECTOR]' in text and 'NETWORK_NEIGHBORHOOD.BE' in text:
                    time.sleep(5);break
                time.sleep(1)
            else: raise TimeoutError('LAN browser did not open')
            with socket.create_connection(('127.0.0.1',45220),timeout=5) as sock:
                stream=sock.makefile('rwb',buffering=0);stream.readline()
                def qmp(name,arguments=None):
                    stream.write((json.dumps({'execute':name,'arguments':arguments or {}})+'\n').encode())
                    while True:
                        reply=json.loads(stream.readline())
                        if 'error' in reply: raise RuntimeError(reply)
                        if 'return' in reply:return reply['return']
                qmp('qmp_capabilities')
                qmp('screendump',{'filename':str(out/'window.ppm')})
            text=serial.read_text(errors='replace')
            assert '[PANIC]' not in text and 'PAGE FAULT' not in text
            result={'status':'pass','scope':'browser launch and idle snapshot under QEMU; no remote sharing'}
            (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
            print(json.dumps(result))
        finally:
            proc.terminate()
            try:proc.wait(timeout=10)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()
