#!/usr/bin/env python3
"""Profile a disposable native Windows QEMU session through QMP.

A headless profiler is installed in a private image copy; the source image is
never modified. Records host submission-to-completed-GUI-frame latency, not
physical display latency. Verify the active driver in the resulting logs.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import socket
import statistics
import struct
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from bfs4_update import Editor

class QMP:
    def __init__(self,port):
        self.sock=socket.create_connection(('127.0.0.1',port),timeout=10)
        self.stream=self.sock.makefile('rwb');self.stream.readline()
        self.call('qmp_capabilities')
    def call(self,name,args=None):
        self.stream.write((json.dumps({'execute':name,'arguments':args or {}})+'\n').encode());self.stream.flush()
        while True:
            r=json.loads(self.stream.readline())
            if 'error' in r:raise RuntimeError(r['error'])
            if 'return' in r:return r['return']
    def hmp(self,text):return self.call('human-monitor-command',{'command-line':text})

def free_port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0));return sock.getsockname()[1]

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--image',type=Path,required=True)
    ap.add_argument('--kernel-elf',type=Path,required=True)
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--qemu',default=r'C:\Program Files\qemu\qemu-system-i386.exe')
    ap.add_argument('--display',default='sdl,gl=on')
    ap.add_argument('--device',default='virtio-gpu-gl-pci')
    ap.add_argument('--video',default='std',choices=['std','vmware','none'])
    ap.add_argument('--drag-content',action='store_true',help='test content dragging on the private image; --device none permits 2D-only tests')
    ap.add_argument('--samples',type=int,default=24)
    args=ap.parse_args();out=args.out.resolve()
    out.mkdir(parents=True,exist_ok=False)
    kernel=args.kernel_elf.resolve().relative_to(ROOT).as_posix()
    nm=subprocess.check_output(['wsl','-d','Ubuntu','--cd',str(ROOT),'--exec','nm','-S',kernel],text=True)
    symbols={}
    for line in nm.splitlines():
        m=re.match(r'([0-9a-f]+)\s+([0-9a-f]+)\s+\w\s+(\S+)$',line)
        if m:symbols[m[3]]=(int(m[1],16),int(m[2],16))
    header=(ROOT/'kernel/include/perfmon.h').read_text()
    scopes=re.findall(r'\bPERF_SCOPE_[A-Z0-9_]+\b',header.split('PERF_SCOPE_GUI_EVENTS = 0,')[1].split('PERF_SCOPE_COUNT')[0])
    scopes=['PERF_SCOPE_GUI_EVENTS']+scopes
    gui_offset=96+256*12+4+len(scopes)*36+16*4+5*4
    probe=out/'probe.o'
    subprocess.run(['wsl','-d','Ubuntu','--cd',str(ROOT),'--exec','gcc','-m32','-march=pentium3',
        '-ffreestanding','-fno-pic','-fno-pie','-fno-stack-protector','-nostdinc',
        '-Ikernel/libc/include','-I.','-Ikernel','-Iprograms','-c','tests/userland/desktop_latency_probe.c',
        '-o',probe.relative_to(ROOT).as_posix()],check=True)
    image=out/'guest.img';shutil.copyfile(args.image.resolve(),image)
    editor=Editor(image)
    try:
        editor.update('/SYSTEM/PROGRAMS/LATPROBE.BEX',probe.read_bytes())
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
            b'4|1|1|10|0|1|1000|Probe|/SYSTEM/PROGRAMS/LATPROBE.BEX||Desktop profiling\n')
        editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI',b'enabled=0\ntimeout=300\n')
        if args.drag_content:
            editor.update('/SYSTEM/USER/CONFIG/DISPLAY.INI',b'drag_outline=0\n')
        editor.finish()
    finally:
        if not editor.fd.closed:editor.fd.close()
    serial=out/'serial.log';qport=free_port()
    cmd=[args.qemu,'-accel','whpx','-machine','pc,kernel-irqchip=off','-cpu','Westmere',
         '-smp','2','-m','256','-vga',args.video,'-display',args.display,
         '-drive',f'file={image},format=raw,if=ide','-snapshot','-boot','c',
         '-serial',f'file:{serial}','-qmp',f'tcp:127.0.0.1:{qport},server=on,wait=off',
         '-no-reboot','-no-shutdown']
    if args.device!='none':cmd+=['-device',args.device]
    (out/'inputs.json').write_text(json.dumps({'command':cmd,'image':str(args.image.resolve()),
        'kernel_elf':str(args.kernel_elf.resolve()),'gui_offset':gui_offset,'scopes':scopes},indent=2))
    with (out/'qemu.log').open('w') as log:
        startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
        proc=subprocess.Popen(cmd,stdout=log,stderr=log,startupinfo=startup)
        qmp=None
        try:
            until=time.monotonic()+180
            while time.monotonic()<until:
                if proc.poll() is not None:raise RuntimeError((out/'qemu.log').read_text())
                text=serial.read_text(errors='replace') if serial.exists() else ''
                if '[VISION] no se pudo iniciar' in text:raise RuntimeError(text[-4000:])
                if '[DESKTOP:PROBE] enabled' in text:break
                time.sleep(.25)
            else:raise TimeoutError(text[-4000:])
            qmp=QMP(qport);time.sleep(4)
            def dump(address,size):
                path=out/'memory.bin'
                qmp.hmp(f'pmemsave {address:#x} {size} "{path.as_posix()}"')
                data=path.read_bytes();assert len(data)==size;return data
            def stats():
                raw=dump(*symbols['g_stats'])
                gui=struct.unpack_from('<9I',raw,gui_offset)
                phases={}
                for i,name in enumerate(scopes):
                    off=3172+i*36
                    calls=struct.unpack_from('<I',raw,off)[0]
                    total,maximum=struct.unpack_from('<QQ',raw,off+20)
                    phases[name]={'calls':calls,'cycles':total,'max_cycles':maximum}
                return {'gui':dict(zip(['loops','events','moves','frames','content','full','cursor','hwcur','gpu'],gui)),
                        'scopes':phases}
            def move(x,y):
                nonlocal position
                while position!=[x,y]:
                    dx=max(-35,min(35,x-position[0]));dy=max(-35,min(35,y-position[1]))
                    qmp.hmp(f'mouse_move {dx} {dy}');position[0]+=dx;position[1]+=dy
            def click(x,y):
                move(x,y);qmp.hmp('mouse_button 1');time.sleep(.06);qmp.hmp('mouse_button 0');time.sleep(.2)
            def report():
                time.sleep(.25)
            dimensions=re.findall(r'(\d{3,4})x(\d{3,4})(?:x32| bpp=32)',text)
            width,height=map(int,dimensions[-1]) if dimensions else (1400,1050)
            # The desktop pointer gives the actual dimensions even if a
            # startup preference changed the initial firmware resolution.
            print(f'BOOT {width}x{height}; native WHPX; VGA={args.video}, device={args.device} (verify serial log for active driver)',flush=True)
            for _ in range(45):qmp.hmp('mouse_move -80 -80');time.sleep(.01)
            position=[0,0]
            # Read active screen dimensions from a QMP screendump where supported.
            try:
                shot=out/'boot.ppm';qmp.call('screendump',{'filename':str(shot)})
                with shot.open('rb') as f:
                    assert f.readline().strip()==b'P6'
                    line=f.readline()
                    while line.startswith(b'#'):line=f.readline()
                    width,height=map(int,line.split())
            except Exception:pass
            bar_y=height-52;start_x=width//2;start_y=bar_y+25
            menu_y=bar_y-(8*38+6)+1
            results=[]
            def hover_phase(name):
                before=stats();started=time.perf_counter();latency=[];timeouts=0
                for i in range(args.samples):
                    # Use nonstructural bottom rows first, then submenu rows.
                    row=[6,7,1,0,2,3,4,5][i%8]
                    prior=stats()['gui']['frames'];sent=time.perf_counter()
                    move(start_x,menu_y+3+row*38+19)
                    deadline=time.perf_counter()+2
                    while time.perf_counter()<deadline:
                        if stats()['gui']['frames']!=prior:break
                        time.sleep(.002)
                    else:timeouts+=1
                    latency.append((time.perf_counter()-sent)*1000)
                    time.sleep(.035)
                after=stats();elapsed=time.perf_counter()-started
                ordered=sorted(latency)
                result={'phase':name,'elapsed_s':elapsed,'samples':len(latency),'timeouts':timeouts,
                    'frame_response_ms':{'median':statistics.median(latency),'p95':ordered[int((len(ordered)-1)*.95)],'max':max(latency)},
                    'gui_delta':{k:after['gui'][k]-before['gui'][k] for k in before['gui']},
                    'scope_delta':{k:{n:after['scopes'][k][n]-before['scopes'][k][n] for n in ('calls','cycles')}
                                   for k in before['scopes']}}
                results.append(result);print(json.dumps(result),flush=True);report()
                try:qmp.call('screendump',{'filename':str(out/(name+'.ppm'))})
                except RuntimeError:pass
            report()
            click(start_x,start_y);hover_phase('start_hover_no_window')
            # Start -> Run; launch an ordinary window, then repeat the same input.
            click(start_x,menu_y+3+38+19)
            time.sleep(.5)
            for char in '/SYSTEM/PROGRAMS/FILE.BEX':
                key={'/':'slash','.':'dot','_':'shift-minus'}.get(char,char.lower())
                qmp.hmp('sendkey '+key);time.sleep(.02)
            open_frame=stats()['gui']['frames'];opened=time.perf_counter()
            qmp.hmp('sendkey ret')
            deadline=time.perf_counter()+8
            while time.perf_counter()<deadline:
                current=serial.read_text(errors='replace')
                if 'process=file.bex' in current and stats()['gui']['frames']!=open_frame:break
                time.sleep(.005)
            else:raise TimeoutError('File Browser did not register a window and complete a GUI frame')
            open_ms=(time.perf_counter()-opened)*1000
            print(f'WINDOW_OPEN {open_ms:.2f} ms (Run submission to registration + completed GUI frame)',flush=True)
            time.sleep(.5)
            click(start_x,start_y);hover_phase('start_hover_with_window')
            if args.drag_content:
                # File Browser's initial title bar. Clicking it also dismisses
                # the open Start hierarchy before copying any window pixels.
                click(250,52);move(250,52)
                before_drag=stats();qmp.hmp('mouse_button 1');time.sleep(.15)
                for i in range(12):
                    prior=stats()['gui']['frames'];move(258+i*8,56+i*4)
                    deadline=time.perf_counter()+2
                    while stats()['gui']['frames']==prior and time.perf_counter()<deadline:time.sleep(.003)
                    time.sleep(.025)
                qmp.hmp('mouse_button 0');time.sleep(.3)
                after_drag=stats()
                results.append({'phase':'window_content_drag','gui_delta':
                    {k:after_drag['gui'][k]-before_drag['gui'][k] for k in before_drag['gui']}})
                qmp.call('screendump',{'filename':str(out/'content_drag.ppm')})
            final_serial=serial.read_text(errors='replace')
            active=re.findall(r'\[DESKTOP:PROBE\].*?gfx=(\S+)',final_serial)
            (out/'result.json').write_text(json.dumps({'results':results,
                'measurement':'host QMP input submission to guest GUI frame counter change; includes polling overhead; not physical scanout',
                'resolution':[width,height],'window_open_ms':open_ms,
                'hardware':'native Windows WHPX, 2 CPUs, 256 MiB',
                'requested_device':args.device,'active_driver':active[-1] if active else 'unknown',
                'hardware_2d_move_observed':'[GUI:2D:MOVE]' in final_serial,
                'virgl_initialization_failed':'virgl could not be initialized' in final_serial},indent=2))
        finally:
            if qmp:
                try:qmp.call('quit')
                except (OSError,ValueError):pass
            if proc.poll() is None:proc.terminate()
            proc.wait(timeout=15)
    result_path=out/'result.json'
    if result_path.exists():
        result=json.loads(result_path.read_text())
        logs=serial.read_text(errors='replace')+(out/'qemu.log').read_text(errors='replace')
        result['virgl_initialization_failed']='virgl could not be initialized' in logs
        result_path.write_text(json.dumps(result,indent=2))

if __name__=='__main__':main()
