#!/usr/bin/env python3
"""Boot an isolated disposable clone and measure idle RAM or exercise native apps/colors."""
import argparse,json,re,socket,subprocess,sys,time,zlib,struct
from pathlib import Path
from hashlib import sha256
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
import bfs4
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--base',type=Path,default=ROOT/'build/bleskernos-ata-user.img')
p.add_argument('--kernel-bin',type=Path,default=ROOT/'build/kernel.bin',help='isolated kernel for A/B regression tests')
p.add_argument('--stage2-bin',type=Path,default=ROOT/'build/stage2.bin',help='Stage 2 built for the selected kernel')
p.add_argument('--ram',type=int,default=32)
p.add_argument('--swap-working-set-mib',type=int,choices=[6,8],default=6)
swap_choice=p.add_mutually_exclusive_group()
swap_choice.add_argument('--swap',action='store_true',help='attach a freshly formatted isolated swap disk')
swap_choice.add_argument('--swap-file',action='store_true',help='reserve a swap file inside the isolated system disk')
p.add_argument('--smoke',action='store_true')
p.add_argument('--vision-fault',action='store_true',help='install a test-only Vision that faults while holding frame locks')
p.add_argument('--fixture',choices=['ram','raster','preferences','benchmark','gfxbench','idle','quake','swap','runtime','filesystem','vision','vm','hardening','network','confined','shares','lanregistry','audio','driverimports','printing','framebuffer','usbinput','printerfamily'],default='ram')
p.add_argument('--runtime-case',type=int,choices=range(1,34),help='run one ABI case; default runs the complete suite')
p.add_argument('--accel',default='tcg')
p.add_argument('--cpu',default='qemu32,+rdrand')
p.add_argument('--smp',type=int,default=1)
p.add_argument('--network',action='store_true')
p.add_argument('--network-dns-test',action='store_true',help='also require guest resolution of example.com; needs working upstream DNS')
p.add_argument('--network-device',default='rtl8139')
p.add_argument('--drivers-from-build',action='store_true')
p.add_argument('--default-devices',action='store_true',help='retain QEMU automatic devices when testing file swap')
p.add_argument('--device',action='append',default=[])
p.add_argument('--audiodev',help='explicit QEMU audio backend, useful with -nodefaults')
p.add_argument('--cdrom',type=Path,help='attach an installer ISO read-only')
p.add_argument('--installed',action='store_true',help='test the existing image without replacing its kernel')
p.add_argument('--vga',default='std')
p.add_argument('--boot-bpp',type=int,choices=[8,16,32],help='assemble an isolated Stage2 diagnostic profile')
p.add_argument('--machine',default='pc')
p.add_argument('--out',type=Path,default=ROOT/'tests/kernel/evidence/ram32-2026-10-10')
a=p.parse_args()
if a.boot_bpp and a.installed:p.error('--boot-bpp requires patching the isolated kernel/Stage2 image')
if a.vision_fault and (a.installed or not a.smoke or a.fixture!='vision'):p.error('--vision-fault requires --smoke --fixture vision and a rebuilt image')
tag=f'{a.ram}m-{a.vga}-'+('smoke' if a.smoke else 'idle')+('-before' if a.installed else '')
marker='PREFTEST' if a.fixture=='preferences' else 'RAMTEST'
if a.fixture=='benchmark':marker='BENCHTEST';tag+='-benchmark'
if a.fixture=='gfxbench':marker='GFXBENCHTEST';tag+='-gfxbench'
if a.fixture=='idle':marker='IDLETEST';tag+='-idle'
if a.fixture=='raster':marker='RASTERTEST';tag+='-raster'
if a.fixture=='preferences':tag+='-preferences'
if a.fixture=='quake':marker='QUAKETEST';tag+='-quake'
if a.fixture=='runtime':marker='RUNTIMETEST';tag+='-runtime'
if a.fixture=='vm':marker='VMMETATEST';tag+='-vm'
if a.fixture in ('network','confined','shares','lanregistry','audio','driverimports','printing','framebuffer','usbinput','printerfamily'):marker='DRIVERTEST';tag+='-'+a.fixture+'-'+a.network_device
if a.fixture=='hardening':marker='HARDENINGTEST';tag+='-hardening'
if a.runtime_case:
 assert a.fixture=='runtime','--runtime-case requires --fixture runtime'
 tag+='-case'+str(a.runtime_case)
