#!/usr/bin/env python3
"""Create a separate, provisional LAN validation disk; never modify the base."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import bfs4
from bfs4_update import Editor

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--base', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
base, output = args.base.resolve(), args.output.resolve()
temporary = output.with_name(output.name + '.tmp')
if base == output or output.exists() or temporary.exists():
    parser.error('output and temporary file must not already exist or equal the base')
stage, kernel = ROOT/'build/stage2.bin', ROOT/'build/kernel.bin'
if stage.stat().st_mtime_ns < kernel.stat().st_mtime_ns:
    parser.error('stage2 is older than the kernel')
payloads = {
    '/SYSTEM/SERVICES/LAND.BEX': 'build/system/services/land.o',
    '/SYSTEM/SERVICES/LANFILES.BEX': 'build/system/services/lanfiles.o',
    '/SYSTEM/SERVICES/LANMOUNT.BEX': 'build/system/services/lanmount.o',
    '/SYSTEM/SERVICES/VISION.BEX': 'build/system/services/vision.o',
    '/SYSTEM/CONTROL/NETWORK.CPL': 'build/system/control/network.o',
    '/SYSTEM/CONTROL/CONTROL.BEX': 'build/system/control/control_panel.o',
    '/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX': 'build/programs/network_neighborhood.o',
    '/SYSTEM/PROGRAMS/FILE.BEX': 'build/programs/filebrowser.o',
    '/SYSTEM/DRIVERS/NETSTACK.DVR': 'build/system/drivers/NETSTACK.DVR',
    '/SYSTEM/DRIVERS/RTL8139.DVR': 'build/system/drivers/RTL8139.DVR',
    '/ICONS/NETWORK.BMP': 'assets/icons/NETWORK.BMP',
}
for header in (ROOT/'sdk/include').glob('bleskernos_lan*.h'):
    payloads['/SYSTEM/SDK/INCLUDE/'+header.name.upper()]=str(header.relative_to(ROOT))
payloads['/SYSTEM/SDK/INCLUDE/BLESKERNOS_API.H']='sdk/include/bleskernos_api.h'
payloads['/SYSTEM/SDK/INCLUDE/STDBOOL.H']='sdk/include/stdbool.h'
payloads['/SYSTEM/SDK/INCLUDE/BLESKERNOS_ADMIN.H']='sdk/include/bleskernos_admin.h'
payloads['/SYSTEM/SDK/INCLUDE/BLESKERNOS_VFS_PROVIDER.H']='sdk/include/bleskernos_vfs_provider.h'
for source in payloads.values():
    if not (ROOT/source).is_file(): parser.error('missing build artifact: '+source)
bfs4.check(base)
try:
    shutil.copyfile(base, temporary)
    with temporary.open('r+b') as disk:
        disk.seek(512);disk.write(stage.read_bytes())
        disk.seek(9*512);disk.write(kernel.read_bytes())
    editor=Editor(temporary)
    try:
        for guest,source in payloads.items():
            editor.mkdir(str(Path(guest).parent))
            editor.update(guest,(ROOT/source).read_bytes())
        try:associations=editor.contents('/ASSOC.INI')
        except FileNotFoundError:associations=(ROOT/'config/desktop/Associations.INI').read_bytes()
        if not any(line.upper().startswith(b'LAN=') for line in associations.splitlines()):
            editor.update('/ASSOC.INI',associations.rstrip()+b'\nLAN=/ICONS/NETWORK.BMP|/SYSTEM/PROGRAMS/NETWORK_NEIGHBORHOOD.BEX\n')
        editor.finish()
    finally:
        if not editor.fd.closed: editor.fd.close()
    bfs4.check(temporary)
    # Exclusive creation prevents replacing an image that appeared meanwhile.
    with temporary.open('rb') as src, output.open('xb') as dst:
        shutil.copyfileobj(src,dst,1024*1024)
    def digest(path):
        result=hashlib.sha256()
        with path.open('rb') as disk:
            for chunk in iter(lambda:disk.read(1024*1024),b''): result.update(chunk)
        return result.hexdigest()
    if digest(output)!=digest(temporary): raise OSError('output copy differs from verified image')
    bfs4.check(output)
    print('Validation disk:',output,'SHA256:',digest(output))
finally:
    temporary.unlink(missing_ok=True)
