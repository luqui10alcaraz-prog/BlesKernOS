#!/usr/bin/env python3
"""Exercise the experimental guest-only file server on two disposable VMs."""
import argparse
import json
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
import bfs4
from bfs4_update import Editor

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--base',type=Path,required=True)
parser.add_argument('--timeout',type=int,default=240)
parser.add_argument('--gui',action='store_true',help='also inspect the network browser on node 1')
parser.add_argument('--many',action='store_true',help='exercise a directory with 270 files')
parser.add_argument('--anchor',action='store_true',help='replace a published root during a live connection')
parser.add_argument('--bench',action='store_true',help='measure a verified 1 MiB upload and download')
parser.add_argument('--parallel',action='store_true',help='upload two files simultaneously')
parser.add_argument('--full',action='store_true',help='fill the server disk and exercise an interrupted upload')
parser.add_argument('--e1000-hub',action='store_true',help='use E1000 with a NAT-connected QEMU hub')
parser.add_argument('--mount-provider',action='store_true',help='exercise the real provider through kernel IPC')
parser.add_argument('--smp',type=int,default=1,help='guest CPU count')
parser.add_argument('--evidence-dir',type=Path,help='write evidence to a separate directory')
args=parser.parse_args()
if sum((args.gui,args.many,args.anchor,args.bench,args.parallel,args.full,args.mount_provider))>1:parser.error('run each specialized check separately')
subprocess.run(['make','-j4','build/stage2.bin','build/system/drivers/NETSTACK.DVR','build/system/services/lanfiles.o',
                'build/tests/lan/guest_files_probe.o']+
               (['build/tests/lan/guest_anchor_attack.o'] if args.anchor else [])+
               (['build/system/services/lanmount.o','build/tests/lan/guest_remote_leak.o'] if args.mount_provider else [])+
               (['build/programs/network_neighborhood.o','build/system/services/vision.o','build/system/services/land.o'] if args.gui else []),cwd=ROOT,check=True)
suffix=('-e1000-hub' if args.e1000_hub else '')+('-gui' if args.gui else '-many' if args.many else '-anchor' if args.anchor else '-bench' if args.bench else '-parallel' if args.parallel else '-full' if args.full else '')
out=args.evidence_dir or ROOT/('tests/lan/evidence/files-guest'+suffix)
out.mkdir(parents=True,exist_ok=True)
(out/'result.json').unlink(missing_ok=True)

def record(name,root,description,flags):
    name=name.encode();root=root.encode();description=description.encode()
    return bytes([flags,len(name)])+struct.pack('>H',len(root))+bytes([len(description)])+name+root+description

def qmp(port,command):
    with socket.create_connection(('127.0.0.1',port),timeout=5) as conn:
        stream=conn.makefile('rwb',buffering=0);stream.readline()
        stream.write(b'{"execute":"qmp_capabilities"}\n');stream.readline()
        stream.write((json.dumps(command)+'\n').encode())
        while True:
            response=json.loads(stream.readline())
            if 'return' in response or 'error' in response:return response