if a.fixture=='filesystem':marker='FSTEST';tag+='-filesystem'
if a.fixture=='vision':marker='VISIONTEST';tag+='-vision'+('-fault' if a.vision_fault else '')
if a.fixture=='swap':marker='SWAPTEST';tag+='-swap'+('-file' if a.swap_file else '-on' if a.swap else '-off')
if a.boot_bpp:tag+='-bpp'+str(a.boot_bpp)
out=a.out/tag;out.mkdir(parents=True,exist_ok=True)
image=out/'test.img';sock=Path('/tmp/bk-ram-'+tag+'-'+format(zlib.crc32(str(a.out.resolve()).encode()),'x')+'.sock');sock.unlink(missing_ok=True)
subprocess.run(['cp','--reflink=auto',str(a.base),str(image)],check=True)
if not a.installed:
 if a.kernel_bin.resolve()==ROOT/'build/kernel.bin' and a.stage2_bin.resolve()==ROOT/'build/stage2.bin':
  subprocess.run(['make','build/stage2.bin'],cwd=ROOT,check=True)
 stage_data=a.stage2_bin.read_bytes()
 kernel=a.kernel_bin.read_bytes()
 if a.boot_bpp:
  profile=out/'stage2-profile.bin'
  subprocess.run(['nasm','-f','bin','-DKERNEL_SECTORS='+str((len(kernel)+511)//512),
                  '-DKERNEL_CHECKSUM='+str(sum(kernel)&0xffffffff),
                  '-DVBE_BOOT_BPP='+str(a.boot_bpp),str(ROOT/'boot/stage2.asm'),'-o',str(profile)],check=True)
  stage_data=profile.read_bytes();assert len(stage_data)==4096
 with image.open('r+b') as f:
  f.seek(512);f.write(stage_data)
  f.seek(9*512);f.write(kernel.ljust(1280*1024,b'\0'))
 e=Editor(image)
 for target,source in [('/SYSTEM/DRIVERS/PS2MOUSE.DVR','build/system/drivers/PS2MOUSE.DVR'),('/SYSTEM/SERVICES/VISION.BEX','build/system/services/vision.o'),('/SYSTEM/CONTROL/DISPLAY.CPL','build/system/control/display.o'),('/SYSTEM/CONTROL/MOUSE.CPL','build/system/control/mouse.o'),('/SYSTEM/PROGRAMS/FILE.BEX','build/programs/filebrowser.o'),('/SYSTEM/PROGRAMS/TEXTEDITOR.BEX','build/programs/texteditor.o'),('/SYSTEM/PROGRAMS/PROCESSMANAGER.BEX','build/programs/processmanager.o')]:
  e.update(target,(ROOT/source).read_bytes())
 if a.vision_fault:
  subprocess.run(['make','build/tests/vision_fault.o'],cwd=ROOT,check=True)
  e.update('/SYSTEM/SERVICES/VISION.BEX',(ROOT/'build/tests/vision_fault.o').read_bytes())
 if a.drivers_from_build:
  for driver in sorted((ROOT/'build/system/drivers').glob('*.DVR')):e.update('/SYSTEM/DRIVERS/'+driver.name,driver.read_bytes())
 e.finish()
if a.smoke:
 obj=out/'ram_smoke.o'
 fixture_source={'ram':'ram_smoke.c','raster':'lowram_raster_smoke.c','preferences':'display_preferences_smoke.c','benchmark':'perf_smoke.c','gfxbench':'gfx_bench_smoke.c','idle':'idle_smoke.c','quake':'quake_smoke.c','swap':'swap_smoke.c','runtime':'runtime_smoke.c','filesystem':'bfs4_smoke.c','vision':'vision_restart_smoke.c','vm':'vm_metadata_smoke.c','hardening':'kernel_hardening_smoke.c','network':'legacy_network_smoke.c','confined':'confined_files_smoke.c','shares':'lan_shares_smoke.c','lanregistry':'lan_service_registration_smoke.c','audio':'legacy_audio_smoke.c','driverimports':'legacy_import_smoke.c','printing':'legacy_print_smoke.c','framebuffer':'legacy_framebuffer_smoke.c','usbinput':'usb_input_smoke.c','printerfamily':'print_family_smoke.c'}[a.fixture]
 subprocess.run(['gcc','-m32','-march=pentium3','-mfpmath=387','-mno-sse','-mno-sse2','-ffreestanding','-fno-builtin','-nostdlib','-nostdinc','-Os','-fno-pic','-fno-pie','-fno-stack-protector','-I'+str(ROOT),'-I'+str(ROOT/'kernel/libc/include'),'-I'+str(ROOT/'sdk/include'),'-DRUNTIME_CASE='+str(a.runtime_case or 0),'-DNETWORK_VERIFY_DNS='+str(int(a.network_dns_test)),'-DVISION_EXPECT_FAULT='+str(int(a.vision_fault)),'-DSWAP_EXPECT_ENABLED='+str(int(a.swap or a.swap_file)),'-c',str(ROOT/'tests/userland'/fixture_source),'-o',str(obj)],check=True)
 gfx=out/'gfx_context_smoke.elf'
 subprocess.run(['gcc','-m32','-Os','-fno-pie','-no-pie','-fno-stack-protector','-fno-asynchronous-unwind-tables','-nostdlib','-static','-Wl,--build-id=none',str(ROOT/'tests/userland/gfx_context_smoke.c'),'-o',str(gfx)],check=True)
 if a.fixture=='runtime':
  runtime=ROOT/'build/phase12-runtime/WINEGATE'
  e=Editor(image)
  for directory in ['bin','lib']:
   for source in sorted((runtime/directory).iterdir()):
    if source.is_file():
     e.update('/WINEGATE/'+directory+'/'+source.name,source.read_bytes())
     if directory=='bin':e.update('/WINEGATE/bin/'+source.name.upper()+'.ELF',source.read_bytes())
  e.update('/WINEGATE/pc-large.dat',bytes([37])*(9*1024*1024))
  e.finish()
 if a.fixture=='swap':
  swap_elf=out/'swap_pressure.elf'
  subprocess.run(['gcc','-m32','-Os','-fno-pie','-no-pie','-fno-stack-protector','-fno-asynchronous-unwind-tables','-nostdlib','-static','-Wl,--build-id=none','-DSWAP_PRESSURE_MIB='+str(a.swap_working_set_mib),str(ROOT/'tests/userland/swap_pressure.c'),'-o',str(swap_elf)],check=True)
  e=Editor(image);e.update('/SYSTEM/PROGRAMS/SWAPTEST.ELF',swap_elf.read_bytes());e.finish()
 if a.fixture=='vm':
  vm_elf=out/'vm_metadata.elf'
  subprocess.run(['gcc','-m32','-Os','-fno-pie','-no-pie','-fno-stack-protector','-fno-asynchronous-unwind-tables','-nostdlib','-static','-Wl,--build-id=none',str(ROOT/'tests/userland/vm_metadata_linux.c'),'-o',str(vm_elf)],check=True)
  e=Editor(image);e.update('/SYSTEM/PROGRAMS/VMMETA.ELF',vm_elf.read_bytes());e.finish()
 e=Editor(image);e.update('/SYSTEM/PROGRAMS/GFXALLOC.ELF',gfx.read_bytes());e.update('/SYSTEM/PROGRAMS/RAMTEST.BEX',obj.read_bytes())
 if a.fixture=='lanregistry':e.update('/SYSTEM/SERVICES/LANFILES.BEX',(ROOT/'build/system/services/lanfiles.o').read_bytes())
 if a.fixture=='confined':
  e.mkdir('/TEMP/LAN-CONFINED/ROOT');e.mkdir('/TEMP/LAN-CONFINED/OUT');e.mkdir('/TEMP/LAN-CONFINED/ANCHOR')
  e.update('/TEMP/LAN-CONFINED/ROOT/inside.txt',b'inside')
  e.update('/TEMP/LAN-CONFINED/OUT/secret.txt',b'secret')
  e.update('/TEMP/LAN-CONFINED/ANCHOR/original.txt',b'inside')
  for name,target in [('link-in',b'inside.txt'),('link-out',b'/TEMP/LAN-CONFINED/OUT/secret.txt'),('link-dir',b'/TEMP/LAN-CONFINED/OUT'),('link-del',b'/TEMP/LAN-CONFINED/OUT/secret.txt')]:
   path='/TEMP/LAN-CONFINED/ROOT/'+name;e.update(path,target)
   inode=e.find(path);v=e.inodes[inode];v[3]=bfs4.MODE_LINK|0o777;v[28]=0
   raw=bytearray(struct.pack(bfs4.INODE_FORMAT,*v));struct.pack_into('<I',raw,248,bfs4.crc(raw))
   e.table[inode*256:(inode+1)*256]=raw
 if a.fixture=='quake':
  quake=ROOT/'extras/Quake-BlesKernOS-Standalone'
  e.mkdir('/QUAKE/ID1');e.update('/QUAKE/QUAKE.O',(quake/'build/QUAKE.O').read_bytes())
  e.update('/QUAKE/ID1/PAK0.PAK',(quake/'pak0.pak').read_bytes())
 if a.fixture=='printerfamily':
  provider=out/'PRINTFAKE.DVR'
  subprocess.run(['gcc','-m32','-Os','-ffreestanding','-fno-builtin','-nostdlib','-nostdinc','-fno-pie','-fno-pic','-fno-stack-protector','-I'+str(ROOT/'kernel/libc/include'),'-c',str(ROOT/'tests/userland/print_family_provider.c'),'-o',str(provider)],check=True)
  e.update('/SYSTEM/DRIVERS/PRINTFAKE.DVR',provider.read_bytes())
  e.update('/SYSTEM/PRINTERS/FAMAUTO.BPD',b'[Printer]\nId=FAMAUTO\nLanguage=AUTO\nTransport=LPT\nPort=FAKEPRN1\nDPI=300\n')
 if a.fixture=='printing':e.update('/SYSTEM/PRINTERS/ZJSTEST.BPD',b'[Printer]\nId=ZJSTEST\nLanguage=ZJS\nTransport=FILE\nOutput=/TEMP/PRINT\nExtension=ZJS\nDPI=600\n')
 e.update('/SYSTEM/USER/CONFIG/STARTUP.INI',b'4|1|1|10|0|1|30000|RAM test|/SYSTEM/PROGRAMS/RAMTEST.BEX||Native memory test\n');e.finish()
if a.swap_file:
 subprocess.run([sys.executable,str(ROOT/'tools/install_swap_file.py'),str(image),'--mib','32'],check=True)
elif a.fixture=='swap' and not a.swap:
 e=Editor(image);e.remove('/SYSTEM/SWAP.BKS');e.finish()
serial=out/'boot.log';serial.unlink(missing_ok=True)
swap_disk=out/'swap.img'
swap_disk.unlink(missing_ok=True)
swap_args=[]
if a.swap:
 subprocess.run([sys.executable,str(ROOT/'tools/mkswap_image.py'),str(swap_disk),'--mib','32'],check=True)
 swap_args=['-drive',f'file={swap_disk},format=raw,if=ide,index=2']
proc=subprocess.Popen(['qemu-system-i386','-machine',a.machine,'-accel',a.accel,'-cpu',a.cpu,'-smp',str(a.smp),'-drive',f'file={image},format=raw,if=ide','-m',str(a.ram),'-vga',a.vga,'-display','none','-serial',f'file:{serial}','-qmp',f'unix:{sock},server=on,wait=off','-no-reboot','-no-shutdown']+(['-nodefaults'] if a.swap_file and not a.default_devices else [])+swap_args+(['-audiodev',a.audiodev] if a.audiodev else [])+[arg for device in a.device for arg in ['-device',device]]+(['-nic','none'] if a.network else [])+(['-netdev','user,id=net0','-device',a.network_device+',netdev=net0'] if a.network else [])+(['-drive',f'file={a.cdrom.resolve()},format=raw,media=cdrom,if=ide'] if a.cdrom else []),stderr=(out/'qemu.log').open('w'))
try:
 input_sent=False
 deadline=time.monotonic()+(1800 if a.fixture=='runtime' else 900 if a.fixture=='swap' else 300 if a.fixture=='vision' else 150);done=False
 while time.monotonic()<deadline:
  log=serial.read_text(errors='replace') if serial.exists() else ''
  if a.fixture=='usbinput' and not input_sent and '[DRIVERTEST] USBINPUT WAIT' in log:
   with socket.socket(socket.AF_UNIX) as control:
    control.settimeout(5);control.connect(str(sock));stream=control.makefile('rwb',buffering=0);stream.readline()
    def input_command(execute,arguments=None):
     stream.write((json.dumps({'execute':execute,'arguments':arguments or {}})+'\n').encode())
     while True:
      response=json.loads(stream.readline())
      if 'error' in response:raise RuntimeError(response)
      if 'return' in response:return response['return']
    input_command('qmp_capabilities')
    input_command('human-monitor-command',{'command-line':'sendkey a 200'})
    input_command('human-monitor-command',{'command-line':'mouse_move 25 13'})
    stream.close()
   input_sent=True
  done=f'[{marker}] DONE' in log if a.smoke else ('[RAM:IDLE]' in log if not a.installed else 'DESKTOP RELEASED' in log)
  if done:break
  if 'simbolo no resuelto' in log or '[PANIC]' in log or ('[TASK] excepcion' in log and not a.vision_fault):raise RuntimeError('Guest failed; see '+str(serial))
  if proc.poll() is not None:raise RuntimeError('QEMU exited: '+(out/'qemu.log').read_text())
  time.sleep(.2)
 time.sleep(4)
 s=socket.socket(socket.AF_UNIX);s.settimeout(10);s.connect(str(sock));f=s.makefile('rwb',buffering=0);f.readline()
 def cmd(name,arguments=None):
  f.write((json.dumps({'execute':name,'arguments':arguments or {}})+'\n').encode())
  while True:
   r=json.loads(f.readline())
   if 'error' in r:raise RuntimeError(r)
   if 'return' in r:return r['return']
 cmd('qmp_capabilities');cmd('screendump',{'filename':str(out/'desktop.ppm')})
 Image.open(out/'desktop.ppm').save(out/'desktop.png')
 cmd('quit');s.close();proc.wait(timeout=10)
 if a.fixture=='printing':
  from bfs4_journal import recover
  recover(image) # QMP power-off may interrupt an unrelated metadata transaction.
  e=Editor(image)
  (out/'ZJSTEST.ZJS').write_bytes(e.contents('/TEMP/PRINT/ZJSTEST.ZJS'))
  e.fd.close()
 log=serial.read_text(errors='replace')
 # SMP serial writes can interleave the release message. The engine runs
 # only after release; together with the idle sample it independently proves
 # that boot reached the operating desktop, without treating a torn log as a
 # successful guest operation.
 desktop_started='DESKTOP RELEASED' in log or ('compositor y ventanas CPL=3' in log and '[RAM:IDLE]' in log)
 # A deferred-start diagnostic is emitted even when Wine never starts.
 # Keep rejecting every other boot marker, including unknown messages.
 wine_boot_started=any('[WINE:BOOT]' in line and
                       line.strip()!='[WINE:BOOT] deferred until Windows program launch'
                       for line in log.splitlines())
 result={'ram_mib':a.ram,'backend':a.vga,'desktop_started':desktop_started,'completed':done,
         'kernel_sha256':None if a.installed else sha256(kernel).hexdigest(),
         'wine_boot_started':wine_boot_started,
         'smoke_pass':(f'[{marker}] DONE result=PASS' in log) if a.smoke else None,
         'memory':{},'depths':[int(n) for n in re.findall(r'RAMTEST:DEPTH\] bpp=(\d+) result=PASS',log)]}
 for stage,values in re.findall(r'\[RAM:(DESKTOP|IDLE)\] ([^\n]+)',log):
  result['memory'][stage]={k:int(v) for k,v in re.findall(r'(\w+)=(\d+)',values)}
 if a.smoke and a.fixture=='preferences':
  result['colors']=[{'wanted':int(w),'actual':int(c)} for w,c in re.findall(r'PREFTEST:DEPTH\] wanted=(\d+) actual=(\d+)',log)]
  assert log.count('[VISION:PREFS] applied')>=2,'Vision did not consume desktop preferences'
 if a.fixture=='gfxbench':
  names=['CPU-RAM-fill','CPU-RAM-copy','CPU-RAM-scroll-between-buffers','CPU-RAM-triangle-Z16']
  result['gfxbench_timing_resolved']=all(re.search(r'\[GFXBENCH\] '+re.escape(name)+r' status=PASS iterations=\d+ wall_us=[1-9]\d*',log) for name in names)
  result['gfxbench_route_verified']=('[GFXDIAG] hardware-cursor=' in log and
     ('[GFXBENCH] GPU SKIP:' in log or '[GFXBENCH] GPU pixel checks PASS' in log))
  result['smoke_pass']=result['smoke_pass'] and result['gfxbench_timing_resolved'] and result['gfxbench_route_verified']
 (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
 print(json.dumps(result,indent=2))
 if a.fixture=='framebuffer' and a.vga=='cirrus':
  assert '[LEGACYFB] Cirrus' in log,'Cirrus colors alone do not prove the historical-family driver activated'
 assert done and result['desktop_started'],'Desktop/test did not finish'
 assert not a.smoke or result['smoke_pass'],'Native smoke test failed'
 if a.smoke and a.fixture=='quake':
  assert 'Quake Initialized' in log and '[quake] ERROR:' not in log,'Quake engine did not initialize'
 if a.vision_fault:
  injected=re.findall(r'VISION:FAULTTEST\] injecting UD2 while holding frame locks pid=(\d+)',log)
  faults=re.findall(r'\[TASK\] excepcion Ring 3 int=(\d+) error=\w+ eip=\w+ pid=(\d+)',log)
  assert len(injected)==1 and faults==[('6',injected[0])], 'Unexpected or missing server exception'
 assert not wine_boot_started,'Wine started at boot'
 assert 'PAGE FAULT' not in log and '[PANIC]' not in log,'Kernel fault'
finally:
 if proc.poll() is None:proc.terminate();proc.wait(timeout=10)
 sock.unlink(missing_ok=True);image.unlink(missing_ok=True);swap_disk.unlink(missing_ok=True)
