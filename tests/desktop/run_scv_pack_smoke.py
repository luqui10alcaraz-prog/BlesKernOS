#!/usr/bin/env python3
"""Run actual compact/gzip SCV entrypoints on disposable std-VGA guests."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time
from PIL import Image, ImageChops

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
from run_savers_audit import SaverUI


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base',type=Path,required=True)
    parser.add_argument('--saver-dir',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--raw',action='store_true',help='use compact ELF .raw.SCV rather than gzip .SCV')
    parser.add_argument('--savers',nargs='+',choices=['SSLOGO','SSPIPES','SSBALLS','SSJELLY'],
                        default=['SSLOGO','SSPIPES','SSBALLS','SSJELLY'])
    args=parser.parse_args()
    args.out.mkdir(parents=True,exist_ok=True)
    (args.out/'result.json').unlink(missing_ok=True)
    results=[]
    for saver in args.savers:
        out=args.out.resolve()/saver;out.mkdir(parents=True,exist_ok=True)
        (out/'result.json').unlink(missing_ok=True)
        image=out/'guest.img';serial=out/'boot.log';sock=Path(f'/tmp/bk-packed-{os.getpid()}.sock')
        source=args.saver_dir/(saver+('.raw.SCV' if args.raw and saver!='SSLOGO' else '.SCV'))
        subprocess.run(['cp','--reflink=auto',str(args.base.resolve()),str(image)],check=True)
        editor=Editor(image);editor.update('/SYSTEM/SCREENS/'+saver+'.SCV',source.read_bytes())
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
            f'4|1|1|10|0|1|3000|SCV pack smoke|/SYSTEM/SCREENS/{saver}.SCV||Native entry test\n'.encode())
        editor.update('/SYSTEM/USER/CONFIG/JELLY.INI',b'count=4\nvariation=2\n')
        editor.remove('/SYSTEM/USER/CONFIG/RECOVERY.NEXT');editor.finish()
        serial.unlink(missing_ok=True);sock.unlink(missing_ok=True)
        with (out/'qemu.log').open('w') as log:
            process=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3',
                '-m','256','-smp','1','-vga','std','-drive',f'file={image},format=raw,if=ide',
                '-display','none','-serial',f'file:{serial}','-qmp',f'unix:{sock},server=on,wait=off',
                '-no-reboot'],stderr=log)
            try:
                deadline=time.monotonic()+180
                while time.monotonic()<deadline:
                    text=serial.read_text(errors='replace') if serial.exists() else ''
                    assert '[PANIC]' not in text and '[TASK] excepcion' not in text,text[-4000:]
                    if 'DESKTOP RELEASED' in text:break
                    if process.poll() is not None:raise RuntimeError((out/'qemu.log').read_text())
                    time.sleep(.5)
                else:raise TimeoutError(text[-5000:])
                time.sleep(15);ui=SaverUI(sock,out);ui.shot('01-active')
                first=Image.open(out/'01-active.png').convert('RGB')
                colored=sum(r>g and r>b and r>60 for r,g,b in first.getdata())
                black=sum(max(pixel)<32 for pixel in first.getdata())
                if saver=='SSJELLY':assert colored>100,('Jelly model missing',colored)
                elif saver=='SSBALLS':
                    scene=sum(max(p)<32 or max(p)-min(p)>32 for p in first.getdata())
                    assert scene>first.width*first.height*3//4,('Balls scene missing',scene)
                else:assert black>first.width*first.height*5//8,('Saver not covering desktop',black)
                changed=0
                for attempt in range(10):
                    time.sleep(2);ui.shot('02-animation');second=Image.open(out/'02-animation.png').convert('RGB')
                    changed=sum(p!=(0,0,0) for p in ImageChops.difference(first,second).getdata())
                    if changed>300:break
                assert changed>300,('No animation',saver,changed)
                ui.key('esc');time.sleep(3);ui.shot('03-closed')
                closed=Image.open(out/'03-closed.png').convert('RGB')
                closed_black=sum(max(pixel)<32 for pixel in closed.getdata())
                assert closed_black<first.width*first.height//2,('Desktop not restored',closed_black)
                assert sum(p!=(0,0,0) for p in ImageChops.difference(second,closed).getdata())>first.width*first.height//3
                text=serial.read_text(errors='replace')
                assert '[PANIC]' not in text and '[TASK] excepcion' not in text,text[-4000:]
                if saver=='SSJELLY':assert '[SSJELLY:FIXED] closed frames=' in text
                result={'pass':True,'saver':saver,'source':str(source),'gzip':source.read_bytes()[:2]==b'\x1f\x8b',
                    'cpu':'pentium3','smp':1,'ram_mb':256,'display':[first.width,first.height],
                    'animated_pixels':changed,'closed_black_pixels':closed_black,'physical_ati_exercised':False}
                (out/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
                results.append(result)
                ui.command('quit');process.wait(timeout=10);ui.stream.close();ui.socket.close()
            finally:
                if process.poll() is None:process.terminate();process.wait(timeout=10)
                image.unlink(missing_ok=True);sock.unlink(missing_ok=True)
    digest=hashlib.sha256()
    with args.base.open('rb') as image_file:
        for block in iter(lambda:image_file.read(1024*1024),b''):digest.update(block)
    (args.out/'result.json').write_text(json.dumps({'pass':True,'base':str(args.base),
        'base_sha256':digest.hexdigest(),'results':results,'physical_ati_exercised':False},indent=2)+'\n')


if __name__=='__main__':main()
