#!/usr/bin/env python3
"""Observe the installed bootstrap first boot on a QEMU snapshot."""
import argparse
import json
import os
import shutil
from pathlib import Path
import socket
import subprocess
import time

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--disk',type=Path,required=True)
p.add_argument('--iso',type=Path,help='leave this read-only installation CD in the drive')
p.add_argument('--out',type=Path,required=True)
p.add_argument('--timeout',type=int,default=240)
p.add_argument('--ram',type=int,default=256)
p.add_argument('--walk',action='store_true',help='walk the wizard to the summary without starting installation')
p.add_argument('--install',action='store_true',help='copy the disk and complete the wizard on that copy')
a=p.parse_args();disk=a.disk.resolve(strict=True);out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
if a.install:
 a.walk=True
 copied=out/'installed-disk.img';shutil.copyfile(disk,copied);disk=copied
sock=Path('/tmp')/f'bk-firstboot-{os.getpid()}.sock'
serial=out/'boot.log'
cd_args=['-drive',f'file={a.iso.resolve(strict=True)},format=raw,if=ide,index=2,media=cdrom,readonly=on'] if a.iso else []
cmd=['qemu-system-i386','-accel','tcg','-cpu','pentium3','-smp','1','-m',str(a.ram),
     *([] if a.install else ['-snapshot']),'-drive',f'file={disk},format=raw,if=ide','-vga','std','-display','none',
     *cd_args,'-boot','c',
     '-serial',f'file:{serial}','-qmp',f'unix:{sock},server=on,wait=off',
     '-nic','none','-no-reboot','-no-shutdown']
(out/'command.json').write_text(json.dumps(cmd,indent=2)+'\n')
with (out/'qemu.log').open('w') as log:
 proc=subprocess.Popen(cmd,stdout=log,stderr=log)
 try:
  end=time.monotonic()+a.timeout
  while not sock.exists():
   if proc.poll() is not None or time.monotonic()>end:raise RuntimeError('QMP unavailable')
   time.sleep(.1)
  s=socket.socket(socket.AF_UNIX);s.settimeout(20);s.connect(str(sock));f=s.makefile('rwb',buffering=0);f.readline()
  def qmp(name,arguments=None):
   f.write((json.dumps({'execute':name,'arguments':arguments or {}})+'\n').encode())
   while True:
    response=json.loads(f.readline())
    if 'error' in response:raise RuntimeError(response['error'])
    if 'return' in response:return response['return']
  qmp('qmp_capabilities')
  while time.monotonic()<end:
   text=serial.read_text(errors='replace') if serial.exists() else ''
   if '[PANIC]' in text:raise RuntimeError('guest panic')
   if '[SETUP] START.INI solicita' in text and '[BKBOOT] VISION ONLINE' in text:
    time.sleep(8);qmp('screendump',{'filename':str(out/'firstboot.ppm')})
    if a.walk:
     def hmp(command):return qmp('human-monitor-command',{'command-line':command})
     for _ in range(25):hmp('mouse_move -40 -40');time.sleep(.025)
     position=[0,0]
     def click(x,y):
      while position != [x,y]:
       dx=max(-40,min(40,x-position[0]));dy=max(-40,min(40,y-position[1]))
       hmp(f'mouse_move {dx} {dy}');position[0]+=dx;position[1]+=dy;time.sleep(.03)
      hmp('mouse_button 1');time.sleep(.15);hmp('mouse_button 0');time.sleep(2)
     click(560,497);qmp('screendump',{'filename':str(out/'license.ppm')})
     click(250,377);click(560,497);qmp('screendump',{'filename':str(out/'identity.ppm')})
     click(560,497);qmp('screendump',{'filename':str(out/'datetime.ppm')})
     click(560,497);qmp('screendump',{'filename':str(out/'components.ppm')})
     click(560,497);qmp('screendump',{'filename':str(out/'summary.ppm')})
     if a.install:
      click(560,497)
      end=time.monotonic()+a.timeout
      while time.monotonic()<end:
       text=serial.read_text(errors='replace')
       if '[SETUP:APP] installation complete; worker done' in text:break
       if '[SETUP:BKL3] ERROR' in text or '[PANIC]' in text:raise RuntimeError('installation error; inspect boot.log')
       if proc.poll() is not None:raise RuntimeError('QEMU exited during extraction')
       time.sleep(1)
      else:raise TimeoutError('package extraction')
      time.sleep(3);qmp('screendump',{'filename':str(out/'complete.ppm')})
    scope='first-boot extraction observed; guest has not been rebooted' if a.install else 'first-boot wizard screenshot only; no completion'
    (out/'result.json').write_text(json.dumps({'result':'observed','scope':scope,'ram_mib':a.ram,
                                               'cd_present':bool(a.iso)},indent=2)+'\n')
    qmp('quit');proc.wait(timeout=20);s.close();break
   if proc.poll() is not None:raise RuntimeError('QEMU exited')
   time.sleep(.5)
  else:raise TimeoutError('firstboot wizard markers')
 finally:
  if proc.poll() is None:proc.terminate();proc.wait(timeout=20)
  sock.unlink(missing_ok=True)
