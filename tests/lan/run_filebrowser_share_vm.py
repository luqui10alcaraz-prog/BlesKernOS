#!/usr/bin/env python3
"""Exercise the folder share context action on a disposable BFS4 image."""
import argparse,json,shutil,socket,struct,subprocess,sys,tempfile,time
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor

parser=argparse.ArgumentParser();parser.add_argument('--base',type=Path,required=True);args=parser.parse_args()
subprocess.run(['make','-j4','build/stage2.bin','build/programs/filebrowser.o',
                'build/system/control/network.o','build/system/services/vision.o'],cwd=ROOT,check=True)
out=ROOT/'tests/lan/evidence/filebrowser-share';out.mkdir(parents=True,exist_ok=True)
(out/'result.json').unlink(missing_ok=True)
with tempfile.TemporaryDirectory(prefix='share-menu-',dir=ROOT/'build') as temp:
    disk=Path(temp)/'disk.img';shutil.copyfile(args.base,disk)
    with disk.open('r+b') as image:
        image.seek(512);image.write((ROOT/'build/stage2.bin').read_bytes())
        image.seek(9*512);image.write((ROOT/'build/kernel.bin').read_bytes())
    e=Editor(disk)
    for directory in ('/TEMP/LAN-SHARE-TEST/PUBLIC','/SYSTEM/PROGRAMS','/SYSTEM/CONTROL','/SYSTEM/USER/CONFIG'):
        e.mkdir(directory)
    for guest,source in {
        '/SYSTEM/PROGRAMS/FILE.BEX':'build/programs/filebrowser.o',
        '/SYSTEM/CONTROL/NETWORK.CPL':'build/system/control/network.o',
        '/SYSTEM/SERVICES/VISION.BEX':'build/system/services/vision.o',
    }.items():e.update(guest,(ROOT/source).read_bytes())
    name=b'Public';root=b'/TEMP/LAN-SHARE-TEST/PUBLIC';desc=b'Test'
    registry=b'BKSC'+bytes([1,0,1,0,1,len(name)])+struct.pack('>H',len(root))+bytes([len(desc)])+name+root+desc
    e.update('/SYSTEM/USER/CONFIG/SHARES.DAT',registry)
    e.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
        b'4|1|1|30|0|0|90000|File browser|/SYSTEM/PROGRAMS/FILE.BEX|/TEMP/LAN-SHARE-TEST|Test\n')
    e.finish()
    serial=out/'serial.log';serial.unlink(missing_ok=True);error=(out/'qemu.log').open('w')
    proc=subprocess.Popen(['qemu-system-i386','-accel','tcg','-m','128','-smp','1','-vga','std','-display','none',
        '-drive',f'file={disk},format=raw,if=ide','-serial',f'file:{serial}',
        '-qmp','tcp:127.0.0.1:45220,server=on,wait=off','-no-shutdown'],stdout=error,stderr=error)
    try:
        deadline=time.monotonic()+90
        while time.monotonic()<deadline:
            text=serial.read_text(errors='replace') if serial.exists() else ''
            if '[BKBOOT] DESKTOP RELEASED' in text and 'FILE.BEX' in text:time.sleep(4);break
            if proc.poll() is not None or 'simbolo no resuelto' in text:raise RuntimeError('guest failed')
            time.sleep(.5)
        else:raise TimeoutError('file browser did not start')
        with socket.create_connection(('127.0.0.1',45220),timeout=5) as conn:
            f=conn.makefile('rwb',buffering=0);f.readline()
            def execute(name,arguments=None):
                f.write((json.dumps({'execute':name,'arguments':arguments or {}})+'\n').encode())
                while True:
                    response=json.loads(f.readline())
                    if 'error' in response:raise RuntimeError(response)
                    if 'return' in response:return response['return']
            def mouse(command):execute('human-monitor-command',{'command-line':command})
            execute('qmp_capabilities')
            execute('screendump',{'filename':str(out/'folder.ppm')})
            for _ in range(30):mouse('mouse_move -40 -40')
            for _ in range(8):mouse('mouse_move 40 0')
            mouse('mouse_move 20 0')
            for _ in range(4):mouse('mouse_move 0 40')
            mouse('mouse_button 2');time.sleep(.15);mouse('mouse_button 0');time.sleep(1)
            execute('screendump',{'filename':str(out/'context.ppm')})
            mouse('mouse_move 10 145');mouse('mouse_button 1');time.sleep(.15);mouse('mouse_button 0')
            deadline=time.monotonic()+20
            while time.monotonic()<deadline:
                text=serial.read_text(errors='replace')
                if '[FILEBROWSER] share-config-open' in text and '[NETWORKCPL] share-path-argument' in text:break
                time.sleep(.25)
            else:raise RuntimeError('folder share action did not open the network panel')
            time.sleep(2);execute('screendump',{'filename':str(out/'share-panel.ppm')})
            for name in ('folder','context','share-panel'):
                Image.open(out/(name+'.ppm')).save(out/(name+'.png'))
            (out/'result.json').write_text(json.dumps({'context_action':'PASS','panel_argument':'PASS'},indent=2)+'\n')
            print('File browser share context: PASS')
    finally:
        if proc.poll() is None:proc.terminate()
        try:proc.wait(timeout=5)
        except subprocess.TimeoutExpired:proc.kill();proc.wait()
        error.close()
