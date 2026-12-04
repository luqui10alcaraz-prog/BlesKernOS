#!/usr/bin/env python3
"""Notepad/TinyX input and clipboard through a real restarted Ring-3 compositor."""
import argparse,json,os,re,socket,struct,subprocess,sys,time
from pathlib import Path
from PIL import Image,ImageChops
from wine_gui_publication import has_published_client
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor
HEAP_ALLOCATION_FAILURE=re.compile(r'^\[MM\] ERROR: sin memoria![^\r\n]*',re.M)
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--base',type=Path,default=ROOT/'build/bleskernos-ata-user.img')
p.add_argument('--out',type=Path,default=ROOT/'tests/kernel/evidence/phase4-wine-ui')
p.add_argument('--ram',type=int,default=512);p.add_argument('--smp',type=int,default=2)
p.add_argument('--accel',choices=['kvm','tcg'],default='kvm',help='TCG permits validation when /dev/kvm is unavailable')
p.add_argument('--cpu',help='default: host with KVM, pentium3 with TCG')
p.add_argument('--no-cpu-debug',action='store_true',help='omit expensive QEMU interrupt traces for functional validation')
p.add_argument('--lifecycle',action='store_true',help='measure sampled memory over normal Notepad close and reopen; no compositor restart')
p.add_argument('--interactive-timing',action='store_true',help='measure host launch-observation to first verified typed glyph during lifecycle; includes QMP/input overhead')
p.add_argument('--skip-close-memory-samples',action='store_true',help='complete the lifecycle after verified close without the two delayed memory samples')
p.add_argument('--io-timeline',action='store_true',help='record diagnostic QMP I/O snapshots every 15 s during startup, including failure')
p.add_argument('--startup-cpu-profile',action='store_true',help='sample CPU0 registers during launch; diagnostic, not a latency benchmark')
p.add_argument('--cycles',type=int,default=2,help='number of close/reopen cycles with --lifecycle (1-5)')
p.add_argument('--timeout',type=int,default=900,help='seconds for initial guest startup and UI observations that lack a per-stage timeout')
p.add_argument('--sample-timeout',type=int,default=60,help='seconds allowed for each lifecycle memory sample after requesting it')
p.add_argument('--frame-owners',action='store_true',help='attribute VM frames at the lifecycle samples, pausing the guest for diagnosis')
p.add_argument('--memory-audit',action='store_true',help='capture physical ownership before and during Wine startup and UI activity')
p.add_argument('--zero-page-audit',action='store_true',help='count all-zero private anonymous frames in memory-audit snapshots')
p.add_argument('--observe-heap-pressure',action='store_true',help='continue lifecycle checks after heap allocation failures and report them separately')
p.add_argument('--wine-debug',default='err+all');p.add_argument('--vga',default='std')
p.add_argument('--disk-bus',choices=['ide','ahci','usb-uhci'],default='ide',help='boot the prepared ATA copy via IDE, AHCI or USB UHCI')
p.add_argument('--disk-cache',choices=['writeback','none'],help='use the disposable image directly with this QEMU host cache policy')
p.add_argument('--disk-read-bps',type=int,default=0,help='limit boot disk read bytes per second (0 disables)')
p.add_argument('--disk-read-iops',type=int,default=0,help='limit boot disk read operations per second (0 disables)')
p.add_argument('--disk-read-delay-ms',type=int,help='serve the disposable disk via nbdkit with fixed read latency (0 for NBD control)')
p.add_argument('--disk-limit-after-desktop',action='store_true',help='apply byte/IOPS read limits by QMP after the desktop is released')
p.add_argument('--swap-mib',type=int,default=0,help='attach a newly created disposable ATA swap disk (1-1024 MiB; IDE boot only)')
p.add_argument('--kernel-dir',type=Path,help='use saved kernel.bin/kernel.elf/stage2.bin for reproducible comparisons')
p.add_argument('--lbs-launcher',choices=['program','cpl'],help='launch through migrated native WINE.BEX or WINE.CPL in the base image')
p.add_argument('--winecfg',action='store_true',help='measure real winecfg property-page repaint instead of Notepad')
p.add_argument('--tinyx',type=Path,help='install this TinyX only in the disposable image')
p.add_argument('--vision',type=Path,help='install this Vision service only in the disposable image')
p.add_argument('--latency-samples',type=int,default=0,help='measure key to displayed glyph before the functional checks (1-32)')
p.add_argument('--latency-only',action='store_true',help='finish after the latency measurements')
p.add_argument('--launch-failure',action='store_true',help='launch a missing EXE and verify that the busy cursor clears')
p.add_argument('--startup-probe',action='store_true',help='verify shared busy cursor until the first Wine window')
p.add_argument('--startup-only',action='store_true',help='record first Wine window and exit without typing or clipboard checks')
p.add_argument('--startup-target',help='absolute guest EXE or BAT path for --startup-only')
p.add_argument('--startup-title',help='title substring to match for --startup-target; defaults to the target basename')
p.add_argument('--startup-settle',type=float,default=0,
               help='also capture the target window after this many seconds')
p.add_argument('--winemine-game',action='store_true',help='open the bundled WineMine, reveal a tile and reset the board with F2')
p.add_argument('--fresh-prefix',action='store_true',help='remove the prefix and its C: tree from the disposable image and verify native wineboot initialization')
p.add_argument('--load-latency',action='store_true',help='measure F7 to native window repaint while Wine starts')
p.add_argument('--load-probe',action='store_true',help='capture blocked task/lock state after the first native repaint timeout; diagnostic only')
p.add_argument('--profile-w3',action='store_true',help='read aggregate counters from an isolated W3 kernel')
p.add_argument('--input-probe',action='store_true',help='also time native queue routing and TinyX consumption through QMP')
a=p.parse_args();out=a.out.resolve()
if a.disk_read_bps<0 or a.disk_read_iops<0:p.error('read limits must be nonnegative')
if a.disk_read_delay_ms is not None and (a.disk_read_delay_ms<0 or a.disk_cache=='none'):
 p.error('NBD read delay must be nonnegative and cannot use direct host file cache mode')
read_limits=bool(a.disk_read_bps or a.disk_read_iops)
if a.disk_limit_after_desktop and not read_limits:p.error('desktop throttling requires a byte or IOPS limit')
direct_image=bool(a.disk_cache or a.disk_read_delay_ms is not None or
                  (read_limits and not a.disk_limit_after_desktop))
if (direct_image or read_limits) and out.exists():p.error('storage experiments require a new output directory')
if a.sample_timeout<=0:p.error('--sample-timeout must be positive')
cpu=a.cpu or ('host' if a.accel=='kvm' else 'pentium3')
if a.winemine_game:
 if a.startup_target:p.error('--winemine-game selects its own EXE')
 a.startup_only=True
 a.startup_target='/SYSTEM/WINE/WINDOWS/SYSTEM32/WINEMINE.EXE'
if (a.lifecycle or a.fresh_prefix or a.startup_only or a.swap_mib) and out.exists():p.error('--lifecycle, --fresh-prefix, --startup-only and --swap-mib require a new output directory')
if a.swap_mib<0 or a.swap_mib>1024:p.error('--swap-mib must be between 1 and 1024, or 0 to disable')
if a.swap_mib and a.disk_bus!='ide':p.error('--swap-mib currently requires IDE boot')
if a.lifecycle and (a.winecfg or a.lbs_launcher or a.latency_samples or a.startup_only or a.startup_probe or a.load_latency or a.input_probe):p.error('--lifecycle must run separately from other measurement modes')
if a.lifecycle and not 1<=a.cycles<=5:p.error('--cycles must be 1-5')
if (a.frame_owners or a.memory_audit) and not a.lifecycle:p.error('frame ownership requires --lifecycle')
if a.observe_heap_pressure and not a.lifecycle:p.error('--observe-heap-pressure requires --lifecycle')
if a.zero_page_audit and not a.memory_audit:p.error('--zero-page-audit requires --memory-audit')
if a.interactive_timing and not a.lifecycle:p.error('--interactive-timing requires --lifecycle')
if a.skip_close_memory_samples and not a.lifecycle:
 p.error('--skip-close-memory-samples requires --lifecycle')
if a.timeout<1:p.error('--timeout must be positive')
out.mkdir(parents=True,exist_ok=True)
if not 0<=a.latency_samples<=32:p.error('--latency-samples must be between 0 and 32')
if a.latency_only and not a.latency_samples:p.error('--latency-only requires --latency-samples')
if a.input_probe and not a.latency_samples:p.error('--input-probe requires --latency-samples')
if a.launch_failure and not a.startup_probe:p.error('--launch-failure requires --startup-probe')
if a.startup_only and (a.latency_samples or a.launch_failure):p.error('--startup-only cannot measure typing or launch failure')
if a.startup_target and (not a.startup_only or a.winecfg or
                         not a.startup_target.startswith('/') or Path(a.startup_target).suffix.lower() not in ('.exe','.bat')):
 p.error('--startup-target requires --startup-only and an absolute guest EXE or BAT path')
if a.startup_title and not a.startup_target:p.error('--startup-title requires --startup-target')
if not 0<=a.startup_settle<=60 or (a.startup_settle and not a.startup_target):
 p.error('--startup-settle requires --startup-target and a delay from 0 to 60 seconds')
