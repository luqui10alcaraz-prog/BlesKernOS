#!/usr/bin/env python3
"""Build a disposable Wine diagnostic USB image from an existing BFS4 disk.

The copied disk retains its original contents and prefix. The source is never
written; output directories must be new. This does not write a physical USB.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

import bfs4
from bfs4_update import Editor
from lbs_kernel import install_kernel


def sha(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base', type=Path, required=True)
    p.add_argument('--kernel-dir', type=Path, required=True)
    p.add_argument('--launcher', type=Path, required=True)
    p.add_argument('--mbr', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    base, kernel, launcher, mbr = (a.base.resolve(strict=True),
        a.kernel_dir.resolve(strict=True), a.launcher.resolve(strict=True),
        a.mbr.resolve(strict=True))
    out = a.out.resolve()
    if out.exists():
        p.error('output directory must be new')
    out.mkdir(parents=True)
    incomplete = out / 'INCOMPLETE'
    incomplete.touch()
    source_hash = sha(base)
    partition = out / 'diagnostic-ata.img'
    shutil.copyfile(base, partition)
    install_kernel(partition, kernel)
    editor = Editor(partition)
    try:
        editor.find('/WINEGATE/bin/wine-launch.ELF')
        launcher_bytes = launcher.read_bytes()
        editor.update('/WINEGATE/bin/wine-launch.ELF', launcher_bytes)
        editor.update('/WINEGATE/bin/wine-phase4.ELF', launcher_bytes)
        editor.finish()
    finally:
        editor.fd.close()
    bfs4.check(partition)
    usb = out / 'diagnostic-usb.img'
    subprocess.run([sys.executable, str(Path(__file__).with_name('build_usb_image.py')),
                    str(usb), str(partition), str(mbr)], check=True)
    if sha(base) != source_hash:
        raise RuntimeError('source image changed while building')
    report = {'source_sha256': source_hash, 'source_unchanged': True,
              'kernel_sha256': sha(kernel / 'kernel.bin'),
              'stage2_sha256': sha(kernel / 'stage2.bin'),
              'launcher_sha256': sha(launcher), 'mbr_sha256': sha(mbr),
              'ata_sha256': sha(partition), 'usb_sha256': sha(usb),
              'contains_copied_user_data': True,
              'scope': 'image construction and filesystem check; boot and hardware remain unverified'}
    (out / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    incomplete.unlink()
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
