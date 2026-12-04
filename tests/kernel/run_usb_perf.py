#!/usr/bin/env python3
"""Compare UHCI USB-root boots and checked native reads with old/new kernels."""
import argparse,hashlib,json,re,socket,subprocess,sys,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
import build_usb_image
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--base',type=Path,default=ROOT/'build/bleskernos-ata-user.img')
p.add_argument('--payload',type=Path,default=ROOT/'build')
p.add_argument('--out',type=Path,required=True)
p.add_argument('--controller',choices=['uhci','ehci'],default='uhci')
p.add_argument('--disk-bus',choices=['usb','ide'],default='usb',help='compare identical file workloads over USB or IDE')
p.add_argument('--ram',type=int,default=128,help='guest memory in MiB')
p.add_argument('--timeout',type=int,default=300,help='cold USB 1.1 root boots can require more time in TCG')
p.add_argument('--check-monitor',action='store_true',help='verify the Performance tab repaints over USB')
p.add_argument('--vm-perf',action='store_true',help='benchmark file mmap, first page touches and fork/wait instead of native reads')
p.add_argument('--storage-only',action='store_true',help='run storage verification without launching GUI applications')
a=p.parse_args();a.out=a.out.resolve();a.out.mkdir(parents=True,exist_ok=True)
if a.vm_perf and a.check_monitor:p.error('--vm-perf runs without the Performance Monitor')
if a.storage_only and (a.vm_perf or a.check_monitor):
 p.error('--storage-only checks the native read tests without the GUI')
base=a.out/'part.img';usb=a.out/'test.img';sock=Path('/tmp/bk-usb-perf-'+a.out.name+'.sock');sock.unlink(missing_ok=True)
subprocess.run(['cp','--reflink=auto',str(a.base),str(base)],check=True)
def payload(name):
 candidate=a.payload/name
 return candidate if candidate.exists() else ROOT/'build'/name
with base.open('r+b') as f:
 f.seek(512);f.write(payload('stage2.bin').read_bytes());f.seek(9*512);f.write(payload('kernel.bin').read_bytes())
obj=a.out/'usb_perf.o'
if a.vm_perf:
 obj=a.out/'vm-perf.elf'
 subprocess.run(['gcc','-m32','-march=pentium3','-Os','-ffreestanding','-nostdlib','-static','-no-pie',
                 '-fno-pie','-fno-stack-protector','-Wl,--build-id=none',str(ROOT/'tests/userland/wine_vm_perf.c'),'-o',str(obj)],check=True)
else:
 storage_flags=['-DUSBPERF_STORAGE_ONLY'] if a.storage_only else []
 subprocess.run(['gcc','-m32','-march=pentium3','-mfpmath=387','-mno-sse','-mno-sse2','-ffreestanding','-fno-builtin','-nostdlib','-nostdinc','-Os','-fno-pic','-fno-pie','-fno-stack-protector',*storage_flags,'-I'+str(ROOT),'-I'+str(ROOT/'kernel/libc/include'),'-c',str(ROOT/'tests/userland/usb_perf_smoke.c'),'-o',str(obj)],check=True)
def sha(path):
 digest=hashlib.sha256()
 with path.open('rb') as stream:
  for block in iter(lambda:stream.read(1024*1024),b''):digest.update(block)
 return digest.hexdigest()
