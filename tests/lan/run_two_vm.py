#!/usr/bin/env python3
"""Boot two disposable BFS4 copies on an isolated QEMU Ethernet link."""
import argparse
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
from ethernet_switch import TestSwitch

parser=argparse.ArgumentParser()
parser.add_argument('--base',type=Path,default=ROOT/'build/bleskernos-ata-user.img')
parser.add_argument('--timeout',type=int,default=240)
parser.add_argument('--qemu',default='qemu-system-i386')
parser.add_argument('--dhcp',action='store_true',help='use an isolated test DHCP server')
parser.add_argument('--disconnect',action='store_true',help='exercise expiry and link recovery')
parser.add_argument('--malformed',action='store_true',help='inject malformed discovery packets through the test switch')
parser.add_argument('--hidden',action='store_true',help='verify that an invisible node emits no discovery identity')
parser.add_argument('--neighborhood',action='store_true',help='also open the native LAN browser on node 0')
args=parser.parse_args()
if args.malformed and not args.dhcp: parser.error('--malformed requires --dhcp')
if args.malformed and args.disconnect: parser.error('run malformed and disconnect tests separately')
if args.hidden and (args.disconnect or args.malformed): parser.error('run hidden mode separately')
if (ROOT/'build/stage2.bin').stat().st_mtime_ns < (ROOT/'build/kernel.bin').stat().st_mtime_ns:
    raise RuntimeError('stage2.bin predates kernel.bin; build stage2.bin before running the guest test')
out=ROOT/('tests/lan/evidence/two-vm-hidden' if args.hidden else 'tests/lan/evidence/two-vm-malformed' if args.malformed else 'tests/lan/evidence/two-vm-disconnect' if args.disconnect else
          'tests/lan/evidence/two-vm-dhcp' if args.dhcp else 'tests/lan/evidence/two-vm')
out.mkdir(parents=True,exist_ok=True)
(out/'result.json').unlink(missing_ok=True)
processes=[]
switch=TestSwitch() if args.dhcp else None
def qmp(port,command):
    with socket.create_connection(('127.0.0.1',port),timeout=5) as connection:
        stream=connection.makefile('rwb',buffering=0)
        stream.readline()
        stream.write(b'{"execute":"qmp_capabilities"}\n')
        stream.readline()
        stream.write((json.dumps(command)+'\n').encode())
        while True:
            reply=json.loads(stream.readline())
            if 'return' in reply or 'error' in reply: return reply
