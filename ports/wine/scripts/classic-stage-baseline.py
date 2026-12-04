#!/usr/bin/env python3
"""Stage compiled diagnostic fixtures into a NEW copy of a stopped BFS4 image."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'tools'))
from bfs4_update import Editor
from lbs_kernel import BOOT_BYTES, expected_boot


def sha(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--fixture', type=Path, required=True)
    p.add_argument('--probe', type=Path, required=True)
    p.add_argument('--diagnostic-launcher', type=Path, help='optional launcher with diagnostics enabled by default')
    p.add_argument('--guest-exe', type=Path, help='install a Windows fixture at /SYSTEM/TEST/CLASSICWIN.EXE')
    p.add_argument('--guest-msi', type=Path, help='install a test package at /SYSTEM/TEST/CLASSIC.MSI')
    p.add_argument('--kernel-dir', type=Path, help='use a frozen stage 2 and kernel for comparisons')
    a = p.parse_args()
    base = a.base.resolve(strict=True)
    out = a.out.resolve()
    fixture = a.fixture.resolve(strict=True)
    probe = a.probe.resolve(strict=True)
    if out.exists():
        p.error('use a new output directory')
    out.mkdir(parents=True)
    before = sha(base)
    image = out / 'test.img'
    shutil.copyfile(base, image)
    if a.kernel_dir:
        with image.open('r+b') as stream:
            boot = expected_boot(stream.read(BOOT_BYTES), a.kernel_dir)
            stream.seek(0)
            stream.write(boot)
    editor = Editor(image)
    try:
        editor.mkdir('/SYSTEM/TEST')
        editor.update('/SYSTEM/TEST/CLASSICPROBE.ELF', probe.read_bytes())
        if a.guest_exe:
            editor.update('/SYSTEM/TEST/CLASSICWIN.EXE', a.guest_exe.read_bytes())
        if a.guest_msi:
            editor.update('/SYSTEM/TEST/CLASSIC.MSI', a.guest_msi.read_bytes())
        editor.update('/SYSTEM/PROGRAMS/CLASSICBASE.BEX', fixture.read_bytes())
        if a.diagnostic_launcher:
            editor.update('/WINEGATE/bin/wine-launch.ELF', a.diagnostic_launcher.read_bytes())
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
                      b'4|1|1|10|0|1|30000|Wine baseline|/SYSTEM/PROGRAMS/CLASSICBASE.BEX||Disposable test\n')
        editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI', b'enabled=0\ntimeout=3600\n')
        editor.finish()
    finally:
        editor.fd.close()
    after = sha(base)
    report = {'base_sha256_before': before, 'base_sha256_after': after,
              'source_unchanged': before == after, 'image_sha256': sha(image),
              'fixture_sha256': sha(fixture), 'probe_sha256': sha(probe),
              'guest_exe_sha256': sha(a.guest_exe) if a.guest_exe else None,
              'guest_msi_sha256': sha(a.guest_msi) if a.guest_msi else None,
              'diagnostic_launcher_sha256': sha(a.diagnostic_launcher) if a.diagnostic_launcher else None,
              'kernel_sha256': sha(a.kernel_dir / 'kernel.bin') if a.kernel_dir else None,
              'scope': 'diagnostic image with the Wine runtime from the selected base'}
    (out / 'artifacts.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if before != after:
        raise RuntimeError('source image changed during staging')
    print(image)


if __name__ == '__main__':
    main()
