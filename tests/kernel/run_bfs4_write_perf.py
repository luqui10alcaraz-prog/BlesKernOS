#!/usr/bin/env python3
"""Isolate durable native VFS/BFS4 small writes from Wine service startup."""
import argparse
import hashlib
import json
import re
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from bfs4_update import Editor

def sha(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda:f.read(1024*1024),b""):h.update(chunk)
    return h.hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--base",type=Path,required=True)
    p.add_argument("--kernel-dir",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    p.add_argument("--disk-bus",choices=("ide","usb-uhci"),required=True)
    p.add_argument("--ram",type=int,default=192)
    p.add_argument("--timeout",type=int,default=360)
    p.add_argument("--cached",action="store_true",help="256 KiB file, nearby overwrites, full-file verification")
    a=p.parse_args()
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
    base=a.base.resolve();kd=a.kernel_dir.resolve()
    img=out/"test.img";part=out/"part.img";obj=out/"bfswrite.o";log=out/"boot.log"
    source=ROOT/"tests/userland/bfs4_write_perf.c"
    extra=["-DBFSWRITE_CACHED"] if a.cached else []
    subprocess.run(["gcc",*extra,"-m32","-march=pentium3","-mfpmath=387","-mno-sse","-mno-sse2",
                    "-ffreestanding","-fno-builtin","-nostdlib","-nostdinc","-Os","-fno-pic",
                    "-fno-pie","-fno-stack-protector","-I"+str(ROOT),
                    "-I"+str(ROOT/"kernel/libc/include"),"-c",str(source),"-o",str(obj)],check=True)
    proc=None
    with tempfile.TemporaryDirectory(prefix="bk-write-perf-",dir="/tmp") as tmp:
        sock=Path(tmp)/"qmp.sock"
        try:
            subprocess.run(["cp","--reflink=auto",str(base),str(part)],check=True)
            with part.open("r+b") as f:
                f.seek(512);f.write((kd/"stage2.bin").read_bytes())
                f.seek(9*512);f.write((kd/"kernel.bin").read_bytes())
            payload=bytes((i*37+i//251)&255 for i in range(256*1024 if a.cached else 9*1024*1024))
            editor=Editor(part,timestamp=1700000000)
            editor.update("/SYSTEM/PROGRAMS/BFSWRITE.BEX",obj.read_bytes())
            editor.update("/SYSTEM/PROGRAMS/BFSWRITE.DAT",payload)
            editor.update("/SYSTEM/USER/CONFIG/STARTUP.INI",
                          b"4|1|1|10|0|1|30000|BFS write probe|/SYSTEM/PROGRAMS/BFSWRITE.BEX||Native write test\n")
            editor.finish()
            artifacts={"base_sha256":sha(base),"kernel_sha256":sha(kd/"kernel.bin"),
                       "stage2_sha256":sha(kd/"stage2.bin"),"fixture_sha256":sha(obj),
                       "data_sha256":hashlib.sha256(payload).hexdigest(),"ram_mib":a.ram,
                       "disk_bus":a.disk_bus,"cached":a.cached,"cpu":"pentium3","smp":1,"accel":"tcg"}
            (out/"artifacts.json").write_text(json.dumps(artifacts,indent=2)+"\n")
            if a.disk_bus=="usb-uhci":
                subprocess.run([sys.executable,str(ROOT/"tools/build_usb_image.py"),
                                str(img),str(part),str(ROOT/"build/mbr.bin")],check=True)
                part.unlink()
                disk=["-drive",f"file={img},format=raw,if=none,id=osdisk",
                      "-device","piix3-usb-uhci,id=usb","-device","usb-storage,bus=usb.0,drive=osdisk,bootindex=1"]
            else:
                part.rename(img);disk=["-drive",f"file={img},format=raw,if=ide"]
            cmd=["qemu-system-i386","-accel","tcg","-cpu","pentium3","-smp","1","-m",str(a.ram),
                 *disk,"-snapshot","-vga","std","-display","none","-serial",f"file:{log}",
                 "-qmp",f"unix:{sock},server=on,wait=off","-nodefaults","-no-reboot","-no-shutdown"]
            (out/"command.json").write_text(json.dumps(cmd,indent=2)+"\n")
            with (out/"qemu.log").open("w") as err:
                proc=subprocess.Popen(cmd,stderr=err)
                deadline=time.monotonic()+a.timeout
                while not sock.exists():
                    if proc.poll() is not None or time.monotonic()>=deadline:raise RuntimeError("QMP startup failed")
                    time.sleep(.1)
                with socket.socket(socket.AF_UNIX) as s:
                    s.settimeout(15);s.connect(str(sock))
                    with s.makefile("rwb",buffering=0) as f:
                        f.readline()
                        def qmp(name):
                            f.write((json.dumps({"execute":name})+"\n").encode())
                            while True:
                                r=json.loads(f.readline())
                                if "error" in r:raise RuntimeError(r["error"])
                                if "return" in r:return r["return"]
                        qmp("qmp_capabilities")
                        samples={}
                        markers=(("ready","[BFSWRITE] READY"),("writes","[BFSWRITE] WRITES"),("done","[BFSWRITE] DONE"))
                        while time.monotonic()<deadline:
                            text=log.read_text(errors="replace") if log.exists() else ""
                            if "[PANIC]" in text or "[TASK] excepcion" in text:raise RuntimeError("guest fault")
                            if proc.poll() is not None:raise RuntimeError("QEMU exited")
                            for stage,marker in markers:
                                if stage not in samples and marker in text:
                                    samples[stage]={"host_monotonic":time.monotonic(),"blockstats":qmp("query-blockstats")}
                                    (out/"io-samples.json").write_text(json.dumps(samples,indent=2)+"\n")
                            if "done" in samples:break
                            time.sleep(.1)
                        else:raise TimeoutError("native write test did not finish")
                        m=re.search(r"\[BFSWRITE\] WRITES bytes=(\d+) ticks=(\d+) hz=(\d+) valid=(\d+)",text)
                        done=re.search(r"\[BFSWRITE\] DONE result=(PASS|FAIL) verified=(\d+)",text)
                        if not m or not done:raise RuntimeError("missing test markers")
                        b,t,hz,valid=map(int,m.groups())
                        ok=b==32 and valid==1 and hz>0 and done.groups()==("PASS","32") and (not a.cached or "[BFSWRITE] FULLVERIFY bytes=262144" in text)
                        root_device="usb0" if a.disk_bus=="usb-uhci" else "ata0"
                        root_verified=f"Montado {root_device} OK" in text
                        primary_device="osdisk" if a.disk_bus=="usb-uhci" else "ide0-hd0"
                        def stats(stage):
                            rows=[r["stats"] for r in samples[stage]["blockstats"] if r.get("device")==primary_device]
                            if len(rows)!=1:raise RuntimeError("ambiguous primary disk counters")
                            return rows[0]
                        before,after=stats("ready"),stats("writes")
                        deltas={k:after[k]-before[k] for k in ("rd_operations","wr_operations","flush_operations","rd_bytes","wr_bytes")}
                        ok=ok and root_verified and all(v>=0 for v in deltas.values()) and deltas["wr_operations"]>0
                        result={"result":"PASS" if ok else "FAIL","bytes":b,"guest_ticks":t,"guest_hz":hz,
                                "root_verified":root_verified,"primary_disk_delta":deltas,
                                "guest_seconds":t/hz if hz else None,"verified_sectors":int(done[2]),
                                "io_samples":"io-samples.json","cached":a.cached,
                                "limits":"QMP marker samples include other guest activity; synthetic VFS writes, not Wine startup."}
                        (out/"result.json").write_text(json.dumps(result,indent=2)+"\n")
                        print(json.dumps(result,indent=2))
                        if not ok:raise RuntimeError("write probe failed")
                        qmp("quit")
                        proc.wait(timeout=10)
        finally:
            if proc is not None and proc.poll() is None:
                proc.terminate();proc.wait(timeout=10)
            img.unlink(missing_ok=True);part.unlink(missing_ok=True)

if __name__=="__main__":main()