(a.out/'artifacts.json').write_text(json.dumps({'base_sha256':sha(a.base),'kernel_sha256':sha(payload('kernel.bin')),'stage2_sha256':sha(payload('stage2.bin')),'fixture_sha256':sha(obj)},indent=2)+'\n')
e=Editor(base)
try:
 if a.vm_perf:
  e.mkdir('/SYSTEM/TEST')
  e.update('/SYSTEM/TEST/VMPERF.ELF',obj.read_bytes())
  e.update('/SYSTEM/TEST/VMIO.DAT',b''.join(bytes([page])*4096 for page in range(256)))
  startup=b'4|1|1|10|0|1|30000|Linux VM perf|/SYSTEM/TEST/VMPERF.ELF||VM isolation test\n'
 else:
  data=bytes((i*37+i//251)&255 for i in range(1048576));h=2166136261
  for b in data:h=((h^b)*16777619)&0xffffffff
  # The guest checksum is an independent check of transport integrity.
  assert h==0x7f65ea70,hex(h)
  if not a.storage_only:
   manager = a.payload/'processmanager.o'
   if not manager.exists(): manager = ROOT/'build/programs/processmanager.o'
   e.update('/SYSTEM/PROGRAMS/PROCESSMANAGER.BEX',manager.read_bytes())
  e.update('/SYSTEM/PROGRAMS/USBPERF.BEX',obj.read_bytes());e.update('/SYSTEM/PROGRAMS/USBPERF.DAT',data)
  e.update('/SYSTEM/PROGRAMS/USBSMALL.DAT',data);e.update('/SYSTEM/PROGRAMS/USBRANDOM.DAT',data)
  startup=b'4|1|1|10|0|1|30000|USB perf|/SYSTEM/PROGRAMS/USBPERF.BEX||USB transport test\n'
 e.update('/SYSTEM/USER/CONFIG/STARTUP.INI',startup);e.finish()
finally:
 e.fd.close()
if a.disk_bus=='usb':
 subprocess.run([sys.executable,str(ROOT/'tools/build_usb_image.py'),str(usb),str(base),str(ROOT/'build/mbr.bin')],check=True);base.unlink()
else:
 base.rename(usb)
serial=a.out/'boot.log';serial.unlink(missing_ok=True);start=time.monotonic()
disk_args=(['-device',('piix4-usb-uhci,id=usbhost' if a.controller=='uhci' else 'usb-ehci,id=usbhost'),'-drive',f'file={usb},format=raw,if=none,id=usbdisk',
 '-device','usb-storage,bus=usbhost.0,drive=usbdisk,bootindex=1'] if a.disk_bus=='usb' else ['-drive',f'file={usb},format=raw,if=ide'])
cmd=['qemu-system-i386','-accel','tcg','-cpu','pentium3','-smp','1','-m',str(a.ram),'-M','pc,usb=off',
 *disk_args,'-snapshot','-vga','std','-display','none',
 '-serial',f'file:{serial}','-qmp',f'unix:{sock},server=on,wait=off','-no-reboot','-no-shutdown']
(a.out/'command.json').write_text(json.dumps(cmd,indent=2)+'\n')
proc=subprocess.Popen(cmd,stderr=(a.out/'qemu.log').open('w'))
try:
 desktop_elapsed=None;deadline=start+a.timeout
 while time.monotonic()<deadline:
  log=serial.read_text(errors='replace') if serial.exists() else ''
  if desktop_elapsed is None and 'DESKTOP RELEASED' in log:desktop_elapsed=time.monotonic()-start
  if ('[VMPERF] DONE' if a.vm_perf else '[USBPERF] DONE') in log:break
  if a.vm_perf and '[VMPERF] FAIL' in log:raise RuntimeError('VM benchmark failed; see boot.log')
  if '[PANIC]' in log or 'PAGE FAULT' in log or '[TASK] excepcion' in log:raise RuntimeError('Guest fault')
  if proc.poll() is not None:raise RuntimeError('QEMU exited: '+(a.out/'qemu.log').read_text())
  time.sleep(.2)
 s=socket.socket(socket.AF_UNIX);s.settimeout(10);s.connect(str(sock));f=s.makefile('rwb',buffering=0);f.readline()
 def qmp(command,args=None):
  f.write((json.dumps({'execute':command,'arguments':args or {}})+'\n').encode())
  while True:
   r=json.loads(f.readline())
   if 'error' in r:raise RuntimeError(r)
   if 'return' in r:return r['return']
 qmp('qmp_capabilities');qmp('screendump',{'filename':str(a.out/'desktop.ppm')})
 monitor_changed=None
 if a.check_monitor:
  def hmp(command):return qmp('human-monitor-command',{'command-line':command})
  # Calibrate PS/2 position, using bounded packets like the desktop tests.
  for _ in range(25):hmp('mouse_move -40 -40');time.sleep(.025)
  position=[0,0]
  def click(x,y):
   while position!=[x,y]:
    dx=max(-40,min(40,x-position[0]));dy=max(-40,min(40,y-position[1]))
    hmp(f'mouse_move {dx} {dy}');position[0]+=dx;position[1]+=dy;time.sleep(.03)
   time.sleep(.15);hmp('mouse_button 1');time.sleep(.15)
   hmp('mouse_button 0');time.sleep(.5)
  click(200,38);click(250,72);time.sleep(2)
  qmp('screendump',{'filename':str(a.out/'monitor-a.ppm')});time.sleep(4)
  qmp('screendump',{'filename':str(a.out/'monitor-b.ppm')})
  from PIL import Image,ImageChops
  first=Image.open(a.out/'monitor-a.ppm').convert('RGB');second=Image.open(a.out/'monitor-b.ppm').convert('RGB')
  first.save(a.out/'monitor-a.png');second.save(a.out/'monitor-b.png')
  region=(80,100,700,420);pixels=list(first.crop(region).getdata())
  assert sum(1 for color in pixels if color==(0,0,0))>10000,'Performance graphs were not opened'
  monitor_changed=sum(1 for color in ImageChops.difference(first.crop(region),second.crop(region)).getdata() if color!=(0,0,0))
  assert monitor_changed>20,'Performance graphs did not advance'
 qmp('quit');proc.wait(timeout=10);s.close()
 log=serial.read_text(errors='replace')
 if a.vm_perf:
  phases=[{'phase':phase,'elapsed_ms':int(ms),'operations':int(count)} for phase,ms,count in
          re.findall(r'\[VMPERF\] phase=([a-z-]+) elapsed_ms=(\d+) operations=(\d+)',log)]
  expected=[('map-file',1),('touch-file',256)]*4+[('touch-anon',256),('fork-wait',32)]
  root='usb0' if a.disk_bus=='usb' else 'ata0'
  passed=('[VMPERF] DONE PASS' in log and f'Montado {root} OK' in log and
          [(p['phase'],p['operations']) for p in phases]==expected)
  result={'pass':passed,'ram_mib':a.ram,'disk_bus':a.disk_bus,'phases':phases}
  (a.out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
  print(json.dumps(result,indent=2))
  if not passed:raise RuntimeError('VM benchmark incomplete; see boot.log')
  sys.exit(0)
 result={'disk_bus':a.disk_bus,'ram_mib':a.ram,'controller':a.controller if a.disk_bus=='usb' else None,'desktop_wall_seconds':desktop_elapsed,'reads':[{'pass':int(p),'bytes':int(b),'ticks':int(t),'hz':int(hz),'valid':int(v)} for p,b,h,t,hz,v in re.findall(r'USBPERF\] pass=(\d+) bytes=(\d+) hash=(?:0x)?([0-9a-fA-F]+) ticks=(\d+) hz=(\d+) valid=(\d+)',log)],'pass':'[USBPERF] DONE result=PASS' in log,'root_usb':'Montado usb0 OK' in log}
 result['small_reads']=[{'mode':mode,'bytes':int(b),'ticks':int(t),'hz':int(hz),'valid':int(v)} for mode,b,t,hz,v in re.findall(r'USBPERF:SMALL\] mode=(\w+) bytes=(\d+) ticks=(\d+) hz=(\d+) valid=(\d+)',log)]
 if a.check_monitor:result['monitor_changed_pixels']=monitor_changed
 (a.out/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2));assert result['pass'] and (a.disk_bus!='usb' or result['root_usb']) and len(result['reads'])==2 and all(r['valid'] for r in result['reads']) and len(result['small_reads'])==2 and all(r['valid'] for r in result['small_reads']),'storage test did not pass; see boot.log'
finally:
 if proc.poll() is None:proc.terminate();proc.wait(timeout=10)
 sock.unlink(missing_ok=True);usb.unlink(missing_ok=True)
