#!/usr/bin/env python3
"""Assemble BIOS boot profiles; preserve default bytes and reject bad bounds."""
from pathlib import Path
import subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
 out=Path(tmp)
 def assemble(name,defines,success=True):
  path=out/(name+'.bin')
  r=subprocess.run(['nasm','-f','bin','-DKERNEL_SECTORS=1','-DKERNEL_CHECKSUM=0',
                   *defines,str(ROOT/'boot/stage2.asm'),'-o',str(path)],text=True,capture_output=True)
  assert (r.returncode==0)==success,(name,r.stderr)
  if success:
   data=path.read_bytes();assert len(data)==4096;return data
 baseline=assemble('default',[])
 assert baseline==assemble('explicit32',['-DVBE_BOOT_BPP=32'])
 assert baseline!=assemble('legacy8',['-DVBE_BOOT_BPP=8'])
 assemble('invalid-bpp',['-DVBE_BOOT_BPP=7'],False)
 explicit=assemble('800',['-DVBE_BOOT_WIDTH=800','-DVBE_BOOT_HEIGHT=600'])
 native=assemble('1024',['-DVBE_BOOT_WIDTH=1024','-DVBE_BOOT_HEIGHT=768'])
 panel=assemble('1400',['-DVBE_BOOT_WIDTH=1400','-DVBE_BOOT_HEIGHT=1050'])
 oem=assemble('oem',['-DVBE_BOOT_WIDTH=1400','-DVBE_BOOT_HEIGHT=1050','-DVBE_OEM_MODELIST=1'])
 assert oem!=panel
 assert baseline==explicit
 changed=[i for i,(a,b) in enumerate(zip(baseline,native)) if a!=b]
 assert len(changed)==4 and changed[1]==changed[0]+1 and changed[3]==changed[2]+1
 assert baseline[changed[0]:changed[0]+2]==(800).to_bytes(2,'little')
 assert native[changed[0]:changed[0]+2]==(1024).to_bytes(2,'little')
 assert baseline[changed[2]:changed[2]+2]==(600).to_bytes(2,'little')
 assert native[changed[2]:changed[2]+2]==(768).to_bytes(2,'little')
 assert [i for i,(a,b) in enumerate(zip(baseline,panel)) if a!=b]==changed
 assert panel[changed[0]:changed[0]+2]==(1400).to_bytes(2,'little')
 assert panel[changed[2]:changed[2]+2]==(1050).to_bytes(2,'little')
 for flag in ['-DVBE_BOOT_WIDTH=0','-DVBE_BOOT_WIDTH=65536','-DVBE_BOOT_HEIGHT=0','-DVBE_BOOT_HEIGHT=4096']:
  assemble('bad',[flag],False)
print('PASS: Stage2 4096-byte profiles, default identical, only BIOS width/height operands change, invalid bounds rejected')
