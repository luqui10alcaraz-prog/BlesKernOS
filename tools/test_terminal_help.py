"""Exercise the real Terminal and help child in a disposable Windows QEMU VM."""
import argparse, json, shutil, subprocess, time
from pathlib import Path
from benchmark_desktop_latency import QMP, free_port
from bfs4_update import Editor

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--image',type=Path,required=True)
    ap.add_argument('--out',type=Path,required=True)
    args=ap.parse_args();out=args.out.resolve();out.mkdir(parents=True,exist_ok=False)
    image=out/'guest.img';shutil.copyfile(args.image,image)
    editor=Editor(image)
    try:
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',b'4|1|1|10|0|1|1000|Terminal|/SYSTEM/PROGRAMS/SHELL.BEX||Terminal regression\n')
        editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI',b'enabled=0\ntimeout=300\n')
        editor.finish()
    finally:
        if not editor.fd.closed:editor.fd.close()
    serial=out/'serial.log';port=free_port()
    command=[r'C:\Program Files\qemu\qemu-system-i386.exe','-accel','whpx','-machine','pc,kernel-irqchip=off',
        '-cpu','Westmere','-smp','1','-m','256','-vga','vmware','-display','none',
        '-drive',f'file={image},format=raw,if=ide','-snapshot','-boot','c','-serial',f'file:{serial}',
        '-qmp',f'tcp:127.0.0.1:{port},server=on,wait=off','-no-reboot','-no-shutdown']
    (out/'inputs.json').write_text(json.dumps({'command':command,'image':str(args.image.resolve())},indent=2))
    startup=subprocess.STARTUPINFO();startup.dwFlags|=subprocess.STARTF_USESHOWWINDOW;startup.wShowWindow=0
    qmp=None
    with (out/'qemu.log').open('w') as log:
        proc=subprocess.Popen(command,stdout=log,stderr=log,startupinfo=startup)
        try:
            def read():return serial.read_text(errors='replace') if serial.exists() else ''
            def wait_for(predicate,timeout=40):
                until=time.monotonic()+timeout
                while time.monotonic()<until:
                    text=read()
                    if predicate(text):return text
                    if proc.poll() is not None:raise RuntimeError('QEMU exited: '+text[-2500:])
                    if '[PANIC]' in text or '[TASK] excepcion' in text:raise RuntimeError(text[-3500:])
                    time.sleep(.1)
                raise TimeoutError(read()[-3500:])
            wait_for(lambda t:'Flechas: historial.' in t)
            qmp=QMP(port);time.sleep(1)
            for text in ['help','help -a','help mem','echo HELP_SURVIVED']:
                before=len(read())
                for char in text:
                    key={' ':'spc','-':'minus','_':'shift-minus'}.get(char,('shift-'+char.lower()) if char.isupper() else char)
                    qmp.hmp('sendkey '+key);time.sleep(.065)
                qmp.hmp('sendkey ret')
                expected=('Herramientas externas:' if text in ('help','help -a') else
                          'mem [-b|-k|-m]' if text=='help mem' else 'HELP_SURVIVEDHELP_SURVIVED')
                wait_for(lambda t:expected in t[before:])
                time.sleep(1)
                if qmp.call('query-status')['status']!='running':raise RuntimeError('VM stopped: '+read()[-3500:])
                print('COMPLETED '+text,flush=True)
            text=read()
            assert 'BlesKernOS Terminal - comandos nativos' in text
            assert 'Herramientas externas:' in text
            assert 'HELP_SURVIVED' in text
            assert not any(error in text for error in ('[EXC:RAW]','[PANIC]','[TASK] excepcion','[API] fallo contenido'))
            qmp.call('screendump',{'filename':str(out/'terminal.ppm')})
            (out/'result.json').write_text(json.dumps({'passed':True,'commands':['help','help -a','help mem','echo HELP_SURVIVED']},indent=2))
        except Exception:
            if qmp:
                (out/'registers.txt').write_text(qmp.hmp('info registers'))
                qmp.hmp(f'memsave 0x60000000 0x20000 "{(out/"user-vm.bin").as_posix()}"')
            raise
        finally:
            if qmp:
                try:qmp.call('quit')
                except Exception:pass
            if proc.poll() is None:proc.terminate()
            proc.wait(timeout=10)

if __name__=='__main__':main()
