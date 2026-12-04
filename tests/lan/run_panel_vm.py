#!/usr/bin/env python3
"""Boot the LAN control panel on a disposable image and capture its tabs."""
import argparse
import json
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from PIL import Image, ImageChops

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
parser=argparse.ArgumentParser()
parser.add_argument('--base',type=Path,default=ROOT/'build/bleskernos-ata-user.img')
args=parser.parse_args()

out=ROOT/'tests/lan/evidence/panel'
out.mkdir(parents=True,exist_ok=True)
(out/'result.json').unlink(missing_ok=True)
with tempfile.TemporaryDirectory(prefix='lan-ui-',dir=ROOT/'build') as temp:
    image=Path(temp)/'disk.img'
    shutil.copyfile(args.base,image)
    with image.open('r+b') as disk:
        disk.seek(512);disk.write((ROOT/'build/stage2.bin').read_bytes())
        disk.seek(9*512);disk.write((ROOT/'build/kernel.bin').read_bytes())
    editor=Editor(image)
    for guest,host in {
        '/SYSTEM/SERVICES/LAND.BEX':'build/system/services/land.o',
        '/SYSTEM/SERVICES/LANFILES.BEX':'build/system/services/lanfiles.o',
        '/SYSTEM/CONTROL/NETWORK.CPL':'build/system/control/network.o',
        '/SYSTEM/CONTROL/CONTROL.BEX':'build/system/control/control_panel.o',
        '/SYSTEM/DRIVERS/NETSTACK.DVR':'build/system/drivers/NETSTACK.DVR',
    }.items(): editor.update(guest,(ROOT/host).read_bytes())
    editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
        b'4|1|1|30|0|0|90000|Network UI|/SYSTEM/CONTROL/NETWORK.CPL||LAN panel test\n')
    editor.mkdir('/TEMP/PUBLIC')
    editor.remove('/SYSTEM/USER/CONFIG/SHARES.DAT')
    editor.remove('/SYSTEM/USER/CONFIG/RECOVERY.NEXT')
    editor.finish()
    serial=out/'serial.log';serial.unlink(missing_ok=True)
    error=(out/'qemu.log').open('w')
    command=['qemu-system-i386','-accel','tcg','-m','128','-smp','1','-vga','std',
        '-drive',f'file={image},format=raw,if=ide','-netdev','user,id=net',
        '-device','rtl8139,netdev=net','-display','none','-serial',f'file:{serial}',
        '-qmp','tcp:127.0.0.1:45210,server=on,wait=off','-no-shutdown']
    process=subprocess.Popen(command,stdout=error,stderr=error)
    try:
        deadline=time.monotonic()+90
        while time.monotonic()<deadline:
            text=serial.read_text(errors='replace') if serial.exists() else ''
            if process.poll() is not None: raise RuntimeError('QEMU exited before panel launch')
            if '[BKBOOT] DESKTOP RELEASED' in text:
                time.sleep(8);break
            time.sleep(1)
        else: raise TimeoutError('desktop did not start')
        with socket.create_connection(('127.0.0.1',45210),timeout=10) as sock:
            f=sock.makefile('rwb',buffering=0);f.readline()
            def execute(name,arguments=None):
                f.write((json.dumps({'execute':name,'arguments':arguments or {}})+'\n').encode())
                while True:
                    reply=json.loads(f.readline())
                    if 'error' in reply: raise RuntimeError(reply)
                    if 'return' in reply: return reply['return']
            execute('qmp_capabilities')
            execute('screendump',{'filename':str(out/'configuration.ppm')})
            def hmp(command): execute('human-monitor-command',{'command-line':command})
            for _ in range(30): hmp('mouse_move -40 -40');time.sleep(.015)
            position=[0,0]
            def move(x,y):
                while position != [x,y]:
                    dx=max(-35,min(35,x-position[0]));dy=max(-35,min(35,y-position[1]))
                    hmp(f'mouse_move {dx} {dy}');position[0]+=dx;position[1]+=dy;time.sleep(.02)
            def click(x,y):
                move(x,y)
                hmp('mouse_button 1');time.sleep(.2);hmp('mouse_button 0');time.sleep(.6)
            for name,x in [('identity',265),('tcpip',355),('sharing',430),('status',505)]:
                click(x,78)
                execute('screendump',{'filename':str(out/(name+'.ppm'))})
            def key(value): hmp('sendkey '+value);time.sleep(.12)
            def replace(x,y,value):
                click(x,y);key('ctrl-a')
                for char in value: key({'-':'minus','.':'dot',' ':'spc','/':'slash'}.get(char,char))
            # Explicitly publish one guest-writable directory and start the
            # normally disabled service; the base image is never modified.
            click(430,78)
            replace(330,127,'public');replace(330,161,'/temp/public');replace(330,195,'test')
            click(180,232);click(325,232);click(300,384)
            deadline=time.monotonic()+10
            while time.monotonic()<deadline and '[NETWORKCPL] share-save=1' not in serial.read_text(errors='replace'):time.sleep(.2)
            assert '[NETWORKCPL] share-save=1' in serial.read_text(errors='replace'), 'share was not saved'
            click(480,232);time.sleep(3)
            assert '[NETWORKCPL] share-service=1 result=1' in serial.read_text(errors='replace'), 'file service did not start'
            execute('screendump',{'filename':str(out/'sharing-enabled.ppm')})
            # Apply a static profile using the currently active DHCP values.
            click(355,78);click(200,127);replace(330,277,'192.0.2.1');replace(330,311,'9.9.9.9');click(560,497);time.sleep(4)
            execute('screendump',{'filename':str(out/'static-applied.ppm')})
            click(180,342);time.sleep(7)
            execute('screendump',{'filename':str(out/'dhcp-renewed.ppm')})
            click(200,127);click(560,497);time.sleep(4)
            # An unreachable DNS server leaves the operation waiting; the
            # tab switch should still be processed while the worker waits.
            click(505,78);click(410,281);click(265,78)
            execute('screendump',{'filename':str(out/'identity-during-dns.ppm')})
            with Image.open(out/'identity.ppm') as reference, Image.open(out/'identity-during-dns.ppm') as current:
                assert ImageChops.difference(reference.crop((110,110,590,330)),
                                             current.crop((110,110,590,330))).getbbox() is None, \
                    'identity tab did not render while DNS was pending'
            time.sleep(5)
            # Save identity and visibility, then edit again and cancel.
            click(265,78)
            replace(330,132,'testnode');replace(330,174,'lab');replace(330,216,'prueba')
            click(200,269);click(560,497);time.sleep(2)
            execute('screendump',{'filename':str(out/'identity-applied.ppm')})
            # Exercise the service controls and persist autostart=off.
            click(155,78);click(200,220);move(700,500);time.sleep(4)
            execute('screendump',{'filename':str(out/'service-stopped.ppm')})
            with Image.open(out/'configuration.ppm') as running, Image.open(out/'service-stopped.ppm') as stopped:
                assert ImageChops.difference(running.crop((120,207,329,232)),
                                             stopped.crop((120,207,329,232))).getbbox() is not None, \
                    'service button did not change after stop'
            click(200,220);time.sleep(4);click(400,220);click(560,497);time.sleep(2)
            click(265,78);replace(330,132,'cancelled');click(460,497);time.sleep(2)
            offset=serial.stat().st_size
            execute('system_reset')
            deadline=time.monotonic()+90
            while time.monotonic()<deadline:
                text=serial.read_bytes()[offset:].decode(errors='replace')
                if '[DESKBAR:SELECTOR]' in text and 'NETWORK.CPL' in text:
                    time.sleep(3);break
                if process.poll() is not None: raise RuntimeError('QEMU exited during restart')
                time.sleep(1)
            else: raise TimeoutError('network panel did not reopen after restart')
            for _ in range(30): hmp('mouse_move -40 -40');time.sleep(.015)
            position[:]=[0,0]
            click(265,78)
            execute('screendump',{'filename':str(out/'identity-after-reboot.ppm')})
        print('Captured all five panel tabs in',out)
    finally:
        process.terminate()
        try: process.wait(timeout=10)
        except subprocess.TimeoutExpired: process.kill();process.wait()
        error.close()
    editor=Editor(image)
    try:
        identity=editor.contents('/SYSTEM/USER/CONFIG/LAN.INI')
        network=editor.contents('/SYSTEM/USER/CONFIG/NETWORK.INI')
        startup=editor.contents('/SYSTEM/USER/CONFIG/STARTUP.INI')
        shares=editor.contents('/SYSTEM/USER/CONFIG/SHARES.DAT')
        assert b'name=testnode\n' in identity and b'group=lab\n' in identity
        assert b'description=prueba\n' in identity and b'visible=0\n' in identity
        assert b'cancelled' not in identity and b'dhcp=0\n' in network and b'dns2=9.9.9.9\n' in network
        assert any(b'/SYSTEM/SERVICES/LAND.BEX' in line and line.split(b'|')[1]==b'0'
                   for line in startup.splitlines())
        assert shares[:8]==b'BKSC\x01\x01\x01\x00' and shares[8]==3 and b'public' in shares and b'/temp/public' in shares
        assert any(b'/SYSTEM/SERVICES/LANFILES.BEX' in line and line.split(b'|')[1]==b'1'
                   for line in startup.splitlines())
    finally:
        editor.fd.close()
    result={'status':'pass','scope':'five tabs, static IP apply and DHCP renewal, DNS wait leaves tabs responsive, identity/visibility apply, service controls/autostart, cancel, panel reopens after reboot'}
    (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result))
