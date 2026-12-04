#!/usr/bin/env python3
"""Check the VFS provider gate in a disposable BlesKernOS VM."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--base',type=Path,required=True)
p.add_argument('--evidence-dir',type=Path,required=True)
p.add_argument('--provider-bex',type=Path,help='use the production provider instead of the gate test provider')
p.add_argument('--verify-default',action='store_true',help='verify that the installed provider is disabled by default')
args=p.parse_args()
if args.verify_default and not args.provider_bex:p.error('--verify-default requires --provider-bex')
out=args.evidence_dir.resolve()
out.mkdir(parents=True,exist_ok=False)
subprocess.run(['make','-j4','build/stage2.bin'],cwd=ROOT,check=True)
with tempfile.TemporaryDirectory(prefix='vfs-gate-',dir=ROOT/'build') as temp:
    temp=Path(temp);image=temp/'guest.img';shutil.copyfile(args.base,image)
    flags=['gcc','-m32','-march=pentium3','-ffreestanding','-fno-builtin',
           '-nostdlib','-nostdinc','-Os','-fno-pic','-fno-pie','-fno-stack-protector',
           '-Isdk/include','-c']
    for name,extra in (('provider',['-DPROVIDER_SERVICE']),('application',[])):
        if name=='provider' and args.provider_bex:continue
        source='tests/lan/guest_vfs_provider_default.c' if args.verify_default and name=='application' else 'tests/lan/guest_vfs_provider_gate.c'
        subprocess.run(flags+extra+[source,'-o',str(temp/(name+'.o'))],cwd=ROOT,check=True)
    with image.open('r+b') as disk:
        disk.seek(512);disk.write((ROOT/'build/stage2.bin').read_bytes())
        disk.seek(9*512);disk.write((ROOT/'build/kernel.bin').read_bytes())
    editor=Editor(image)
    try:
        for directory in ('/SYSTEM/SERVICES','/SYSTEM/PROGRAMS','/SYSTEM/USER/CONFIG'):
            editor.mkdir(directory)
        provider=args.provider_bex.resolve() if args.provider_bex else temp/'provider.o'
        editor.update('/SYSTEM/SERVICES/LANMOUNT.BEX',provider.read_bytes())
        editor.update('/SYSTEM/PROGRAMS/VFSGATE.BEX',(temp/'application.o').read_bytes())
        startup=(b'4|1|1|30|0|0|90000|VFS default test|/SYSTEM/PROGRAMS/VFSGATE.BEX||Default test\n' if args.verify_default else
          b'4|1|1|20|1|0|90000|VFS test|/SYSTEM/SERVICES/LANMOUNT.BEX||Provider gate test\n'
          b'5|1|1|30|0|0|90000|VFS application test|/SYSTEM/PROGRAMS/VFSGATE.BEX||Application gate test\n')
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',startup)
        editor.finish()
    finally:
        if not editor.fd.closed:editor.fd.close()
    serial=out/'serial.log'
    with (out/'qemu.log').open('w') as error:
        proc=subprocess.Popen(['qemu-system-i386','-accel','tcg','-m','128','-smp','1',
            '-drive',f'file={image},format=raw,if=ide','-vga','std','-display','none',
            '-serial',f'file:{serial}','-no-shutdown'],cwd=ROOT,stdout=error,stderr=error)
        try:
            deadline=time.monotonic()+150
            while time.monotonic()<deadline:
                log=serial.read_text(errors='replace') if serial.exists() else ''
                if any(x in log for x in ('[PANIC]','[VFSGATE] provider=FAIL','[VFSGATE] application=FAIL','[VFSGATE] default=FAIL','simbolo no resuelto')):
                    raise RuntimeError('guest failed; inspect '+str(serial))
                if ('[VFSGATE] default=PASS' in log if args.verify_default else
                    (args.provider_bex or '[VFSGATE] provider=PASS' in log) and '[VFSGATE] application=PASS' in log):
                    print('VFS provider '+('disabled by default' if args.verify_default else 'authorization')+' in QEMU: PASS');break
                if proc.poll() is not None:raise RuntimeError('QEMU exited')
                time.sleep(.5)
            else:raise TimeoutError('provider gate test timed out; inspect '+str(serial))
        finally:
            proc.terminate()
            try:proc.wait(timeout=5)
            except subprocess.TimeoutExpired:proc.kill();proc.wait()
