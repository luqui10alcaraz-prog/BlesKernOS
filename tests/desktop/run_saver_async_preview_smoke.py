#!/usr/bin/env python3
"""Use the real CPL Configurar/Probar callback and native saver launch API."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time
from PIL import Image,ImageChops

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
from run_savers_audit import SaverUI


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base',type=Path,required=True)
    parser.add_argument('--saver-dir',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    (out/'result.json').unlink(missing_ok=True)
    image=out/'guest.img';sock=Path(f'/tmp/bk-saver-preview-{os.getpid()}.sock');serial=out/'boot.log'
    subprocess.run(['cp','--reflink=auto',str(args.base.resolve()),str(image)],check=True)
    editor=Editor(image)
    editor.update('/SYSTEM/SCREENS/SSPIPES.SCV',(args.saver_dir/'SSPIPES.SCV').read_bytes())
    editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
        b'4|1|1|10|0|1|3000|Display|/SYSTEM/CONTROL/DISPLAY.CPL||Async saver preview\n')
    editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI',
        b'enabled=0\ntimeout=300\npath=/SYSTEM/SCREENS/SSPIPES.SCV\n')
    editor.remove('/SYSTEM/USER/CONFIG/RECOVERY.NEXT');editor.finish()
    serial.unlink(missing_ok=True);sock.unlink(missing_ok=True)
    with (out/'qemu.log').open('w') as log:
        process=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','256','-smp','1',
            '-vga','std','-drive',f'file={image},format=raw,if=ide','-display','none','-serial',f'file:{serial}',
            '-qmp',f'unix:{sock},server=on,wait=off','-no-reboot'],stderr=log)
        try:
            deadline=time.monotonic()+180
            while time.monotonic()<deadline:
                text=serial.read_text(errors='replace') if serial.exists() else ''
                assert '[PANIC]' not in text and '[TASK] excepcion' not in text,text[-4000:]
                if '[DISPLAY] ready' in text:break
                if process.poll() is not None:raise RuntimeError((out/'qemu.log').read_text())
                time.sleep(.5)
            else:raise TimeoutError(text[-5000:])
            ui=SaverUI(sock,out);ui.calibrate();ui.click(210,67);time.sleep(2);ui.shot('01-saver-tab')
            ui.click(490,356);time.sleep(2);ui.shot('02-config')
            ui.click(200,337)
            active=None
            for attempt in range(40):
                time.sleep(.5);ui.shot('03-active')
                candidate=Image.open(out/'03-active.png').convert('RGB')
                if sum(max(pixel)<32 for pixel in candidate.getdata())>candidate.width*candidate.height*5//8:
                    active=candidate;break
            assert active is not None,'CPL Probar did not launch full-screen Pipes'
            time.sleep(2);ui.shot('04-animation');animated=Image.open(out/'04-animation.png').convert('RGB')
            changed=sum(p!=(0,0,0) for p in ImageChops.difference(active,animated).getdata())
            assert changed>300,('Pipes did not animate',changed)
            ui.key('esc');time.sleep(3);ui.shot('05-return-to-cpl')
            closed=Image.open(out/'05-return-to-cpl.png').convert('RGB')
            assert sum(max(pixel)<32 for pixel in closed.getdata())<closed.width*closed.height//2
            text=serial.read_text(errors='replace')
            assert '[PANIC]' not in text and '[TASK] excepcion' not in text,text[-4000:]
            result={'pass':True,'route':'Display.CPL Configurar -> Probar -> bk_screensaver_preview -> async launch',
                'saver':'SSPIPES','gzip':(args.saver_dir/'SSPIPES.SCV').read_bytes()[:2]==b'\x1f\x8b',
                'animated_pixels':changed,'physical_ati_exercised':False,'usb_latency_measured':False}
            (out/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
            ui.command('quit');process.wait(timeout=10);ui.stream.close();ui.socket.close()
        finally:
            if process.poll() is None:process.terminate();process.wait(timeout=10)
            sock.unlink(missing_ok=True);image.unlink(missing_ok=True)


if __name__=='__main__':main()