if a.load_latency and (a.startup_probe or a.launch_failure):p.error('--load-latency must run separately from busy cursor checks')
if a.load_probe and not a.load_latency:p.error('--load-probe requires --load-latency')
if a.lbs_launcher=='cpl' and not a.winecfg:p.error('--lbs-launcher cpl requires --winecfg')
vision=a.vision.resolve(strict=True) if a.vision else ROOT/'build/system/services/vision.o'
subprocess.run(['make',*([] if a.kernel_dir else ['build/stage2.bin']),*([] if a.vision else ['build/system/services/vision.o']),'build/system/drivers/PS2MOUSE.DVR'],cwd=ROOT,check=True)
kernel_dir=a.kernel_dir.resolve() if a.kernel_dir else ROOT/'build'
obj=out/'wine_gui_smoke.o'
fixture=ROOT/'tests/userland/wine_gui_smoke.c'
if a.launch_failure or a.winecfg or a.startup_target:
 fixture=out/'wine_gui_smoke.c'
 target=a.startup_target or ('winecfg' if a.winecfg else '/WINEGATE/no-such-startup-test.exe')
 fixture.write_text((ROOT/'tests/userland/wine_gui_smoke.c').read_text().replace(
     '"/SYSTEM/WINE/WINDOWS/SYSTEM32/NOTEPAD.EXE"',json.dumps(target)))
if a.lbs_launcher:
 fixture_source=fixture.read_text().replace('/WINEGATE/bin/wine-phase4.ELF','/SYSTEM/PROGRAMS/WINE.BEX' if a.lbs_launcher=='program' else '/SYSTEM/CONTROL/WINE.CPL')
 fixture=out/'wine_gui_lbs.c';fixture.write_text(fixture_source)
subprocess.run(['gcc','-m32','-march=pentium3','-mfpmath=387','-mno-sse','-mno-sse2','-ffreestanding','-fno-builtin','-nostdlib','-nostdinc','-Os','-DWINE_UI_MEMORY_AUDIT='+str(int(a.memory_audit)),'-DWINE_UI_LIFECYCLE='+str(int(a.lifecycle)),'-DWINE_UI_LOAD_PROBE='+str(int(a.load_latency)),'-DWINE_UI_QUIET='+str(int(bool(a.lifecycle or a.latency_samples or a.startup_probe or a.startup_only or a.load_latency or a.winecfg))),'-fno-pic','-fno-pie','-fno-stack-protector','-I'+str(ROOT),'-I'+str(ROOT/'kernel/libc/include'),'-iquote',str(ROOT/'tests/userland'),'-c',str(fixture),'-o',str(obj)],check=True)
if a.lifecycle:
 probe=out/'classic-probe.elf'
 subprocess.run(['gcc','-m32','-Os','-fno-pie','-no-pie','-fno-stack-protector','-fno-asynchronous-unwind-tables','-nostdlib','-static','-Wl,--build-id=none',str(ROOT/'tests/userland/wine_memory_probe.c'),'-o',str(probe)],check=True)
# Compile structure offsets from the actual production headers. Observation is
# through QMP physical RAM in the disposable VM, not a new guest debug syscall.
offsets=out/'offsets.c';offsets.write_text('''#include "gui/gui.h"
extern int printf(const char *,...);
#define O(type,member) ((unsigned)__builtin_offsetof(type,member))
int main(void){printf("%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u",O(gui_desktop_t,first_window),O(gui_desktop_t,mouse_x),O(gui_desktop_t,mouse_y),sizeof(gui_window_t),O(gui_window_t,bounds),O(gui_window_t,title),O(gui_window_t,next),O(gui_window_t,visible),O(gui_window_t,listed),O(gui_window_t,owner_pid),O(gui_window_t,controller_pid),O(gui_window_t,stream_pixels),O(gui_window_t,stream_width),GUI_BORDER_SIZE,GUI_TITLEBAR_HEIGHT,O(gui_desktop_t,cursor_busy_count),O(gui_desktop_t,focused_window),O(gui_window_t,stream_ready));}
''')
subprocess.run(['gcc','-m32','-I'+str(ROOT),str(offsets),'-o',str(out/'offsets')],check=True)
keys=['first','mouse_x','mouse_y','window_size','bounds','title','next','visible','listed','owner','controller','stream','stream_width','border','title_height','busy_count','focused_window','stream_ready']
layout=dict(zip(keys,map(int,subprocess.check_output([str(out/'offsets')],text=True).split())))
symbols=subprocess.check_output(['nm',str(kernel_dir/'kernel.elf')],text=True)
(out/'loaded-kernel.nm').write_text(symbols)
__import__('shutil').copyfile(kernel_dir/'kernel.elf',out/'loaded-kernel.elf')
desktop_address=int(re.search(r'^([0-9a-f]+) b g_desktop$',symbols,re.M)[1],16)
# Diagnostic-only build changes logging, retaining the production launcher path.
launcher_source=out/'wine-launch.c'
launcher_source.write_text((ROOT/'ports/tinyx/wine-launch.c').read_text().replace('diagnostics = getenv("BLES_WINE_DIAGNOSTICS")','diagnostics = 1 || getenv("BLES_WINE_DIAGNOSTICS")').replace('WINEDEBUG=-all','WINEDEBUG='+a.wine_debug))
launcher=out/'wine-launch-test.ELF'
subprocess.run(['gcc','-m32','-O2','-no-pie','-I'+str(ROOT/'ports/tinyx'),'-Wl,--disable-new-dtags','-Wl,--dynamic-linker=/WINEGATE/lib/ld-linux.so.2','-Wl,-rpath,/WINEGATE/lib',str(launcher_source),'-o',str(launcher),'-L/usr/lib/i386-linux-gnu','-l:libX11.so.6','-l:libXfixes.so.3'],check=True)
image=out/'test.img';subprocess.run(['cp','--reflink=auto',str(a.base),str(image)],check=True)
with image.open('r+b') as f:
 f.seek(512);f.write((kernel_dir/'stage2.bin').read_bytes())
 kernel=(kernel_dir/'kernel.bin').read_bytes();f.seek(9*512);f.write(kernel.ljust(1280*1024,b'\0'))
e=Editor(image);e.update('/SYSTEM/DRIVERS/PS2MOUSE.DVR',(ROOT/'build/system/drivers/PS2MOUSE.DVR').read_bytes());e.update('/WINEGATE/bin/wine-phase4.ELF',launcher.read_bytes());e.update('/SYSTEM/SERVICES/VISION.BEX',vision.read_bytes());e.update('/SYSTEM/PROGRAMS/WINEUITEST.BEX',obj.read_bytes());e.update('/SYSTEM/USER/CONFIG/STARTUP.INI',b'4|1|1|10|0|1|30000|Wine UI test|/SYSTEM/PROGRAMS/WINEUITEST.BEX||Disposable Notepad test\n');e.update('/SYSTEM/USER/CONFIG/SCREENSV.INI',b'enabled=0\ntimeout=3600\npath=/SYSTEM/SCREENS/SSPIPES.SCV\n');e.finish()
if a.fresh_prefix:
 e=Editor(image)
 e.remove('/WINEGATE/prefix')
 e.remove('/SYSTEM/WINE')
 e.finish()
if a.lifecycle:
 e=Editor(image);e.mkdir('/SYSTEM/TEST');e.update('/SYSTEM/TEST/CLASSICPROBE.ELF',probe.read_bytes());e.finish()
if a.lbs_launcher:
 e=Editor(image);e.update('/WINEGATE/bin/wine-launch.ELF',launcher.read_bytes());e.finish()
if a.tinyx:
 e=Editor(image);e.update('/WINEGATE/bin/XFBDEV',a.tinyx.read_bytes());e.finish()
boot_image=image
if a.disk_bus=='usb-uhci':
 subprocess.run(['make','build/mbr.bin'],cwd=ROOT,check=True)
 boot_image=out/'test-usb.img'
 subprocess.run([sys.executable,str(ROOT/'tools/build_usb_image.py'),str(boot_image),str(image),
                 str(ROOT/'build/mbr.bin')],check=True)
swap_image=out/'swap.img' if a.swap_mib else None
if swap_image:
 subprocess.run([sys.executable,str(ROOT/'tools/mkswap_image.py'),str(swap_image),'--mib',str(a.swap_mib)],check=True)
if a.lifecycle or a.startup_only or a.fresh_prefix or a.swap_mib:
 import hashlib
 def file_sha(path):
  h=hashlib.sha256()
  with Path(path).open('rb') as stream:
   for block in iter(lambda:stream.read(1024*1024),b''):h.update(block)
  return h.hexdigest()
 artifacts={
     'base_image_sha256':file_sha(a.base),
     'diagnostic_image_sha256':file_sha(boot_image),
     'stage2_sha256':file_sha(kernel_dir/'stage2.bin'),
     'kernel_sha256':file_sha(kernel_dir/'kernel.bin'),
     'kernel_elf_sha256':file_sha(kernel_dir/'kernel.elf'),
     'fixture_sha256':file_sha(obj),
     'probe_sha256':file_sha(probe) if a.lifecycle else None,
     'launcher_sha256':file_sha(launcher),
     'vision_sha256':file_sha(vision),
     'fresh_prefix':a.fresh_prefix,
     'disk_bus':a.disk_bus,
     'swap_mib':a.swap_mib,
     'swap_image_sha256':file_sha(swap_image) if swap_image else None,
     'method':'loaded boot files and native fixtures recorded before booting disposable copy',
 }
 (out/'artifacts.json').write_text(json.dumps(artifacts,indent=2)+'\n')
