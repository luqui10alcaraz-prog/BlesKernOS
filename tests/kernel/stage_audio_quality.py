#!/usr/bin/env python3
"""Stage a stopped image for the native OSS or Wine PCM quality test."""
import argparse
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from bfs4_update import Editor
from lbs_kernel import install_kernel


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'image', 'kernel-dir', 'wav', 'launcher', 'program'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--native', action='store_true')
    parser.add_argument('--diagnostic-wine-launcher', type=Path)
    args = parser.parse_args()
    if args.image.exists():
        parser.error('use a new image')
    # Keep the source untouched and write only to a new path.
    shutil.copyfile(args.base, args.image)
    install_kernel(args.image, args.kernel_dir)
    editor = Editor(args.image)
    try:
        editor.mkdir('/SYSTEM/TEST')
        program = '/SYSTEM/TEST/NATIVEPCM.ELF' if args.native else '/SYSTEM/TEST/CLASSICWIN.EXE'
        files = {
            '/SYSTEM/DRIVERS/AC97.DVR': args.kernel_dir / 'AC97.DVR',
            '/SYSTEM/PROGRAMS/QUALITY.BEX': args.launcher,
            '/SYSTEM/TEST/QUALITY.WAV': args.wav,
            program: args.program,
        }
        if args.diagnostic_wine_launcher:
            files['/WINEGATE/bin/wine-launch.ELF'] = args.diagnostic_wine_launcher
        for guest, host in files.items():
            editor.update(guest, host.read_bytes())
        editor.update('/SYSTEM/USER/CONFIG/STARTUP.INI',
                      b'4|1|1|10|0|1|30000|Audio quality|/SYSTEM/PROGRAMS/QUALITY.BEX||Test\n')
        editor.update('/SYSTEM/USER/CONFIG/SCREENSV.INI', b'enabled=0\ntimeout=3600\n')
        editor.finish()
    finally:
        editor.fd.close()


if __name__ == '__main__':
    main()
