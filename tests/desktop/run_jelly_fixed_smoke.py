#!/usr/bin/env python3
"""Run the real Jelly saver without VirGL, verify model pixels, motion and exit."""
import argparse
import json
import subprocess
import sys
import time
from pathlib import Path
from PIL import Image, ImageChops

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
from run_savers_audit import SaverUI

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base',type=Path,required=True)
    parser.add_argument('--saver',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--cpu',default='pentium3')
    args=parser.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    image=out/'guest.img';sock=Path('/tmp/bk-jelly-fixed-smoke.sock');serial=out/'boot.log'
    subprocess.run(['cp','--reflink=auto',str(args.base.resolve()),str(image)],check=True)
    editor=Editor(image)
    editor.update('/SYSTEM/SCREENS/SSJELLY.SCV',args.saver.read_bytes())
    editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',b'4|1|1|10|0|1|3000|Jelly test|/SYSTEM/SCREENS/SSJELLY.SCV||Jelly fallback\n')
    editor.update('/SYSTEM/USER/CONFIG/JELLY.INI',b'count=4\nvariation=2\n')
    editor.remove('/SYSTEM/USER/CONFIG/RECOVERY.NEXT');editor.finish()
    serial.unlink(missing_ok=True);sock.unlink(missing_ok=True)
    with (out/'qemu.log').open('w') as log:
        process=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu',args.cpu,
            '-m','256','-smp','1','-vga','std','-drive',f'file={image},format=raw,if=ide',
            '-display','none','-serial',f'file:{serial}','-qmp',f'unix:{sock},server=on,wait=off','-no-reboot'],stderr=log)
        try:
            deadline=time.monotonic()+180
            while time.monotonic()<deadline:
                text=serial.read_text(errors='replace') if serial.exists() else ''
                assert '[PANIC]' not in text and '[TASK] excepcion' not in text,text[-4000:]
                if '[SSJELLY:FIXED] model=' in text:break
                if process.poll() is not None:raise RuntimeError((out/'qemu.log').read_text())
                time.sleep(.5)
            else:raise TimeoutError(text[-5000:])
            ui=SaverUI(sock,out);time.sleep(2);ui.shot('01-active')
            first=Image.open(out/'01-active.png').convert('RGB')
            orange=sum(r>g and r>b and r>60 for r,g,b in first.getdata())
            changed=0
            for attempt in range(10):
                time.sleep(2);ui.shot('02-animation');second=Image.open(out/'02-animation.png').convert('RGB')
                changed=sum(p!=(0,0,0) for p in ImageChops.difference(first,second).getdata())
                if orange>100 and changed>1000:break
            assert orange>100,('model is not visible',orange)
            assert changed>1000,('model did not animate',changed)
            ui.key('esc')
            for attempt in range(80):
                text=serial.read_text(errors='replace')
                if '[SSJELLY:FIXED] closed frames=' in text:break
                time.sleep(.25)
            else:raise TimeoutError('Jelly did not close')
            ui.shot('03-closed')
            assert '[PANIC]' not in text and '[TASK] excepcion' not in text,text[-5000:]
            assert '[GLMARK2:NATIVE]' not in text,'Fallback unexpectedly launched VirGL'
            result={'pass':True,'cpu':args.cpu,'smp':1,'ram_mb':256,'display':[first.width,first.height],
                    'path':'original mesh/texture -> CPU vertex deformation -> Mesa 3.5 software -> GUI',
                    'model_colored_pixels':orange,'animated_pixels':changed,'physical_ati_exercised':False}
            (out/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
            ui.command('quit');process.wait(timeout=10);ui.stream.close();ui.socket.close()
        finally:
            if process.poll() is None:process.terminate();process.wait(timeout=10)
            sock.unlink(missing_ok=True);image.unlink(missing_ok=True)

if __name__=='__main__':main()
