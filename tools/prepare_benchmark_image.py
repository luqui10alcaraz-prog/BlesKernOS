#!/usr/bin/env python3
"""Update an isolated image with the benchmark and rebuilt LBS client bridges.

The complete client set is required when SYSTEM.LBS gains a host import.
Never writes the source image or a physical disk.
"""
import argparse, hashlib, json, re, subprocess, sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import bfs4
from bfs4_update import Editor
from lbs_payload import application_payloads
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--base',type=Path,default=ROOT/'build/dell-usb-cache-fix/bleskernos-ata-dell-cache-fix.img')
p.add_argument('--out',type=Path,default=ROOT/'build/benchmark-v2')
p.add_argument('--name',default='benchmark-v2',help='artifact suffix')
a=p.parse_args()
if not re.fullmatch(r'[A-Za-z0-9-]+',a.name): p.error('invalid artifact name')
out=a.out.resolve(); out.mkdir(parents=True,exist_ok=True)
image=out/f'bleskernos-ata-{a.name}.img'
if a.base.resolve()==image: p.error('source must differ from destination')
subprocess.run(['make','build/stage2.bin'],cwd=ROOT,check=True)
subprocess.run(['cp','--reflink=auto',str(a.base),str(image)],check=True)
files=application_payloads(include_developer=True)
sdk_headers={
    '/SYSTEM/SDK/INCLUDE/BLESKERNOS_API.H':ROOT/'sdk/include/bleskernos_api.h',
    '/SYSTEM/SDK/INCLUDE/BLESKERNOS_BENCHMARK.H':ROOT/'sdk/include/bleskernos_benchmark.h',
}
files.update(sdk_headers)
files['/SYSTEM/SERVICES/VISION.BEX']=ROOT/'build/system/services/vision.o'
for src in (ROOT/'build/system/libs/native').glob('*.LBS'):
    files['/SYSTEM/'+src.name]=src
editor=Editor(image); manifest=[]
for guest,src in files.items():
    try: editor.find(guest)
    except FileNotFoundError:
        if guest not in sdk_headers: continue
        # Only install SDK additions when this edition already has its SDK.
        try: editor.find('/SYSTEM/SDK/INCLUDE')
        except FileNotFoundError: continue
    data=src.read_bytes(); editor.update(guest,data)
    manifest.append({'guest':guest,'size':len(data),'sha256':hashlib.sha256(data).hexdigest()})
editor.finish()
kernel=(ROOT/'build/kernel.bin').read_bytes(); stage=(ROOT/'build/stage2.bin').read_bytes()
assert len(kernel)<=1280*1024 and len(stage)<=4096
with image.open('r+b') as fd:
    fd.seek(512); fd.write(stage.ljust(4096,b'\0'))
    fd.seek(9*512); fd.write(kernel.ljust(1280*1024,b'\0'))
bfs4.check(image)
editor=Editor(image)
for entry in manifest:
    assert hashlib.sha256(editor.contents(entry['guest'])).hexdigest()==entry['sha256'],entry['guest']
editor.fd.close()
usb=out/f'bleskernos-usb-{a.name}.img'
subprocess.run([sys.executable,str(ROOT/'tools/build_usb_image.py'),str(usb),str(image),str(ROOT/'build/mbr.bin')],check=True)
with usb.open('rb') as fd:
    fd.seek(2048*512+9*512); assert fd.read(len(kernel))==kernel
assert usb.stat().st_size<=4030464*512
(out/'image-verification.json').write_text(json.dumps({'passed':True,'stage2_sha256':hashlib.sha256(stage).hexdigest(),'kernel_bytes':len(kernel),'kernel_sha256':hashlib.sha256(kernel).hexdigest(),'usb_bytes':usb.stat().st_size,'usb_sha256':hashlib.file_digest(usb.open('rb'),'sha256').hexdigest(),'payloads':manifest},indent=2)+'\n')
print(image); print(usb)