sock=Path('/tmp/bk-wine-ui-'+str(__import__('os').getpid())+'.sock');serial=out/'boot.log';serial.unlink(missing_ok=True)
nbd_sock=sock.with_suffix('.nbd')
drive_file=f'nbd+unix:///?socket={nbd_sock}' if a.disk_read_delay_ms is not None else boot_image
drive=f'file={drive_file},format=raw'
if direct_image:
 drive+=f',cache={a.disk_cache or "writeback"}'
 if read_limits and not a.disk_limit_after_desktop:
  drive+=f',bps_rd={a.disk_read_bps},iops_rd={a.disk_read_iops}'
if a.disk_bus=='ide':
 disk_args=['-drive',f'{drive},if=ide']
 if swap_image:disk_args+=['-drive',f'file={swap_image},format=raw,if=ide,index=2']
else:
 disk_args=['-drive',f'{drive},if=none,id=osdisk']
 if a.disk_bus=='ahci':
  disk_args+=['-device','ich9-ahci,id=ahci','-device','ide-hd,drive=osdisk,bus=ahci.0']
 else:
  disk_args+=['-device','piix3-usb-uhci,id=usb','-device','usb-storage,bus=usb.0,drive=osdisk,bootindex=1']
debug_args=[] if a.no_cpu_debug else ['-d','int,cpu_reset,guest_errors','-D',str(out/'cpu-debug.log')]
command=['qemu-system-i386','-accel',a.accel,'-cpu',cpu,'-smp',str(a.smp),'-m',str(a.ram),*disk_args,*([] if direct_image else ['-snapshot']),'-vga',a.vga,'-display','none','-serial',f'file:{serial}','-qmp',f'unix:{sock},server=on,wait=off','-nodefaults',*debug_args,'-no-reboot','-no-shutdown']
(out/'qemu-command.json').write_text(json.dumps(command,indent=2)+'\n')
proc=None
nbd=None
try:
 if a.disk_read_delay_ms is not None:
  nbd_command=['nbdkit','--foreground','-U',str(nbd_sock),'--filter=delay','file',
               str(boot_image),f'delay-read={a.disk_read_delay_ms}ms']
  (out/'nbdkit-command.json').write_text(json.dumps(nbd_command,indent=2)+'\n')
  with (out/'nbdkit.log').open('w') as nbd_log:
   nbd=subprocess.Popen(nbd_command,stderr=nbd_log)
  ready=time.monotonic()+10
  while not nbd_sock.exists():
   if nbd.poll() is not None:raise RuntimeError((out/'nbdkit.log').read_text())
   if time.monotonic()>ready:raise TimeoutError('nbdkit socket startup')
   time.sleep(.05)
 with (out/'qemu.log').open('w') as qemu_log:
  proc=subprocess.Popen(command,stderr=qemu_log)
 deadline=time.monotonic()+a.timeout
 while not sock.exists():
  if proc.poll() is not None:raise RuntimeError((out/'qemu.log').read_text())
  if time.monotonic()>deadline:raise TimeoutError('QMP startup')
  time.sleep(.1)
 s=socket.socket(socket.AF_UNIX)
 s.settimeout(max(1.0,deadline-time.monotonic()))
 s.connect(str(sock));f=s.makefile('rwb',buffering=0);f.readline()
 s.settimeout(15)
 def cmd(name,arguments=None):
  f.write((json.dumps({'execute':name,'arguments':arguments or {}})+'\n').encode())
  while True:
   r=json.loads(f.readline())
   if 'event' in r:
    with (out/'qmp-events.jsonl').open('a') as events:events.write(json.dumps(r)+'\n')
   if 'error' in r:
    if name=='cont':
     registers=[]
     for cpu in range(a.smp):
      registers.append(cmd('human-monitor-command',{'command-line':'info registers','cpu-index':cpu}))
     (out/'fault-registers.txt').write_text('\n'.join(registers))
    raise RuntimeError(r)
   if 'return' in r:return r['return']
 cmd('qmp_capabilities')
 def startup_resources():
  fields=Path(f'/proc/{proc.pid}/stat').read_text().rsplit(')',1)[1].split()
  return {'host_qemu_cpu_seconds':(int(fields[11])+int(fields[12]))/os.sysconf('SC_CLK_TCK'),
          'query_blockstats':cmd('query-blockstats')}
 def log():
  text=serial.read_text(errors='replace')
  if '[WINEUITEST] DONE result=FAIL' in text:raise RuntimeError('Wine UI fixture failed; see '+str(serial))
  if '[PANIC]' in text or '[TASK] excepcion' in text or 'simbolo no resuelto' in text:raise RuntimeError('Guest fault; see '+str(serial))
  if 'sin memoria' in text:
   if not a.observe_heap_pressure or 'sin memoria' in HEAP_ALLOCATION_FAILURE.sub('',text):
    raise RuntimeError('Guest allocation failure; see '+str(serial))
  if a.lifecycle and '[WINE] application failed' in text:
   raise RuntimeError('Wine target exited unsuccessfully during lifecycle test; see '+str(serial))
  if a.lifecycle and re.search(r'\[CLASSIC:SAMPLE\] stage=\S+ status=(?!0(?:\s|$))-?\d+',text):
   raise RuntimeError('Memory probe failed during lifecycle test; see '+str(serial))
  if not a.lifecycle and not a.launch_failure and '[WINE:STAGE] TARGET exited raw=' in text and '[WINEUITEST] DONE result=PASS' not in text:raise RuntimeError('Wine target exited before completing UI validation; see '+str(serial))
  return text
 def wait_marker(marker, observe=None, timeout=None):
  end=deadline if timeout is None else time.monotonic()+timeout
  while time.monotonic()<end:
   serial_text=log()
   if observe:observe(serial_text)
   if marker in serial_text:return
   if proc.poll() is not None:raise RuntimeError('QEMU stopped')
   time.sleep(.25)
  raise TimeoutError(marker)
 def launcher_exited_without_surface(serial_text):
  status=re.search(r'\[WINE:STAGE\] TARGET exited raw=\d+ code=(-?\d+) signal=(\d+)',serial_text)
  if status and '[WINE:TIME] first-surface' not in serial_text[:status.start()]:
   raise RuntimeError(f'Wine target exited before first surface (code={status[1]}, signal={status[2]}); see {serial}')
 def memory(address,size):
  target=out/'memory.bin';cmd('pmemsave',{'val':address,'size':size,'filename':str(target)})
  return target.read_bytes()
 def windows():
  cmd('stop')
  try:
   desktop=struct.unpack('<I',memory(desktop_address,4))[0]
   data=memory(desktop,layout['mouse_y']+4)
   pointer=struct.unpack_from('<I',data,layout['first'])[0];result=[];seen=set()
   while pointer and pointer not in seen and len(seen)<128:
    if pointer<0x400000 or pointer+layout['window_size']>a.ram*1024*1024:raise RuntimeError('Bad guest window address')
    seen.add(pointer);w=memory(pointer,layout['window_size'])
    result.append({'handle':pointer,'bounds':struct.unpack_from('<iiii',w,layout['bounds']),'title':w[layout['title']:layout['title']+48].split(b'\0')[0].decode(errors='replace'),'visible':bool(w[layout['visible']]),'listed':bool(w[layout['listed']]),'owner':struct.unpack_from('<I',w,layout['owner'])[0],'controller':struct.unpack_from('<I',w,layout['controller'])[0],'stream_ready':bool(w[layout['stream_ready']]),'stream':struct.unpack_from('<I',w,layout['stream'])[0],'stream_size':struct.unpack_from('<HH',w,layout['stream_width'])})
    pointer=struct.unpack_from('<I',w,layout['next'])[0]
   (out/'windows.json').write_text(json.dumps(result,indent=2)+'\n')
   return result,(struct.unpack_from('<i',data,layout['mouse_x'])[0],struct.unpack_from('<i',data,layout['mouse_y'])[0])
  finally:cmd('cont')
 def find_window(title,timeout=None):
  end=deadline if timeout is None else time.monotonic()+timeout
  while time.monotonic()<end:
   log();items,_=windows()
   for w in items:
    if title.lower() in w['title'].lower() and w['visible'] and w['listed']:return w
   time.sleep(.5)
  raise TimeoutError('Window: '+title)
 def focused_handle():
  desk=struct.unpack('<I',memory(desktop_address,4))[0]
  return struct.unpack('<I',memory(desk+layout['focused_window'],4))[0]
 def wait_published_window(window, timeout=30):
  # A surface UPSERT creates a frame; it does not establish that client pixels
  # were published. Keep the historic marker for comparable timing, but never
  # let a frame alone satisfy a functional startup check.
  end=time.monotonic()+timeout
  while time.monotonic()<end:
   log();items,_=windows()
   current=next((w for w in items if w['handle']==window['handle']),None)
   if has_published_client(current):return current
   time.sleep(.5)
  raise TimeoutError('Window client pixels not published: '+window['title'])
 def move(x,y):
  for attempt in range(100):
   _,position=windows()
   if abs(position[0]-x)<=2 and abs(position[1]-y)<=2:return
   dx=max(-40,min(40,x-position[0]));dy=max(-40,min(40,y-position[1]))
   cmd('human-monitor-command',{'command-line':f'mouse_move {dx} {dy}'})
   time.sleep(.3)
  raise TimeoutError('Mouse did not reach target '+str((x,y,position)))
 def click(x,y):
  move(x,y);cmd('human-monitor-command',{'command-line':'mouse_button 1'});time.sleep(.1);cmd('human-monitor-command',{'command-line':'mouse_button 0'});time.sleep(.8)
 def key(text):
  # Explicit releases avoid HMP's guest-timer release overlapping the next
  # shortcut while Wine is busy painting.
  codes=text.split('-')
  for down,ordered in [(True,codes),(False,list(reversed(codes)))]:
   cmd('input-send-event',{'events':[{'type':'key','data':{'down':down,'key':{'type':'qcode','data':code}}} for code in ordered]})
   time.sleep(.1)
  time.sleep(.5)
 def send_short_key(code):
  cmd('send-key',{'keys':[{'type':'qcode','data':code}],'hold-time':30})
 def shot(name):
  file=out/(name+'.ppm');cmd('screendump',{'filename':str(file)});im=Image.open(file).convert('RGB');im.save(file.with_suffix('.png'));return im
 def until(predicate,seconds,description,interval=.25):
  end=time.monotonic()+seconds
  while time.monotonic()<end:
   log()
   if predicate():return
   time.sleep(interval)
  shot('winemine-timeout' if a.winemine_game else 'lifecycle-timeout')
  raise TimeoutError(description)
 def text_mask(im,bounds):
  x,y,w,h=bounds;line=im.crop((x+9,y+49,x+9+min(w-30,450),y+65)).convert('L')
  mask=line.point(lambda p:255 if p<80 else 0)
  # Ignore the blinking insertion caret, which is a separate trailing column.
  for xx in range(mask.width):
   if sum(mask.getpixel((xx,yy))!=0 for yy in range(mask.height))>=12:
    for yy in range(mask.height):mask.putpixel((xx,yy),0)
  return mask
 def same_pixels(a,b):return __import__('PIL.ImageChops',fromlist=['difference']).difference(a,b).getbbox() is None
 def wait_text(name,bounds,reference,duplicate):
  until=time.monotonic()+30
  box=reference.getbbox();assert box,'No text rendered in Notepad'
  left,top,right,bottom=box
  while time.monotonic()<until:
   current=text_mask(shot(name),bounds)
   for advance in range(right-left+1,right-left+12):
    template=reference.crop((left,top,left+advance,bottom))
    if not same_pixels(template,current.crop((left,top,left+advance,bottom))):continue
    if duplicate:
     if not same_pixels(template,current.crop((left+advance,top,left+2*advance,bottom))):continue
     if current.crop((left+2*advance,0,current.width,current.height)).getbbox():continue
    elif current.crop((left+advance,0,current.width,current.height)).getbbox():continue
    return
   log();time.sleep(.5)
  raise AssertionError('Notepad text/copy-paste pixels did not match: '+name)
 def capture_stall(probe_pixel=None):
  # Preserve sleeping/runnable contexts when investigating a stalled redraw.
  # This runs only after the measured deadline, never in a successful sample.
  probe=out/'failure-task-layout.c'
  probe.write_text('#include "kernel/include/task.h"\n#include "gui/gui.h"\nextern int printf(const char *,...);\n#define O(m) ((unsigned)__builtin_offsetof(task_t,m))\n#define D(m) ((unsigned)__builtin_offsetof(gui_desktop_t,m))\n#define W(m) ((unsigned)__builtin_offsetof(gui_window_t,m))\nint main(void){printf("%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u",TASK_MAX,sizeof(task_t),O(pid),O(process_id),O(state),O(context),O(stack),O(stack_size),O(name),O(running_cpu),O(wake_tick),O(upcall_head),O(upcall_tail),O(upcall_active),O(window),D(focused_window),W(content_cache),W(content_cache_width),W(content_cache_height),W(content_ready));}\n')
  subprocess.run(['gcc','-m32','-I'+str(ROOT),str(probe),'-o',str(out/'failure-task-layout')],check=True)
  n,ts,*offsets=map(int,subprocess.check_output([str(out/'failure-task-layout')],text=True).split())
  tb=int(re.search(r'^([0-9a-f]+) b tasks$',symbols,re.M)[1],16)
  cmd('stop')
  try:
   raw=memory(tb,n*ts);rows=[]
   for tid in range(n):
    row=raw[tid*ts:(tid+1)*ts]
    pid,process,state,context,stack,size=[struct.unpack_from('<I',row,o)[0] for o in offsets[:6]]
    if not pid:continue
    item={'pid':pid,'process':process,'state':state,'context':context,'stack':stack,'stack_size':size,'name':row[offsets[6]:offsets[6]+24].split(b'\0')[0].decode(errors='replace'),'cpu':struct.unpack_from('<i',row,offsets[7])[0]}
    item.update(wake_tick=struct.unpack_from('<I',row,offsets[8])[0],upcall_head=row[offsets[9]],upcall_tail=row[offsets[10]],upcall_active=bool(row[offsets[11]]),window=struct.unpack_from('<I',row,offsets[12])[0])
    if stack and size and context>=stack and context<stack+size:
     data=memory(context,min(stack+size-context,16384));(out/f'failure-stack-{pid}.bin').write_bytes(data)
    rows.append(item)
   (out/'failure-tasks.json').write_text(json.dumps(rows,indent=2)+'\n')

   locks={}
   for label in ['g_desktop_paint_lock','g_bfs_lock','g_block_io_lock','g_ata_primary_lock']:
    match=re.search(r'^([0-9a-f]+) b '+label+r'$',symbols,re.M)
    if match:
     owner,depth,_,waiters,contentions=struct.unpack('<IHHII',memory(int(match[1],16),16))
     locks[label]={'owner':owner,'depth':depth,'waiters':waiters,'contentions':contentions}
   match=re.search(r'^([0-9a-f]+) b g_domains$',symbols,re.M)
   if match:
    data=memory(int(match[1],16),9*16)
    for i,label in enumerate(['task','vfs','gui','gfx','net','audio','driver','wine','legacy']):
     owner,depth,_,waiters,contentions=struct.unpack_from('<IHHII',data,i*16)
     locks[label]={'owner':owner,'depth':depth,'waiters':waiters,'contentions':contentions}
   (out/'failure-locks.json').write_text(json.dumps(locks,indent=2)+'\n')

   state={'probe_previous_pixel':list(probe_pixel) if probe_pixel else None,'windows':[]}
   for label in ['kernel_ticks','g_vision_frame_tid','g_vision_waiting_tid','kbd_evt_head','kbd_evt_tail','kbd_buf_head','kbd_buf_tail']:
    match=re.search(r'^([0-9a-f]+) [bB] '+label+r'$',symbols,re.M)
    if match:state[label]=struct.unpack('<I',memory(int(match[1],16),4))[0]
   desktop=struct.unpack('<I',memory(desktop_address,4))[0]
   state['focused_window']=struct.unpack('<I',memory(desktop+offsets[13],4))[0]
   pointer=struct.unpack('<I',memory(desktop+layout['first'],4))[0];seen=set()
   while pointer and pointer not in seen and len(seen)<128:
    seen.add(pointer);w=memory(pointer,layout['window_size'])
    info={'handle':pointer,'title':w[layout['title']:layout['title']+48].split(b'\0')[0].decode(errors='replace'),'visible':bool(w[layout['visible']]),'listed':bool(w[layout['listed']]),'content_ready':bool(w[offsets[17]])}
    cache=struct.unpack_from('<I',w,offsets[14])[0];info['cache']=cache
    if 0<cache<a.ram*1024*1024-4:info['cache_first_pixel']=list(memory(cache,4))
    stream=struct.unpack_from('<I',w,layout['stream'])[0]
    info['stream']=stream
    info['stream_size']=struct.unpack_from('<HH',w,layout['stream_width'])
    if 0<stream<a.ram*1024*1024-4:info['stream_first_pixel']=list(memory(stream,4))
    state['windows'].append(info);pointer=struct.unpack_from('<I',w,layout['next'])[0]
   state['pic']=cmd('human-monitor-command',{'command-line':'info pic'})
   (out/'failure-input-state.json').write_text(json.dumps(state,indent=2)+'\n')


   registers=[cmd('human-monitor-command',{'command-line':'info registers','cpu-index':cpu}) for cpu in range(a.smp)]
   (out/'failure-registers.txt').write_text('\n'.join(registers))
   for cpu,register in enumerate(registers):
    match=re.search(r'ESP=([0-9A-Fa-f]+)',register)
    if match and 'CPL=0' in register:
     sp=int(match[1],16)
     owner=next((t for t in rows if t['cpu']==cpu and t['stack']<=sp<t['stack']+t['stack_size']),None)
     if owner:
      data=memory(sp,min(16384,owner['stack']+owner['stack_size']-sp));(out/f'failure-cpu{cpu}-stack.bin').write_bytes(data)

  finally:cmd('cont')
 audit_samples=[]
 def audit_capture(stage, triggers=()):
  from wine_dll_profile import capture
  before=time.monotonic()
  resources=startup_resources()
  disk_counters={row['device']:{key:row['stats'][key] for key in
                             ('rd_bytes','wr_bytes','rd_operations','wr_operations')}
                 for row in resources['query_blockstats']}
  result=capture(out,'frame-owners-'+stage,a.ram,out/'loaded-kernel.elf',cmd,inspect_zero=a.zero_page_audit)
  audit_samples.append({'stage':stage,'triggers':list(triggers),
                        'host_monotonic_seconds':before,
                        'host_qemu_cpu_seconds':resources['host_qemu_cpu_seconds'],
                        'guest_block_device_counters':disk_counters,
                        'capture_observer_seconds':time.monotonic()-before,
                        'used_bytes':result['allocator']['global_used_bytes_reconstructed']})
  (out/'memory-timeline.json').write_text(json.dumps(audit_samples,indent=2)+'\n')

 if a.disk_limit_after_desktop:
  wait_marker('[BKBOOT] DESKTOP RELEASED')
  limits={'device':'ide0-hd0' if a.disk_bus=='ide' else 'osdisk',
          'bps':0,'bps_rd':a.disk_read_bps,'bps_wr':0,
          'iops':0,'iops_rd':a.disk_read_iops,'iops_wr':0}
  cmd('block_set_io_throttle',limits)
  (out/'desktop-throttle.json').write_text(json.dumps(limits,indent=2)+'\n')
 if a.memory_audit:
  wait_marker('[CLASSIC:AUDIT] baseline held')
  audit_capture('baseline')
  monitor=find_window('Wine y Vision')
  mx,my,mw,_=monitor['bounds'];click(mx+mw//2,my+12);key('f5')
 wait_marker('[WINEUITEST] Notepad launch=1')
 launch_observed_host=time.monotonic()
 launch_resources=startup_resources() if a.lifecycle else None
 if a.io_timeline:
  from wine_io_timeline import StartupIOTimeline
  io_timeline=StartupIOTimeline(out/'startup-io-timeline.jsonl',startup_resources,launch_observed_host)
  io_timeline.sample('launch',force=True)
 if a.startup_cpu_profile:
  from wine_startup_cpu import StartupCPUProfile
  cpu_profile=StartupCPUProfile(out/'startup-cpu.jsonl',out/'loaded-kernel.elf',
      lambda:cmd('human-monitor-command',{'command-line':'info registers','cpu-index':0}),
      launch_observed_host)
 if a.memory_audit:audit_capture('launcher')
 audit_marker_patterns={
     'x-ready':r'\[WINE:TIME\] x-ready',
     'target-spawned':r'\[WINE:TIME\] target-spawned',
     'dll-loads':r'trace:loaddll:',
     'wineboot':r'trace:loaddll:.*wineboot\.exe',
     'services':r'trace:loaddll:.*(?:services|rpcss|svchost)\.exe',
     'explorer':r'trace:loaddll:.*explorer\.exe',
 }
 def startup_observer(prefix,start,serial_offset=0):
  pending=audit_marker_patterns.copy()
  next_sample,sequence=start+5,0
  def observe(serial_text):
   nonlocal next_sample,sequence
   # Group markers already observed together; these are sampled boundaries.
   hit=[name for name,pattern in pending.items() if re.search(pattern,serial_text[serial_offset:],re.I)]
   for name in hit:del pending[name]
   if hit or time.monotonic()>=next_sample:
    sequence+=1
    audit_capture(f'{prefix}-{sequence:02}',hit)
    next_sample=time.monotonic()+5
  return observe
 observe_startup=startup_observer('startup',launch_observed_host)
 profile_before=None
 if a.profile_w3:
  sized_symbols=subprocess.check_output(['nm','-S',str(out/'loaded-kernel.elf')],text=True)
  profile_stat=re.search(r'^([0-9a-f]+) ([0-9a-f]+) b w3p_stats$',sized_symbols,re.M)
  if not profile_stat:raise RuntimeError('kernel lacks the W3 counter array')
  profile_address,profile_size=(int(value,16) for value in profile_stat.groups())
  profile_format={540*44:'<Q8x2I20x',540*16:'<Q2I'}.get(profile_size)
  if not profile_format:raise RuntimeError('unsupported W3 counter layout')
  profile_stride=struct.calcsize(profile_format)
  profile_clock=int(re.search(r'^([0-9a-f]+) b w3p_last_clock$',symbols,re.M)[1],16)
  def profile_snapshot():
   cmd('stop')
   try:return memory(profile_address,profile_size),struct.unpack('<Q',memory(profile_clock,8))[0],time.monotonic()
   finally:cmd('cont')
  profile_before=profile_snapshot()
 if a.load_latency:
  monitor=find_window('Wine y Vision')
  mx,my,mw,mh=monitor['bounds']
  modes=re.findall(r'(?:ACTIVATE OK|FALLBACK VESA OK)[^\n]*mode=(\d+)x(\d+)x32 pitch=(\d+) fb=(0x[0-9a-fA-F]+)',log())
  if not modes:raise RuntimeError('Load latency needs a 32-bit framebuffer')
  _,_,pitch,fb=modes[-1];pitch,fb=int(pitch),int(fb,16)
  pixel_address=fb+(my+100)*pitch+(mx+40)*4
  def native_pixel():return memory(pixel_address,4)
  native_desktop=struct.unpack('<I',memory(desktop_address,4))[0]
  def native_focused():
   return struct.unpack('<I',memory(native_desktop+layout['focused_window'],4))[0]==monitor['handle']
  # The fixture is the foreground native window until Notepad maps.
  load_samples=[]
  while '[WINE:TIME] first-surface' not in log() and time.monotonic()<deadline:
   if not native_focused():break
   old=native_pixel();before=time.monotonic()
   cmd('send-key',{'keys':[{'type':'qcode','data':'f7'}],'hold-time':30})
   until=before+2;changed=False
   while time.monotonic()<until:
    if native_pixel()!=old:changed=True;break
    time.sleep(.005)
   exceeded_two_seconds=not changed
   focused=native_focused();focus_checked=time.monotonic()
   if not changed and focused and a.load_probe and not (out/'failure-tasks.json').exists():
    shot('load-stall');capture_stall(old)
   # Never inject the next probe while an earlier press remains unacknowledged.
   # Otherwise a late repaint could be attributed to the following key.
   while not changed and focused and time.monotonic()<before+30:
    if time.monotonic()-focus_checked>.1:
     focused=native_focused();focus_checked=time.monotonic()
     if not focused:break
    if '[WINE:TIME] first-surface' in log():break
    if native_pixel()!=old:changed=True;break
    time.sleep(.01)
   # Window creation can transfer focus before its first surface is published.
   # Censor at the actual native focus change, not just the Wine log marker.
   if not native_focused() or '[WINE:TIME] first-surface' in log():
    load_samples.append({'host_s':before,'observed_ms':(time.monotonic()-before)*1000,
                         'changed':changed,'censored_at_focus_transfer':True,
                         'exceeded_two_seconds':exceeded_two_seconds,'diagnostic':a.load_probe})
    (out/'load-latency.json').write_text(json.dumps(load_samples,indent=2)+'\n')
    break
   load_samples.append({'host_s':before,'key_to_native_pixel_ms':(time.monotonic()-before)*1000,'changed':changed,'exceeded_two_seconds':exceeded_two_seconds,'diagnostic':a.load_probe})
   (out/'load-latency.json').write_text(json.dumps(load_samples,indent=2)+'\n')
   if not changed:break
   time.sleep(.3)
  shot('native-during-load')
 if a.startup_probe:
  observed_busy=False;captured=False;busy_samples=[]
  until=time.monotonic()+180
  while time.monotonic()<until:
   desktop=struct.unpack('<I',memory(desktop_address,4))[0]
   busy=struct.unpack('<I',memory(desktop+layout['busy_count'],4))[0]
   busy_samples.append({'host_s':time.monotonic(),'count':busy})
   if busy:
    observed_busy=True
    if not captured:shot('startup-busy');captured=True
   complete='[WINE:STAGE] TARGET exited raw=' if a.launch_failure else '[WINE:TIME] first-surface'
   if complete in log() and busy==0:break
   time.sleep(.25)
  else:raise TimeoutError('startup busy cursor did not clear')
  assert observed_busy,'busy cursor never became active during Wine startup'
  (out/'startup-busy.json').write_text(json.dumps(busy_samples,indent=2)+'\n')
  if a.launch_failure:
   status=re.search(r'TARGET exited raw=(\d+) code=(-?\d+)',log())
   assert status and int(status[2])!=0,'missing EXE unexpectedly succeeded'
   result={'result':'PASS','launch_failure':True,'busy_seen':observed_busy,'busy_cleared':busy==0,'exit_code':int(status[2])}
   (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
   shot('startup-failure-cleared');cmd('quit');proc.wait(timeout=10);s.close();print(json.dumps(result));sys.exit(0)
 def track_first_surface(text):
  launcher_exited_without_surface(text)
  if a.io_timeline:io_timeline.sample('waiting-first-surface')
  if a.startup_cpu_profile:cpu_profile.sample()
  if a.memory_audit:observe_startup(text)
 try:
  wait_marker('[WINE:TIME] first-surface',track_first_surface)
 except (RuntimeError,TimeoutError):
  if a.lifecycle or a.fresh_prefix:
   try:capture_stall()
   except Exception as diagnostic:
    (out/'failure-capture-error.txt').write_text(str(diagnostic)+'\n')
  raise
 surface_observed_host=time.monotonic()
 if a.io_timeline:io_timeline.sample('first-surface',force=True)
 if a.memory_audit:audit_capture('first-surface')
 if a.fresh_prefix:
  for evidence in ('PREFIX begin mode=wineboot-init existing=0',
                   'PREFIX wineboot-exit=0 registry=1', 'PREFIX ready marker=created'):
   if f'[WINE:STAGE] {evidence}' not in log():raise AssertionError(f'missing fresh prefix evidence: {evidence}')
 first_surface_resources=startup_resources() if a.lifecycle else None
 if a.lifecycle:
  (out/'launch-resources.json').write_text(json.dumps({'launch_marker':launch_resources,
     'first_surface_marker':first_surface_resources},indent=2)+'\n')
 if a.lbs_launcher:
  assert '[LBS:APP] /SYSTEM/PROGRAMS/WINE.BEX modules=SYSTEM' in log()
  if a.lbs_launcher=='cpl':assert '[LBS:APP] /SYSTEM/CONTROL/WINE.CPL modules=SYSTEM' in log()
 if a.winecfg:
  time.sleep(3)
  items,_=windows();candidates=[w for w in items if w['visible'] and w['listed'] and w['title']!='Wine y Vision']
  print('Winecfg windows:',candidates,flush=True)
  config=wait_published_window(next(w for w in candidates if 'wine' in w['title'].lower()))
  x,y,w,h=config['bounds'];shot('winecfg-first')
  if a.startup_only:
   result={'result':'PASS','first_surface_ms':int(re.search(r'\[WINE:TIME\] first-surface ms=(\d+)',log())[1]),'ram_mib':a.ram,'window':config,'lbs_launcher':a.lbs_launcher,'method':'first winecfg surface through native launcher/CPL; no property-page changes'}
   (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
   cmd('quit');proc.wait(timeout=10);s.close();print(json.dumps(result,indent=2));sys.exit(0)
  click(x+w//2,y+75);move(550,430)
  modes=re.findall(r'(?:ACTIVATE OK|FALLBACK VESA OK)[^\n]*mode=(\d+)x(\d+)x32 pitch=(\d+) fb=(0x[0-9a-fA-F]+)',log())
  fw,fh,pitch,fb=modes[-1];fw,fh,pitch,fb=int(fw),int(fh),int(pitch),int(fb,16)
  def config_pixels():
   target=out/'config-vram.bin';top=max(0,y+85);bottom=min(fh,y+h-65)
   cmd('pmemsave',{'val':fb+top*pitch,'size':pitch*(bottom-top),'filename':str(target)})
   return Image.frombytes('RGB',(pitch//4,bottom-top),target.read_bytes(),'raw','BGRX').crop((max(0,x+8),0,min(fw,x+w-8),bottom-top)).tobytes()
  (out/'result.json').unlink(missing_ok=True)
  rows=[]
  for sample in range(14):
   time.sleep(.4);old=config_pixels();old_image=Image.frombytes('RGB',(min(fw,x+w-8)-max(0,x+8),min(fh,y+h-65)-max(0,y+85)),old);start=time.monotonic()
   cmd('send-key',{'keys':[{'type':'qcode','data':'ctrl'},{'type':'qcode','data':'tab'}],'hold-time':30})
   first=None;last=old;steady=start;until=start+30
   while time.monotonic()<until:
    current=config_pixels();now=time.monotonic()
    if current!=last:steady=now;last=current
    if first is None:
     bounds=ImageChops.difference(old_image,Image.frombytes('RGB',old_image.size,current)).getbbox()
     if bounds and (bounds[2]-bounds[0])*(bounds[3]-bounds[1])>256:first=now
    if first is not None and now-steady>.15:break
    time.sleep(.01)
   else:shot('winecfg-timeout');raise TimeoutError('winecfg page '+str(sample))
   rows.append({'sample':sample,'first_change_ms':(first-start)*1000,'settled_ms':(now-start)*1000})
   shot('winecfg-page-'+str(sample))
   (out/'config-partial.json').write_text(json.dumps(rows,indent=2)+'\n')
  result={'result':'PASS','window':config,'samples':rows,'method':'QMP Ctrl+Tab to changed body pixels and 150ms stable display, includes observation cost'}
  (out/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
  cmd('quit');proc.wait(timeout=10);s.close();sys.exit(0)
 title=(a.startup_title or Path(a.startup_target).stem) if a.startup_target else 'Notepad'
 notepad=find_window(title);print(title+' mapped:',notepad,flush=True)
 notepad=wait_published_window(notepad)
 publication_observed_host=time.monotonic()
 surface_name='target-first-surface' if a.startup_target else 'notepad-first-surface'
 screen_width,screen_height=shot(surface_name).size
 if a.lifecycle:
  disk_samples=[];cycles=[];input_verified_cycles=[]
  def save_partial_lifecycle():
   (out/'lifecycle-partial.json').write_text(json.dumps({
       'cycles':cycles,'input_verified_cycles':input_verified_cycles,
       'disk_samples':disk_samples},indent=2)+'\n')
  def monitor_key(code):
   monitor=find_window('Wine y Vision',timeout=30)
   items,_=windows()
   index=next(i for i,w in enumerate(items) if w['handle']==monitor['handle'])
   mx,my,mw,_=monitor['bounds'];y=my+12
   occlusion=[w['bounds'] for w in items[index+1:] if w['visible'] and w['listed']]
   left,right=max(3,mx+8),min(screen_width-3,mx+mw-64)
   for x in range(left,right,4):
    if 3<=y<screen_height-3 and not any(
       wx-3<=x<wx+ww+3 and wy-3<=y<wy+wh+3 for wx,wy,ww,wh in occlusion):
     click(x,y);break
   else:
    key('alt-tab')
   if focused_handle()!=monitor['handle']:
    raise RuntimeError('lifecycle monitor did not receive focus')
   key_started=time.monotonic()
   key(code)
   return key_started
  def sample_stage(stage,code='f6'):
   monitor_key(code)
   wait_marker('[CLASSIC:SAMPLE] stage='+stage+' status=0',timeout=a.sample_timeout)
   disk_samples.append({'stage':stage,'host_seconds':time.monotonic()-launch_observed_host,
                        'query_blockstats':cmd('query-blockstats')})
   if a.memory_audit:
    audit_capture(stage)
   elif a.frame_owners:
    from wine_dll_profile import capture
    capture(out,'frame-owners-'+stage,a.ram,out/'loaded-kernel.elf',cmd)
  wait_marker('[CLASSIC:SAMPLE] stage=baseline status=0')
  # Disk baseline begins after the first surface; cumulative boot I/O is kept
  # as raw counters, never mislabeled as EXE-only startup I/O.
  disk_samples.append({'stage':'first-surface-1',**startup_resources()})
  for cycle in range(1,a.cycles+1):
   interactive_origin=launch_observed_host
   serial_offset=0
   relaunch_key_host=None
   if cycle>1:
    serial_offset=len(log())
    interactive_origin=time.monotonic()
    relaunch_key_host=monitor_key('f7')
    wait_marker('[CLASSIC:RELAUNCH] cycle='+str(cycle)+' accepted=1',timeout=30)
    reopen_observer=None
    if a.memory_audit:
     audit_capture('reopen-launcher-'+str(cycle))
     reopen_observer=startup_observer('reopen-startup-'+str(cycle),time.monotonic(),serial_offset)
    def reopened():
     serial=log()
     launch_log=serial[serial_offset:]
     launcher_exited_without_surface(launch_log)
     if '[WINE:TIME] first-surface' in launch_log:return True
     if reopen_observer:reopen_observer(serial)
     return False
    until(reopened,180,'reopen first surface')
    disk_samples.append({'stage':'first-surface-'+str(cycle),**startup_resources()})
    notepad=wait_published_window(find_window('Notepad',timeout=30))
    publication_observed_host=time.monotonic()
    if a.memory_audit:audit_capture('reopen-surface-'+str(cycle))
   if a.memory_audit and cycle==1:
    time.sleep(30);audit_capture('stable-30s')
   x,y,w,h=notepad['bounds']
   clicked_to_focus=not a.interactive_timing or focused_handle()!=notepad['handle']
   if clicked_to_focus:click(x+70,y+90)
   interactive=None
   if a.interactive_timing:
    blank=text_mask(shot('cycle-'+str(cycle)+'-before-first-key'),notepad['bounds'])
    key_started=time.monotonic();send_short_key('b')
    def first_glyph():
     current=text_mask(shot('cycle-'+str(cycle)+'-first-glyph'),notepad['bounds'])
     return bool(current.getbbox()) and not same_pixels(blank,current)
    until(first_glyph,30,'first typed Notepad glyph',interval=.01)
    observed=time.monotonic()
    interactive={'launch_observed_to_first_typed_glyph_host_ms':round((observed-interactive_origin)*1000,1),
                 'first_key_to_glyph_host_ms':round((observed-key_started)*1000,1),
                 'clicked_to_focus':clicked_to_focus,
                 'method':'host upper-bound observation; includes QMP, input delays, screenshots and any diagnostic pauses'}
    remaining='lesphasefour'
   else:remaining='blesphasefour'
   for char in remaining:key(char)
   reference=None;stable_since=0
   end=time.monotonic()+30
   while time.monotonic()<end:
    mask=text_mask(shot('cycle-'+str(cycle)+'-typed'),notepad['bounds']);box=mask.getbbox()
    if box and box[2]-box[0]>=80:
     if reference is not None and same_pixels(reference,mask):
      if time.monotonic()-stable_since>=2:break
     else:reference=mask;stable_since=time.monotonic()
    else:reference=None;stable_since=0
    log();time.sleep(.5)
   else:
    try:capture_stall()
    except Exception as diagnostic:
     (out/'failure-capture-error.txt').write_text(str(diagnostic)+'\n')
    raise AssertionError('Lifecycle text did not finish painting')
   key('ctrl-a');key('ctrl-c');key('end');key('ctrl-v')
   wait_text('cycle-'+str(cycle)+'-clipboard',notepad['bounds'],reference,True)
   input_verified_cycles.append(cycle)
   save_partial_lifecycle()
   sample_stage('open-'+str(cycle))
   x,y,w,h=notepad['bounds'];click(x+70,y+90)
   close_started=time.monotonic();key('alt-f4')
   # The edited unsaved document must produce a separate confirmation window.
   def save_confirmation():
    return next((v for v in windows()[0] if v['handle']!=notepad['handle'] and
                 v['visible'] and v['listed'] and 'notepad' in v['title'].lower()),None)
   until(save_confirmation,30,'Notepad save confirmation')
   shot('cycle-'+str(cycle)+'-save-confirmation')
   key('alt-n')  # standard No/Don't Save mnemonic; the following checks prove closure
   time.sleep(2)
   if confirmation:=save_confirmation():
    # A newly mapped dialog may not receive the mnemonic before the X client paints it.
    dx,dy,dw,dh=confirmation['bounds']
    click(dx+dw//2,dy+dh-26)  # center button in the fixture's Yes/No/Cancel dialog
   until(lambda:not any(v['handle']==notepad['handle'] and v['visible'] for v in windows()[0]),30,'normal Notepad close')
   until(lambda:len(re.findall(r'\[WINE:DESKTOP\] rootless app status=0',log()))>=cycle,60,'normal launcher cleanup')
   statuses=re.findall(r'\[WINE:STAGE\] TARGET exited raw=(\d+) code=(-?\d+) signal=(\d+)',log())
   assert len(statuses)>=cycle and statuses[cycle-1]==('0','0','0'),'application did not exit normally'
   cleanup_seconds=time.monotonic()-close_started
   surface=re.search(r'\[WINE:TIME\] first-surface ms=(\d+) title=([^\r\n]*)',log()[serial_offset:])
   cycle_result={'cycle':cycle,'first_surface_ms':int(surface[1]),'first_surface_title':surface[2],
                 'target_window_published_host_ms':round((publication_observed_host-interactive_origin)*1000,1),
                 'normal_close_to_launcher_cleanup_host_seconds':cleanup_seconds,
                 'keyboard_clipboard_verified':True,'normal_exit_code':0,
                 'close_memory_samples_complete':False}
   if interactive is not None:cycle_result['interactive_timing']=interactive
   if interactive is not None and relaunch_key_host is not None:
    interactive['relaunch_key_to_first_typed_glyph_host_ms']=round((observed-relaunch_key_host)*1000,1)
   cycles.append(cycle_result)
   save_partial_lifecycle()
   if not a.skip_close_memory_samples:
    time.sleep(5);sample_stage('closed-'+str(cycle))
    time.sleep(20);sample_stage('closed-late-'+str(cycle),'f8')
    cycle_result['close_memory_samples_complete']=True
    save_partial_lifecycle()
  import importlib.util
  spec=importlib.util.spec_from_file_location('classic_summary',ROOT/'ports/wine/scripts/classic-summarize.py')
  summary_module=importlib.util.module_from_spec(spec);spec.loader.exec_module(summary_module)
  summary=summary_module.summarize(log())
  swap_samples=[]
  for match in re.finditer(r'^\[CLASSIC:SWAP\] stage=(\S+) enabled=(\d+) slots=(\d+) used=(\d+) writes=(\d+) reads=(\d+) errors=(\d+)$',log(),re.M):
   swap_samples.append({'stage':match[1],**dict(zip(
       ('enabled','slots','used','writes','reads','errors'),map(int,match.groups()[1:])))})
  assert not any(row['threads']>=row['capacity'] for row in summary['process_thread_counts']),'process snapshot may be truncated'
  heap_failures=len(HEAP_ALLOCATION_FAILURE.findall(log()))
  outcome='PASS_WITH_HEAP_PRESSURE' if heap_failures else 'PASS'
  result={'result':outcome,'ram_mib':a.ram,'smp':a.smp,'accel':a.accel,'cpu':cpu,'cycles':cycles,
          'disk_bus':a.disk_bus,
          'fresh_prefix':a.fresh_prefix,
          'samples':summary,'disk_samples':disk_samples,
          'first_launch_resources':{'launch_marker':launch_resources,
                                    'first_surface_marker':first_surface_resources},
          'frame_owners':a.frame_owners,
          'heap_allocation_failures':heap_failures,
          'swap_samples':swap_samples,
          'method':'fresh guest; same guest reopen; real keyboard/clipboard; normal close via unsaved-document confirmation; no forced kills, no compositor restart',
          'limits':'sampled physical memory, not absolute peak; QMP/probe overhead included; no CPU or hardware-performance claim'}
  (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
  cmd('quit');proc.wait(timeout=10);s.close();print(json.dumps({'result':outcome,'cycles':cycles},indent=2));sys.exit(0)
 if profile_before:
  after,clock,now=profile_snapshot();before,old_clock,then=profile_before;rows=[]
  if clock<=old_clock:raise RuntimeError('W3 counters did not advance during startup')
  for category in range(540):
   old=struct.unpack_from(profile_format,before,category*profile_stride)
   new=struct.unpack_from(profile_format,after,category*profile_stride)
   calls=(new[1]-old[1])&0xffffffff
   if not calls:continue
   cycles=new[0]-old[0]
   rows.append({'id':category,'calls':calls,'bytes':(new[2]-old[2])&0xffffffff,'cycles':cycles,'inclusive_host_ms':cycles*(now-then)*1000/(clock-old_clock)})
  rows.sort(key=lambda r:r['cycles'],reverse=True)
  (out/'profile-w3.json').write_text(json.dumps({'host_s':now-then,'note':'inclusive overlapping scopes, not sequential wall time; diagnostic build','rows':rows},indent=2)+'\n')
 if a.startup_only:
  first_surface=re.search(r'\[WINE:TIME\] first-surface ms=(\d+) title=([^\r\n]*)',log())
  result={'result':'PASS','first_surface_ms':int(first_surface[1]),'first_surface_title':first_surface[2],
          'ram_mib':a.ram,
          'host_launch_observed_to_surface_ms':(surface_observed_host-launch_observed_host)*1000,
          'target_window_published_host_ms':(publication_observed_host-launch_observed_host)*1000,
          'fresh_prefix':a.fresh_prefix,
          'smp':a.smp,'disk_bus':a.disk_bus,'vga':a.vga,
          'kernel_sha256':__import__('hashlib').sha256(kernel).hexdigest(),
          'notepad':notepad,'native_input_during_load':a.load_latency,
          'method':'guest launcher monotonic time to first surface; fresh guest boot, no typing into Wine'}
  if a.startup_target:
   result['target']=a.startup_target
   result['window']=result.pop('notepad')
  if a.startup_settle:
   settle_end=time.monotonic()+a.startup_settle
   while time.monotonic()<settle_end:
    log()
    time.sleep(min(.25,max(0,settle_end-time.monotonic())))
   shot('target-settled')
   result['settled_capture_ms']=(time.monotonic()-launch_observed_host)*1000
  if a.winemine_game:
   tile=None
   for _ in range(20):
    x,y,w,h=find_window(title)['bounds']
    cx,cy=x+34,y+h-116
    area=(cx-7,cy-7,cx+7,cy+7)
    tile=shot('winemine-covered').crop(area)
    if len(tile.getcolors() or [])>=3:break
    time.sleep(.5)
   else:raise AssertionError('WineMine board never painted')
   click(cx,cy)
   move(x+w+24,y+20)
   until(lambda:not same_pixels(tile,shot('winemine-revealed').crop(area)),
         20,'WineMine tile redraw after click')
   key('f2')
   until(lambda:same_pixels(tile,shot('winemine-reset').crop(area)),
         20,'WineMine tile redraw after F2')
   result['tile_revealed_and_reset']=True
   result['method']='QMP mouse input, changed board pixels, and F2 restore of the covered tile'
  (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
  cmd('quit');proc.wait(timeout=10);s.close();print(json.dumps(result,indent=2));sys.exit(0)
 x,y,w,h=notepad['bounds'];click(x+70,y+90)
 if a.latency_samples:
  import statistics
  key('ctrl-a');key('backspace');time.sleep(1)
  samples=[];capture_ms=[]
  modes=re.findall(r'(?:ACTIVATE OK|FALLBACK VESA OK)[^\n]*mode=(\d+)x(\d+)x32 pitch=(\d+) fb=(0x[0-9a-fA-F]+)',log())
  if not modes:raise RuntimeError('Latency measurement requires a logged linear 32-bit framebuffer')
  fw,fh,pitch,fb=modes[-1];fw,fh,pitch,fb=int(fw),int(fh),int(pitch),int(fb,16)
  def capture_mask():
   before=time.monotonic();file=out/'latency-vram.bin'
   # Read only the displayed text scanlines. screendump refreshes and writes
   # the whole display, introducing substantial observer delay on this host.
   x,y,w,h=notepad['bounds']
   cmd('pmemsave',{'val':fb+(y+49)*pitch,'size':pitch*16,'filename':str(file)})
   strip=Image.frombytes('RGB',(pitch//4,16),file.read_bytes(),'raw','BGRX')
   mask=text_mask(strip,(x,-49,w,h))
   capture_ms.append((time.monotonic()-before)*1000)
   return mask
  previous=capture_mask()
  input_context=None
  pit_address=None
  if a.input_probe:
   pit_address=int(re.search(r'^([0-9a-f]+) [bB] kernel_ticks$',symbols,re.M)[1],16)
   ipc=(ROOT/'kernel/linux/i386_ipc.inc').read_text()
   structs=ipc[ipc.index('#define BLES_GFX_MAX_SURFACES'):ipc.index('static linux_device linux_devices')]
   probe_source=out/'input-offsets.c'
   probe_source.write_text('''#include "kernel/include/klock.h"
#include <stddef.h>
#include <stdio.h>
#include "ports/tinyx/upstream/tinycorelinux-tinyx/kdrive/fbdev/blesgfx.h"
#include "ports/tinyx/upstream/tinycorelinux-tinyx/kdrive/fbdev/blesvirgl.h"
typedef void gui_window_t;
''' + structs + '''
int main(void) {
    printf("%u %u %u", (unsigned)sizeof(linux_device),
           (unsigned)offsetof(bles_gfx_context, width),
           (unsigned)offsetof(bles_gfx_context, read_pos));
}
''')
   subprocess.run(['gcc','-m32','-I'+str(ROOT),str(probe_source),'-o',str(out/'input-offsets')],check=True)
   device_size,width_offset,queue_offset=map(int,subprocess.check_output([str(out/'input-offsets')],text=True).split())
   devices_address=int(re.search(r'^([0-9a-f]+) b linux_devices$',symbols,re.M)[1],16)
   devices=memory(devices_address,128*device_size)
   for offset in range(0,len(devices),device_size):
    refs,flags,kind,pointer=struct.unpack_from('<IIII',devices,offset)
    if refs and kind==3 and pointer and any(memory(pointer+width_offset,4)):
     input_context=pointer;break
   if input_context is None:raise RuntimeError('No live TinyX graphics context')
  def input_positions():
   return memory(input_context+queue_offset,2) if input_context is not None else None
  if a.input_probe:
   stream_pixels=struct.unpack('<I',memory(notepad['handle']+layout['stream'],4))[0]
   stream_width=struct.unpack('<H',memory(notepad['handle']+layout['stream_width'],2))[0]
   if not stream_pixels or not stream_width:raise RuntimeError('No published window stream')
  def stream_ink():
   data=memory(stream_pixels+(49-layout['title_height'])*stream_width*4,stream_width*4*16)
   strip=Image.frombytes('RGB',(stream_width,16),data,'raw','BGRX')
   mask=text_mask(strip,(-layout['border'],-49,notepad['bounds'][2],notepad['bounds'][3]))
   return sum(v!=0 for v in mask.getdata())
  for index in range(a.latency_samples):
   # A short press avoids auto-repeat while the display catches up. Release
   # runs in QEMU, independently of the observer's file/VRAM query latency.
   previous=capture_mask()
   old_ink=sum(v!=0 for v in previous.getdata())
   code='m' if index%2==0 else 'w'
   positions=input_positions();route_ms=consume_ms=publish_ms=None
   old_stream_ink=stream_ink() if positions is not None else 0
   pit_before=struct.unpack('<I',memory(pit_address,4))[0] if pit_address is not None else None
   before=time.monotonic()
   send_short_key(code)
   injection_ms=(time.monotonic()-before)*1000
   until=before+5
   while time.monotonic()<until:
    if positions is not None:
     observed=input_positions();at=(time.monotonic()-before)*1000
     if route_ms is None and observed[1]!=positions[1]:route_ms=at
     if consume_ms is None and observed[0]!=positions[0]:consume_ms=at
     if publish_ms is None and stream_ink()>=old_stream_ink+10:
      publish_ms=(time.monotonic()-before)*1000
    current=capture_mask()
    if sum(v!=0 for v in current.getdata())>=old_ink+10:break
    time.sleep(.002)
   else:
    failure={'sample':index,'key':code,'injection_ms':injection_ms,
             'native_route_ms':route_ms,'tinyx_consume_ms':consume_ms,
             'stream_publish_ms':publish_ms,'old_ink':old_ink,
             'current_ink':sum(v!=0 for v in current.getdata()),
             'queue_before':list(positions) if positions is not None else None,
             'queue_after':list(input_positions()) if positions is not None else None}
    (out/'latency-failure.json').write_text(json.dumps(failure,indent=2)+'\n')
    shot('latency-failure')
    capture_stall()
    raise AssertionError('No new glyph for latency sample '+str(index))
   elapsed_ms=(time.monotonic()-before)*1000
   samples.append({'key':code,'guest_pit_ticks_before_injection':pit_before,
                   'key_to_glyph_ms':elapsed_ms,'injection_ms':injection_ms,
                   'native_route_ms':route_ms,'tinyx_consume_ms':consume_ms,
                   'stream_publish_ms':publish_ms})
   print('LATENCY',index,round(elapsed_ms,2),flush=True)
   (out/'latency-partial.json').write_text(json.dumps(samples,indent=2)+'\n')
   previous=current;time.sleep(.8+(index%5)*.017)
  values=sorted(row['key_to_glyph_ms'] for row in samples)
  latency={'samples':samples,'p50_ms':statistics.median(values),'p95_ms':values[max(0,__import__('math').ceil(.95*len(values))-1)],'max_ms':max(values),'capture_p50_ms':statistics.median(capture_ms),'capture_max_ms':max(capture_ms),'ram_mib':a.ram,'smp':a.smp,'vga':a.vga,'tinyx':str(a.tinyx),'framebuffer':hex(fb),'method':'host monotonic from QMP key-down until new glyph ink in displayed VRAM scanlines; no guest stop while timing; includes VRAM query and QMP overhead'}
  first_surface=re.search(r'\[WINE:TIME\] first-surface ms=(\d+)',log())
  latency.update(disk_bus=a.disk_bus,kernel_sha256=__import__('hashlib').sha256(kernel).hexdigest(),first_surface_ms=int(first_surface[1]) if first_surface else None)
  (out/'latency.json').write_text(json.dumps(latency,indent=2)+'\n');shot('latency-final')
  if a.latency_only:
   cmd('quit');proc.wait(timeout=10);s.close();print(json.dumps(latency,indent=2));sys.exit(0)
  key('ctrl-a');key('backspace')
 for c in 'blesphasefour':key(c)
 # TinyX paints asynchronously; wait for the complete line and a stable
 # raster before recording the reference, rather than capturing a blank frame.
 reference=None;stable_since=0;baseline_deadline=time.monotonic()+45
 while time.monotonic()<baseline_deadline:
  sample=text_mask(shot('notepad-single'),notepad['bounds']);box=sample.getbbox()
  if box and box[2]-box[0]>=80:
   if reference is not None and same_pixels(reference,sample):
    if time.monotonic()-stable_since>=3:break
   else:reference=sample;stable_since=time.monotonic()
  else:reference=None;stable_since=0
  log();time.sleep(.5)
 else:raise AssertionError('The full typed Notepad line did not finish painting')
 key('ctrl-a');key('ctrl-c');time.sleep(1);key('end');key('ctrl-v')
 wait_text('notepad-copy-paste',notepad['bounds'],reference,True)
 monitor=find_window('Wine y Vision');mx,my,mw,mh=monitor['bounds'];click(mx+30,my+70);key('f9');wait_marker('[WINEUITEST] Notepad keyboard and clipboard verified');key('f10')
 wait_marker('[WINEUITEST] replacement ready');notepad_after=find_window('Notepad')
 assert notepad_after['handle']==notepad['handle'],'Wine surface did not survive'
 x,y,w,h=notepad_after['bounds'];click(x+70,y+90);key('ctrl-a');key('ctrl-v')
 wait_text('notepad-clipboard-after-restart',notepad_after['bounds'],reference,False)
 key('end')
 for c in 'blesphasefour':key(c)
 wait_text('notepad-input-after-restart',notepad_after['bounds'],reference,True)
 monitor=find_window('Wine y Vision');mx,my,mw,mh=monitor['bounds'];click(mx+30,my+70);key('f8');wait_marker('[WINEUITEST] DONE result=PASS');shot('notepad-after-restart')
 result={'result':'PASS','ram_mib':a.ram,'smp':a.smp,'vga':a.vga,'notepad':notepad,'notepad_after_restart':notepad_after,'keyboard_clipboard_before_after':True,'compositor_cpl3':'compositor y ventanas CPL=3' in log()}
 (out/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
 cmd('quit');proc.wait(timeout=10);s.close()
except Exception as error:
 if a.io_timeline and 'io_timeline' in locals():
  io_timeline.sample('failure',force=True)
 if a.lifecycle or a.fresh_prefix or a.startup_only:
  failure={'result':'FAIL','exception':type(error).__name__,'message':str(error)}
  if a.swap_mib and proc is not None and proc.poll() is None and 'cmd' in locals() and 'memory' in locals():
   try:
    # Sample the actual linked kernel, not a guessed fixed address. Stop the
    # guest so the multiword counters describe one point in time. Duplicate
    # local symbol names make the attribution ambiguous and are rejected.
    matches=re.findall(r'^([0-9a-fA-F]+) [bBdD] stats$',symbols,re.M)
    if len(matches)!=1:raise ValueError('swap stats symbol is ambiguous or missing')
    cmd('stop')
    values=struct.unpack('<5IB',memory(int(matches[0],16),21))
    failure['swap_snapshot']=dict(zip(('slots','used','writes','reads','errors','enabled'),values))
    failure['swap_snapshot_method']='QMP stopped guest, linked-kernel stats symbol; diagnostic snapshot'
   except Exception as diagnostic_error:
    failure['swap_snapshot_error']=str(diagnostic_error)
  (out/'failure.json').write_text(json.dumps(failure,indent=2)+'\n')
 raise
finally:
 for child in (proc,nbd):
  if child is not None and child.poll() is None:
   child.terminate()
   try:child.wait(timeout=10)
   except subprocess.TimeoutExpired:child.kill();child.wait()
 nbd_sock.unlink(missing_ok=True)
 sock.unlink(missing_ok=True);image.unlink(missing_ok=True);(out/'memory.bin').unlink(missing_ok=True)
 if boot_image!=image:boot_image.unlink(missing_ok=True)