start=time.monotonic()
with tempfile.TemporaryDirectory(prefix='lan-vm-',dir=ROOT/'build') as temporary:
    temp=Path(temporary)
    try:
        for index in (0,1):
            image=temp/f'node{index}.img'
            shutil.copyfile(args.base,image)
            with image.open('r+b') as disk:
                disk.seek(512); disk.write((ROOT/'build/stage2.bin').read_bytes())
                disk.seek(9*512); disk.write((ROOT/'build/kernel.bin').read_bytes())
            editor=Editor(image)
            for directory in ('/SYSTEM/SERVICES','/SYSTEM/CONTROL','/SYSTEM/TESTS','/SYSTEM/USER/CONFIG'):
                editor.mkdir(directory)
            for guest,host in {
                '/SYSTEM/SERVICES/LAND.BEX':'build/system/services/land.o',
                '/SYSTEM/CONTROL/NETWORK.CPL':'build/system/control/network.o',
                '/SYSTEM/CONTROL/CONTROL.BEX':'build/system/control/control_panel.o',
                '/SYSTEM/DRIVERS/NETSTACK.DVR':'build/system/drivers/NETSTACK.DVR',
                '/SYSTEM/TESTS/LANPROBE.BEX':('build/tests/lan/hidden_probe.o' if args.hidden else 'build/tests/lan/guest_combined.o'),
            }.items(): editor.update(guest,(ROOT/host).read_bytes())
            if args.neighborhood and index==0:
                editor.update('/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX',(ROOT/'build/programs/network_neighborhood.o').read_bytes())
                editor.update('/SYSTEM/SERVICES/VISION.BEX',(ROOT/'build/system/services/vision.o').read_bytes())
                editor.update('/ICONS/NETWORK.BMP',(ROOT/'assets/icons/NETWORK.BMP').read_bytes())
            editor.update('/SYSTEM/USER/CONFIG/NETWORK.INI', (
                'dhcp=1\nip=0.0.0.0\nmask=0.0.0.0\ngateway=0.0.0.0\ndns=0.0.0.0\n' if args.dhcp else
                f'dhcp=0\nip=10.9.0.{10+index}\nmask=255.255.255.0\ngateway=0.0.0.0\ndns=10.9.0.1\ndns2=10.9.0.2\n').encode())
            editor.update('/SYSTEM/USER/CONFIG/LAN.INI',
                f'name=NODE-{index}\ngroup=LAN-TEST\ndescription=Test node\nvisible={0 if args.hidden and index==0 else 1}\n'.encode())
            argument='--disconnect' if args.disconnect else '--malformed' if args.malformed else '--dhcp' if args.dhcp else ''
            startup=f'4|1|1|30|0|0|180000|LAN test|/SYSTEM/TESTS/LANPROBE.BEX|{argument}|LAN guest probe\n'
            if args.neighborhood and index==0:
                startup+='5|1|1|30|0|0|180000|LAN browser|/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX||LAN browser\n'
            editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',startup.encode())
            editor.finish()
            log=out/f'node{index}.log'
            log.unlink(missing_ok=True)
            command=[args.qemu,'-accel','tcg','-m','128','-smp','1','-vga','std',
                '-drive',f'file={image},format=raw,if=ide',
                '-netdev',(f'socket,id=lan,connect=127.0.0.1:{45202+index}' if args.dhcp else
                           'socket,id=lan,listen=127.0.0.1:45202' if index==0 else
                           'socket,id=lan,connect=127.0.0.1:45202'),
                '-device',f'rtl8139,id=nic{index},netdev=lan,mac=52:54:00:90:00:{index+1:02x}',
                '-qmp',f'tcp:127.0.0.1:{45200+index},server=on,wait=off',
                '-display','none','-serial',f'file:{log}','-no-shutdown']
            error=(out/f'node{index}.qemu.log').open('w')
            processes.append((subprocess.Popen(command,stdout=error,stderr=error),error,log))
        deadline=time.monotonic()+args.timeout
        texts=['','']; offsets=[0,0]; passed=True
        # Reset both disposable guests after a complete first pass. The
        # second pass reads the same on-disk IP, identity and service registry.
        for boot in range(2):
            if boot:
                offsets=[log.stat().st_size for _,_,log in processes]
                for i in (0,1): qmp(45200+i,{'execute':'system_reset'})
            while time.monotonic()<deadline:
                for i,(process,_,log) in enumerate(processes):
                    if log.exists(): texts[i]=log.read_bytes()[offsets[i]:].decode(errors='replace')
                    if process.poll() is not None:
                        raise RuntimeError(f'node {i} terminated ({process.returncode})')
                if args.hidden:
                    complete=('[LANHIDDEN] node=10 count=1 PASS' in texts[0] and
                              '[LANHIDDEN] node=11 count=0 PASS' in texts[1])
                else:
                    complete=all('[LANPROBE] discovery=1 ping=1' in text and '[LANPROBE] dns2=1 PASS' in text and '[LANPROBE] sdk=1 PASS' in text and '[LANPROBE] udp=1 tcp=1 PASS' in text and
                                 '[LANPROBE] lifecycle=1' in text for text in texts)
                    if args.dhcp:
                        complete=complete and all('[LANPROBE] dns-fallback=1 PASS' in text for text in texts)
                if complete: break
                if any(any(('[LANPROBE]' in line or '[LANHIDDEN]' in line) and ('FAIL' in line or 'discovery=0' in line)
                           for line in text.splitlines()) for text in texts):
                    raise RuntimeError(f'guest probe reported a failure on boot {boot+1}')
                time.sleep(1)
            else:
                passed=False; break
            if args.neighborhood:
                deadline_window=time.monotonic()+15
                while time.monotonic()<deadline_window and 'NETWORK_NEIGHBORHOOD.BE' not in processes[0][2].read_text(errors='replace'):
                    time.sleep(.5)
                if 'NETWORK_NEIGHBORHOOD.BE' not in processes[0][2].read_text(errors='replace'):
                    raise RuntimeError('LAN browser window did not open')
                time.sleep(3)
                qmp(45200,{'execute':'screendump','arguments':{'filename':str(out/f'neighborhood-boot{boot+1}.ppm')}})
                if boot==0:
                    def mouse_command(command):
                        result=qmp(45200,{'execute':'human-monitor-command','arguments':{'command-line':command}})
                        if 'error' in result: raise RuntimeError(result)
                    for _ in range(30): mouse_command('mouse_move -40 -40')
                    for delta in (35,35,35,15): mouse_command(f'mouse_move {delta} {delta}')
                    mouse_command('mouse_move 0 35');mouse_command('mouse_move 0 10')
                    mouse_command('mouse_button 2');time.sleep(.2);mouse_command('mouse_button 0');time.sleep(1)
                    qmp(45200,{'execute':'screendump','arguments':{'filename':str(out/'neighborhood-context.ppm')}})
                    mouse_command('mouse_move 8 8');mouse_command('mouse_button 1');time.sleep(.2)
                    mouse_command('mouse_button 0');time.sleep(1)
                    qmp(45200,{'execute':'screendump','arguments':{'filename':str(out/'neighborhood-properties.ppm')}})
            if boot==0 and args.malformed:
                while time.monotonic()<deadline:
                    if all('[LANPROBE] ready-for-malformed' in log.read_text(errors='replace') for _,_,log in processes): break
                    time.sleep(.1)
                else: raise TimeoutError('malformed packet probes not ready')
                if switch.inject_malformed_discovery()!=2: raise RuntimeError('test switch did not have two peers')
                while time.monotonic()<deadline:
                    results=[log.read_text(errors='replace') for _,_,log in processes]
                    if all('[LANPROBE] malformed=1 PASS' in result for result in results): break
                    if any('[LANPROBE] malformed=0 FAIL' in result for result in results):
                        raise RuntimeError('malformed packet probe failed')
                    time.sleep(.2)
                else: raise TimeoutError('malformed packet probes did not finish')
            if boot==0 and args.disconnect:
                response=qmp(45200,{'execute':'set_link','arguments':{'name':'nic0','up':False}})
                if 'error' in response: raise RuntimeError(response)
                for expected in ('[LANPROBE] expiry=1 PASS','[LANPROBE] recovery=1 PASS'):
                    if 'recovery' in expected:
                        response=qmp(45200,{'execute':'set_link','arguments':{'name':'nic0','up':True}})
                        if 'error' in response: raise RuntimeError(response)
                    while time.monotonic()<deadline:
                        text=processes[1][2].read_text(errors='replace')
                        if expected in text: break
                        if '[LANPROBE] expiry=0 FAIL' in text or '[LANPROBE] recovery=0 FAIL' in text:
                            raise RuntimeError('expiry/recovery probe failed')
                        time.sleep(1)
                    else: passed=False; break
                if not passed: break
        if not passed:
            for i in (0,1):
                try:
                    status=qmp(45200+i,{'execute':'query-status'})
                    screen=out/f'node{i}.ppm'
                    captured=qmp(45200+i,{'execute':'screendump','arguments':{'filename':str(screen)}})
                    (out/f'node{i}.qmp.json').write_text(json.dumps({'status':status,'screendump':captured},indent=2))
                except (OSError,ValueError) as exc: print(f'QMP node {i}: {exc}',file=sys.stderr)
            raise TimeoutError('both guest probes did not finish')
        scope=('invisible node is not discovered, but discovers its visible peer, across reboot' if args.hidden else
               f'two guests across reset: {"DHCP" if args.dhcp else "persistent static IPv4"} and identity, bidirectional ICMP, UDP, TCP, discovery; stop/restart and rediscovery on node 0'+('; peer expiry and link recovery' if args.disconnect else '')+('; malformed discovery packets rejected' if args.malformed else ''))
        if args.neighborhood: scope+='; browser window opened and screenshots captured'
        result={'status':'pass','scope':scope,
                'elapsed_seconds':round(time.monotonic()-start,2)}
        (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
        print(json.dumps(result))
    finally:
        for process,error,_ in processes:
            if process.poll() is None: process.terminate()
            try: process.wait(timeout=10)
            except subprocess.TimeoutExpired: process.kill(); process.wait()
            error.close()
        if switch: switch.close()