processes=[]
with tempfile.TemporaryDirectory(prefix='files-vm-',dir=ROOT/'build') as tempdir:
    try:
        for index in (0,1):
            image=Path(tempdir)/f'node{index}.img';shutil.copyfile(args.base,image)
            with image.open('r+b') as disk:
                disk.seek(512);disk.write((ROOT/'build/stage2.bin').read_bytes())
                disk.seek(9*512);disk.write((ROOT/'build/kernel.bin').read_bytes())
            e=Editor(image)
            for directory in ('/SYSTEM/SERVICES','/SYSTEM/PROGRAMS','/SYSTEM/USER/CONFIG',
                              '/SYSTEM/DRIVERS','/TEMP/PUBLIC','/TEMP/PRIVATE','/TEMP/BATCH'):e.mkdir(directory)
            for guest,source in {
                '/SYSTEM/SERVICES/LANFILES.BEX':'build/system/services/lanfiles.o',
                '/SYSTEM/PROGRAMS/FILESPROBE.BEX':'build/tests/lan/guest_files_probe.o',
                '/SYSTEM/DRIVERS/NETSTACK.DVR':'build/system/drivers/NETSTACK.DVR',
                '/SYSTEM/DRIVERS/RTL8139.DVR':'build/system/drivers/RTL8139.DVR',
            }.items():e.update(guest,(ROOT/source).read_bytes())
            if args.gui:
                for guest,source in {
                    '/SYSTEM/SERVICES/LAND.BEX':'build/system/services/land.o',
                    '/SYSTEM/SERVICES/VISION.BEX':'build/system/services/vision.o',
                    '/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX':'build/programs/network_neighborhood.o',
                }.items():e.update(guest,(ROOT/source).read_bytes())
            if args.anchor:e.update('/SYSTEM/PROGRAMS/ANCHORTEST.BEX',(ROOT/'build/tests/lan/guest_anchor_attack.o').read_bytes())
            if args.mount_provider and index==1:
                e.update('/SYSTEM/SERVICES/LANMOUNT.BEX',(ROOT/'build/system/services/lanmount.o').read_bytes())
                e.update('/SYSTEM/PROGRAMS/LANLEAK.BEX',(ROOT/'build/tests/lan/guest_remote_leak.o').read_bytes())
            e.update('/SYSTEM/USER/CONFIG/NETWORK.INI',
                     f'dhcp=0\nip=10.9.0.{10+index}\nmask=255.255.255.0\ngateway=0.0.0.0\ndns=10.9.0.1\n'.encode())
            e.update('/TEMP/PUBLIC/hello.txt',b'Hello LAN')
            if args.many and index==0:
                e.mkdir('/TEMP/PUBLIC/MANY')
                for number in range(270):e.update(f'/TEMP/PUBLIC/MANY/F{number:03}.TXT',b'x')
            e.update('/TEMP/PRIVATE/secret.txt',b'not public')
            e.update('/TEMP/PUBLIC/escape',b'/TEMP/PRIVATE/secret.txt')
            inode=e.find('/TEMP/PUBLIC/escape');entry=e.inodes[inode];entry[3]=bfs4.MODE_LINK|0o777;entry[28]=0
            raw=bytearray(struct.pack(bfs4.INODE_FORMAT,*entry));struct.pack_into('<I',raw,248,bfs4.crc(raw))
            e.table[inode*256:(inode+1)*256]=raw
            registry=(b'BKSC'+bytes([1,1,3,0])+record('Public','/TEMP/PUBLIC','Guest write',3)+
                      record('Private','/TEMP/PRIVATE','Protected',0)+record('ReadOnly','/TEMP/PUBLIC','Guest read',1))
            e.update('/SYSTEM/USER/CONFIG/SHARES.DAT',registry)
            if args.gui:e.update('/SYSTEM/USER/CONFIG/LAN.INI',
                f'name=NODE-{index}\ngroup=LAN-TEST\ndescription=File test\nvisible=1\n'.encode())
            if args.gui and index==1:e.remove('/TEMP/hello.txt')
            startup=(b'4|1|1|30|0|0|90000|File server|/SYSTEM/SERVICES/LANFILES.BEX|--bench|Test server\n' if index==0 and args.bench else
                     b'4|1|1|30|0|0|90000|File server|/SYSTEM/SERVICES/LANFILES.BEX||Test server\n' if index==0 else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--gui|Test client\n' if args.gui else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--many|Test client\n' if args.many else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--anchor|Test client\n' if args.anchor else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--bench|Test client\n' if args.bench else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--parallel|Test client\n' if args.parallel else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--full|Test client\n' if args.full else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX|--provider|Test client\n' if args.mount_provider else
                     b'4|1|1|30|0|0|90000|File test|/SYSTEM/PROGRAMS/FILESPROBE.BEX||Test client\n')
            if args.anchor and index==0:
                startup+=b'5|1|1|30|0|0|90000|Anchor attack|/SYSTEM/PROGRAMS/ANCHORTEST.BEX||Test helper\n'
            if args.mount_provider and index==1:
                startup+=b'5|1|1|20|1|0|90000|LAN mount|/SYSTEM/SERVICES/LANMOUNT.BEX||Provider\n'
            if args.gui:
                startup+=b'5|1|1|20|0|0|90000|LAN discovery|/SYSTEM/SERVICES/LAND.BEX||Discovery\n'
                if index==1:startup+=b'6|1|1|30|0|0|90000|Network browser|/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX||Browser\n'
            e.update('/SYSTEM/USER/CONFIG/STARTUP.INI',startup)
            if args.full and index==0:
                e.mkdir('/TEMP/FILL')
                free=sum(not bfs4.bit_get(e.bitmap,b) for b in range(e.super[13],e.super[3]))
                sequence=0
                while free>16:
                    longest=run=0
                    for block in range(e.super[13],e.super[3]):
                        run=0 if bfs4.bit_get(e.bitmap,block) else run+1
                        if run>longest:longest=run
                    count=min(longest,free-16,8192)
                    if not count:raise RuntimeError('cannot fill test filesystem')
                    e.update(f'/TEMP/FILL/F{sequence:04}.BIN',bytes(count*bfs4.BLOCK))
                    sequence+=1;free-=count
                print('Server test disk free blocks:',free)
            e.finish()
            log=out/f'node{index}.log';log.unlink(missing_ok=True)
            command=['qemu-system-i386','-accel','tcg','-cpu','qemu32,+rdrand','-m','128','-smp',str(args.smp),
                     '-drive',f'file={image},format=raw,if=ide','-vga','std','-display','none',
                     ]
            if args.e1000_hub and index==1:
                command+=['-netdev','user,id=nat,net=10.9.0.0/24',
                          '-netdev','hubport,id=hp0,hubid=0,netdev=nat',
                          '-netdev','socket,id=lan,connect=127.0.0.1:45212',
                          '-netdev','hubport,id=hp1,hubid=0,netdev=lan',
                          '-netdev','hubport,id=nic,hubid=0',
                          '-device','e1000,netdev=nic,mac=52:54:00:90:10:02']
            else:
                command+=['-netdev',('socket,id=lan,listen=127.0.0.1:45212' if index==0 else 'socket,id=lan,connect=127.0.0.1:45212'),
                          '-device',f'{"e1000" if args.e1000_hub else "rtl8139"},netdev=lan,mac=52:54:00:90:10:{index+1:02x}']
            command += [
                     '-qmp',f'tcp:127.0.0.1:{45210+index},server=on,wait=off',
                     '-serial',f'file:{log}','-no-shutdown']
            if args.e1000_hub:
                command += ['-object',f'filter-dump,id=trace,netdev={"nic" if index==1 else "lan"},file={out / f"node{index}.pcap"}']
            error=(out/f'node{index}.qemu.log').open('w')
            processes.append((subprocess.Popen(command,stdout=error,stderr=error),error,log))
        deadline=time.monotonic()+args.timeout
        for boot in range(2):
            offsets=[p[2].stat().st_size if p[2].exists() and boot else 0 for p in processes]
            if boot:
                for index in (0,1):qmp(45210+index,{'execute':'system_reset'})
            while time.monotonic()<deadline:
                texts=[]
                for index,(proc,_,log) in enumerate(processes):
                    if proc.poll() is not None:raise RuntimeError(f'node {index} exited')
                    texts.append(log.read_bytes()[offsets[index]:].decode(errors='replace') if log.exists() else '')
                if ((args.full and '[FILESPROBE] disk-full=PASS' in texts[1]) or (not args.full and
                    '[FILESPROBE] guest-read=PASS' in texts[1] and '[FILESPROBE] sdk=PASS' in texts[1] and '[FILESPROBE] mount-backend=PASS' in texts[1] and
                    '[FILESPROBE] upload=PASS' in texts[1] and (not args.many or '[FILESPROBE] many=PASS' in texts[1]) and
                    (not args.mount_provider or '[FILESPROBE] provider-ipc=PASS' in texts[1]) and
                    (not args.anchor or ('[FILESPROBE] anchor=PASS' in texts[1] and '[ANCHORTEST] swap=PASS' in texts[0])) and
                    (not args.bench or ('[FILESPROBE] bench=PASS' in texts[1] and '[LANFILES] idle_ms=' in texts[0])) and
                    (not args.parallel or '[FILESPROBE] parallel=PASS' in texts[1]))):break
                if any('[PANIC]' in t or 'simbolo no resuelto' in t or '[FILESPROBE] guest-read=FAIL' in t or '[FILESPROBE] disk-full=FAIL' in t or '[FILESPROBE] mount-backend=FAIL' in t or '[FILESPROBE] provider-ipc=FAIL' in t for t in texts):
                    raise RuntimeError(f'guest error on boot {boot+1}; inspect {out}')
                time.sleep(0.5)
            else:raise TimeoutError(f'file probe timed out on boot {boot+1}; inspect {out}')
            if args.gui and boot==0:
                advertised_deadline=time.monotonic()+45
                while time.monotonic()<advertised_deadline:
                    if '[FILESPROBE] service-advertised=PASS' in processes[1][2].read_text(errors='replace'):break
                    time.sleep(.25)
                else:raise RuntimeError('file service was not advertised through LAND')
                time.sleep(2)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-peers.ppm')}})
                def mouse(command):
                    result=qmp(45211,{'execute':'human-monitor-command','arguments':{'command-line':command}})
                    if 'error' in result:raise RuntimeError(result)
                for _ in range(30):mouse('mouse_move -40 -40')
                for delta in (35,35,35,15):mouse(f'mouse_move {delta} {delta}')
                mouse('mouse_move 0 45')
                for _ in range(2):
                    mouse('mouse_button 1');time.sleep(.12);mouse('mouse_button 0');time.sleep(.12)
                gui_deadline=time.monotonic()+20
                while time.monotonic()<gui_deadline:
                    if '[NETWORKVIEW] remote-mode=1' in processes[1][2].read_text(errors='replace'):break
                    time.sleep(.25)
                else:raise RuntimeError('network browser did not open remote shares; inspect screenshot and logs')
                time.sleep(2)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-shares.ppm')}})
                for _ in range(2):
                    mouse('mouse_button 1');time.sleep(.12);mouse('mouse_button 0');time.sleep(.12)
                gui_deadline=time.monotonic()+20
                while time.monotonic()<gui_deadline:
                    if '[NETWORKVIEW] remote-mode=2' in processes[1][2].read_text(errors='replace'):break
                    time.sleep(.25)
                else:raise RuntimeError('network browser did not open shared folder')
                time.sleep(2)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-folder.ppm')}})
                mouse('mouse_move 0 30')
                for _ in range(2):
                    mouse('mouse_button 1');time.sleep(.12);mouse('mouse_button 0');time.sleep(.12)
                gui_deadline=time.monotonic()+15
                while time.monotonic()<gui_deadline:
                    if '[NETWORKVIEW] download-window' in processes[1][2].read_text(errors='replace'):break
                    time.sleep(.25)
                else:raise RuntimeError('download dialog did not open')
                time.sleep(2)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-transfer.ppm')}})
                for _ in range(30):mouse('mouse_move -40 -40')
                for _ in range(12):mouse('mouse_move 40 0')
                for _ in range(8):mouse('mouse_move 0 40')
                mouse('mouse_move 0 25');mouse('mouse_button 1');time.sleep(.15);mouse('mouse_button 0')
                gui_deadline=time.monotonic()+45
                while time.monotonic()<gui_deadline:
                    text=processes[1][2].read_text(errors='replace')
                    if '[NETWORKVIEW] download-state=2' in text and '[FILESPROBE] gui-download=PASS' in text:break
                    if '[NETWORKVIEW] download-state=3' in text:raise RuntimeError('GUI download failed')
                    time.sleep(.25)
                else:raise TimeoutError('GUI download did not complete')
                # Close the download dialog and upload a distinct local file.
                for _ in range(30):mouse('mouse_move -40 -40')
                for _ in range(14):mouse('mouse_move 40 0')
                mouse('mouse_move 20 0')
                for _ in range(8):mouse('mouse_move 0 40')
                mouse('mouse_move 0 25');mouse('mouse_button 1');time.sleep(.15);mouse('mouse_button 0');time.sleep(1)
                for _ in range(30):mouse('mouse_move -40 -40')
                for _ in range(6):mouse('mouse_move 40 0')
                mouse('mouse_move 20 0')
                for _ in range(11):mouse('mouse_move 0 40')
                mouse('mouse_move 0 35');mouse('mouse_button 1');time.sleep(.15);mouse('mouse_button 0')
                gui_deadline=time.monotonic()+15
                while time.monotonic()<gui_deadline:
                    if '[NETWORKVIEW] upload-window' in processes[1][2].read_text(errors='replace'):break
                    time.sleep(.25)
                else:raise RuntimeError('upload dialog did not open')
                # Select and replace the local source path.
                for _ in range(30):mouse('mouse_move -40 -40')
                for _ in range(8):mouse('mouse_move 40 0')
                for _ in range(5):mouse('mouse_move 0 40')
                mouse('mouse_move 0 14');mouse('mouse_button 1');time.sleep(.15);mouse('mouse_button 0')
                mouse('sendkey ctrl-a');time.sleep(.2)
                for char in '/temp/gui-upload.txt':
                    mouse('sendkey '+{'/':'slash','-':'minus','.':'dot'}.get(char,char));time.sleep(.06)
                time.sleep(.5)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-upload.ppm')}})
                for _ in range(30):mouse('mouse_move -40 -40')
                for _ in range(12):mouse('mouse_move 40 0')
                for _ in range(8):mouse('mouse_move 0 40')
                mouse('mouse_move 0 25');mouse('mouse_button 1');time.sleep(.15);mouse('mouse_button 0')
                gui_deadline=time.monotonic()+45
                while time.monotonic()<gui_deadline:
                    text=processes[1][2].read_text(errors='replace')
                    if '[NETWORKVIEW] upload-state=2' in text:break
                    if '[NETWORKVIEW] upload-state=3' in text:raise RuntimeError('GUI upload failed')
                    time.sleep(.25)
                else:raise TimeoutError('GUI upload did not complete')
                def move_to(x,y):
                    for _ in range(30):mouse('mouse_move -40 -40')
                    while x or y:
                        dx=min(x,40);dy=min(y,40);mouse(f'mouse_move {dx} {dy}');x-=dx;y-=dy
                def click_at(x,y,button=1):
                    move_to(x,y);mouse(f'mouse_button {button}');time.sleep(.12);mouse('mouse_button 0');time.sleep(.5)
                def type_text(value):
                    mouse('sendkey ctrl-a');time.sleep(.15)
                    for char in value:mouse('sendkey '+{'-':'minus','.':'dot','/':'slash'}.get(char,char));time.sleep(.05)
                def wait_for(needle):
                    end=time.monotonic()+20
                    while time.monotonic()<end:
                        if needle in processes[1][2].read_text(errors='replace'):return
                        time.sleep(.25)
                    raise TimeoutError('missing GUI event: '+needle)
                click_at(580,345);click_at(120,475)
                wait_for('[NETWORKVIEW] action-dialog=6');time.sleep(1)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-mkdir.ppm')}})
                click_at(300,228);type_text('new-gui');click_at(430,293)
                wait_for('[NETWORKVIEW] action-result=6 status=0');time.sleep(2)
                click_at(120,165,2);click_at(135,201)
                wait_for('[NETWORKVIEW] action-dialog=7');click_at(300,228);type_text('renamed-gui');click_at(430,293)
                wait_for('[NETWORKVIEW] action-result=7 status=0');time.sleep(2)
                click_at(120,165,2);click_at(135,225)
                wait_for('[NETWORKVIEW] action-dialog=8');click_at(430,293)
                wait_for('[NETWORKVIEW] action-result=8 status=0')
                time.sleep(2)
                click_at(98,165);click_at(98,225)
                click_at(120,165,2);click_at(135,296)
                time.sleep(1);click_at(300,214);type_text('/temp/batch');click_at(480,345)
                wait_for('[NETWORKVIEW] batch-state=2 files=2')
                click_at(580,345)
                time.sleep(2);click_at(525,475);time.sleep(3)
                click_at(120,165,2);click_at(135,200)
                wait_for('[NETWORKVIEW] shortcut=PASS');time.sleep(3)
                click_at(720,62);time.sleep(2)
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-shortcut-desktop.ppm')}})
                move_to(44,370);mouse('mouse_button 1');time.sleep(.08);mouse('mouse_button 0')
                time.sleep(.1);mouse('mouse_button 1');time.sleep(.08);mouse('mouse_button 0')
                wait_for('[NETWORKVIEW] shortcut-open share=Public')
                end=time.monotonic()+20
                while time.monotonic()<end:
                    text=processes[1][2].read_text(errors='replace')
                    if '[NETWORKVIEW] remote-mode=2' in text.split('[NETWORKVIEW] shortcut-open share=Public')[-1]:break
                    time.sleep(.25)
                else:raise TimeoutError('shortcut did not open the shared directory')
                qmp(45211,{'execute':'screendump','arguments':{'filename':str(out/'browser-shortcut-open.ppm')}})
    finally:
        for proc,error,_ in processes:
            if proc.poll() is None:proc.terminate()
        for proc,error,_ in processes:
            try:proc.wait(timeout=5)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()
            error.close()
    if args.gui:
        from bfs4_journal import recover
        recover(Path(tempdir)/'node0.img')
        e=Editor(Path(tempdir)/'node0.img')
        try:
            assert e.contents('/TEMP/PUBLIC/gui-upload.txt')==b'abc','uploaded file differs'
            for path in ('/TEMP/PUBLIC/new-gui','/TEMP/PUBLIC/renamed-gui'):
                try:e.find(path)
                except FileNotFoundError:continue
                raise AssertionError('remote directory still exists: '+path)
        finally:e.fd.close()
        recover(Path(tempdir)/'node1.img')
        e=Editor(Path(tempdir)/'node1.img')
        try:
            directory=e.find('/SYSTEM/DESKTOP')
            candidates=[v[27].split(b'\0')[0].decode() for v in e.inodes.values() if v[1]==directory and
                        v[27].split(b'\0')[0].upper().startswith(b'RED-NODE-0-') and v[27].split(b'\0')[0].upper().endswith(b'.LAN')]
            assert len(candidates)==1,'desktop shortcut missing or duplicated'
            data=e.contents('/SYSTEM/DESKTOP/'+candidates[0])
            assert data[:6]==b'BKLS\x01\x00' and data[6:10]==bytes([10,9,0,10]) and b'Public' in data
            assert e.contents('/TEMP/BATCH/gui-upload.txt')==b'abc'
            assert e.contents('/TEMP/BATCH/hello.txt')==b'Hello LAN'
        finally:e.fd.close()
    (out/'result.json').write_text(json.dumps({'boots':2,'guest_read':'not run' if args.full else 'PASS',
        'mount_backend':'not run' if args.full else 'PASS',
        'provider_ipc':'PASS' if args.mount_provider else 'not run',
        'vfs_mount_read':'PASS' if args.mount_provider else 'not run',
        'vfs_native_exit_cleanup':'PASS' if args.mount_provider else 'not run',
        'disk_full_cleanup':'PASS' if args.full else 'not run',
        'gui_upload':'PASS' if args.gui else 'not run',
        'desktop_shortcut_create_and_open':'PASS' if args.gui else 'not run',
        'gui_batch_download':'PASS' if args.gui else 'not run',
        'physical_tested':False},indent=2)+'\n')
    print('Two-VM guest file read and reset: PASS')
