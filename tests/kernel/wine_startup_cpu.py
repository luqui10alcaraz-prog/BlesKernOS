"""Diagnostic startup CPU samples via QMP HMP, symbolized offline."""
import bisect
import json
import random
import re
import subprocess
import time

def parse_registers(text):
    eip=re.search(r"\bEIP=([0-9a-fA-F]+)",text)
    cpl=re.search(r"\bCPL=([0-3])\b",text)
    if not eip or not cpl:
        raise ValueError("missing EIP/CPL")
    return int(eip[1],16),int(cpl[1])

def symbol_ranges(nm_text):
    rows=[]
    for line in nm_text.splitlines():
        m=re.fullmatch(r"([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+[tT]\s+(.+)",line.strip())
        if m and int(m[2],16):
            start=int(m[1],16)
            rows.append((start,start+int(m[2],16),m[3]))
    return sorted(rows)

class StartupCPUProfile:
    def __init__(self,path,elf,capture,start,clock=time.monotonic,interval=.5):
        self.path=path
        self.capture=capture
        self.start=start
        self.clock=clock
        self.interval=interval
        self.random=random.Random(721)
        self.next_sample=start
        self.ranges=symbol_ranges(subprocess.check_output(
            ["nm","-n","-S",str(elf)],text=True))
        self.starts=[r[0] for r in self.ranges]

    def sample(self):
        now=self.clock()
        if now<self.next_sample:return
        self.next_sample=now+self.interval*self.random.uniform(.7,1.3)
        row={"host_seconds_since_launch":round(now-self.start,4)}
        try:
            eip,cpl=parse_registers(self.capture())
            row.update(eip=f"0x{eip:08x}",cpl=cpl)
            if cpl==0:
                i=bisect.bisect_right(self.starts,eip)-1
                if i>=0 and eip<self.ranges[i][1]:
                    row["symbol"]=self.ranges[i][2]
        except Exception as exc:
            row["capture_error"]=type(exc).__name__
        try:
            with self.path.open("a",encoding="utf-8") as f:
                f.write(json.dumps(row)+"\n")
        except OSError:
            pass
