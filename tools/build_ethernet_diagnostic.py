#!/usr/bin/env python3
"""Build a separate bootable BFS4 Ethernet diagnostic disk from a base image."""
import argparse
import os
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import bfs4
from bfs4_update import Editor

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--base', type=Path, default=ROOT / 'build/lan-validation.img')
parser.add_argument('--output', type=Path, default=ROOT / 'build/ethernet-diagnostic.img')
args = parser.parse_args()
base, output = args.base.resolve(), args.output.resolve()
if base == output or output.exists():
    parser.error('output must be a new file distinct from the base')
temporary = output.with_name(output.name + '.tmp')
if temporary.exists():
    parser.error('temporary output already exists')
if (ROOT / 'build/stage2.bin').stat().st_mtime_ns < (ROOT / 'build/kernel.bin').stat().st_mtime_ns:
    parser.error('stage2 is older than the kernel')
bfs4.check(base)
try:
    shutil.copyfile(base, temporary)
    with temporary.open('r+b') as disk:
        disk.seek(512)
        disk.write((ROOT / 'build/stage2.bin').read_bytes())
        disk.seek(9 * 512)
        disk.write((ROOT / 'build/kernel.bin').read_bytes())
    editor = Editor(temporary)
    try:
        for guest, source in {
            '/SYSTEM/DRIVERS/RTL8139.DVR': 'build/system/drivers/RTL8139.DVR',
            '/SYSTEM/DRIVERS/NETSTACK.DVR': 'build/system/drivers/NETSTACK.DVR',
            '/SYSTEM/DOCS/ETHDIAG.TXT': 'docs/platform/ethernet-diagnostic.md',
        }.items():
            editor.mkdir(str(Path(guest).parent))
            editor.update(guest, (ROOT / source).read_bytes())
        editor.finish()
    finally:
        if not editor.fd.closed:
            editor.fd.close()
    bfs4.check(temporary)
    os.replace(temporary, output)
finally:
    temporary.unlink(missing_ok=True)
print('Diagnostic disk:', output)
