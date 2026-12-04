#!/usr/bin/env python3
"""Build and host-check Gen2; optionally prepare a separate offline test image.

No host check here proves execution on Intel hardware or measures physical FPS.
Run under Linux/WSL with the repository toolchain and 32-bit ASan/UBSan installed.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out', type=Path, default=ROOT/'build/intel-gen2-validation')
    p.add_argument('--base', type=Path, help='offline BFS4 partition image to clone')
    p.add_argument('--cpu-present', action='store_true', help='A/B driver: retain CPU presentation')
    a = p.parse_args()
    out = a.out.resolve()
    if not out.is_relative_to(ROOT):
        p.error('--out must be inside the repository')
    out.mkdir(parents=True, exist_ok=True)
    result = {'hardware_tested': False, 'benchmarks': None,
              'cpu_present': a.cpu_present, 'checks': []}

    def run(name, command):
        started = time.monotonic()
        log = out/(name+'.log')
        with log.open('w') as f:
            proc = subprocess.run(command, cwd=ROOT, stdout=f, stderr=subprocess.STDOUT)
        result['checks'].append({'name': name, 'command': command, 'exit_code': proc.returncode,
                                 'host_seconds': round(time.monotonic()-started, 3), 'log': str(log)})
        (out/'result.json').write_text(json.dumps(result, indent=2)+'\n')
        print(name, 'PASS' if proc.returncode == 0 else 'FAIL', flush=True)
        if proc.returncode:
            print(log.read_text()[-6000:])
            raise SystemExit(proc.returncode)

    driver = out/'INTELGMA.DVR'
    driver.unlink(missing_ok=True)  # Rebuild when diagnostic defines change.
    target = str(driver.relative_to(ROOT))
    run('driver-build', ['make', '-f', 'Makefile', 'CC=gcc -Wextra -Werror',
                        'INTELGMA_DVR='+target, 'INTEL_GMA_TRACE=1',
                        'INTEL_GMA_HW_CURSOR=0',
                        'INTEL_GMA_CPU_PRESENT='+str(int(a.cpu_present)), target])
    cursor_target=str((out/'INTELGMA-CURSOR.DVR').relative_to(ROOT))
    (ROOT/cursor_target).unlink(missing_ok=True)
    run('cursor-build', ['make', '-f', 'Makefile', 'CC=gcc -Wextra -Werror',
                         'INTELGMA_DVR='+cursor_target, 'INTEL_GMA_TRACE=1',
                         'INTEL_GMA_HW_CURSOR=1', cursor_target])
    run('kernel-build', ['make', '-f', 'Makefile', '-W', 'programs/gfxdiag_bench.inc',
                         'build/kernel.bin', 'build/stage2.bin', 'build/system/services/vision.o'])
    for test in ['tests/kernel/test_intel_gen2.py', 'tests/kernel/test_intel_arena.py',
                 'tests/desktop/test_mesa_gpu_state.py',
                 'tests/kernel/test_intel_cursor.py', 'tests/kernel/test_stage2_boot_profile.py',
                 'tests/graphics/test_gpu_desktop_policy.py',
                 'tests/graphics/test_2d_window_move.py',
                 'tests/graphics/test_gui_damage_raster.py',
                 'tests/graphics/test_window_content_occlusion.py']:
        run(Path(test).stem, [sys.executable, test])

    paths = [driver, ROOT/cursor_target, ROOT/'build/kernel.bin', ROOT/'build/stage2.bin',
             ROOT/'build/system/services/vision.o']
    if a.base:
        sys.path.insert(0, str(ROOT/'tools'))
        import bfs4
        from bfs4_update import Editor
        from update_hardware_image import offline
        base = a.base.resolve()
        image = out/'travelmate250-test.img'
        if image == base:
            p.error('output image must differ from base')
        offline(base)
        offline(image)
        bfs4.check(base)
        shutil.copyfile(base, image)
        editor = Editor(image)
        try:
            editor.update('/SYSTEM/DRIVERS/INTELGMA.DVR', driver.read_bytes())
            editor.update('/SYSTEM/SERVICES/VISION.BEX', (ROOT/'build/system/services/vision.o').read_bytes())
            editor.finish()
        finally:
            editor.fd.close()
        kernel = (ROOT/'build/kernel.bin').read_bytes()
        stage = (ROOT/'build/stage2.bin').read_bytes()
        assert len(stage) == 4096 and len(kernel) <= 1280*1024
        with image.open('r+b') as f:
            f.seek(512)
            f.write(stage)
            f.seek(9*512)
            f.write(kernel.ljust(1280*1024, b'\0'))
        bfs4.check(image)
        editor = Editor(image)
        try:
            assert editor.contents('/SYSTEM/DRIVERS/INTELGMA.DVR') == driver.read_bytes()
            assert editor.contents('/SYSTEM/SERVICES/VISION.BEX') == (ROOT/'build/system/services/vision.o').read_bytes()
        finally:
            editor.fd.close()
        run('usb-build', [sys.executable, 'tools/build_usb_image.py',
                          str(out/'travelmate250-usb.img'), str(image), 'build/mbr.bin'])
        bfs4.check(out/'travelmate250-usb.img', boot_sectors=2048+bfs4.BOOT_SECTORS)
        paths += [image, out/'travelmate250-usb.img']
    result['artifacts'] = {}
    for path in paths:
        with path.open('rb') as f:
            digest = hashlib.file_digest(f, 'sha256').hexdigest()
        result['artifacts'][str(path)] = {'bytes': path.stat().st_size, 'sha256': digest}
    sources = ['kernel/drivers/graphics/intel_gma9xx_dvr.c',
               'kernel/drivers/graphics/intel_i830_2d.inc',
               'kernel/drivers/graphics/intel_i830_3d.inc',
               'kernel/drivers/graphics/intel_i830_cursor.inc',
               'kernel/drivers/graphics/intel_i830_regs.h',
               'kernel/drivers/graphics/intel_i830_common.h',
               'programs/shell.c', 'programs/gfxdiag_bench.inc', 'gui/compositor.c', 'boot/stage2.asm',
               'Makefile', 'tests/kernel/test_intel_gen2.py', 'tests/kernel/test_intel_cursor.py']
    result['source_sha256'] = {s: hashlib.sha256((ROOT/s).read_bytes()).hexdigest() for s in sources}
    (out/'result.json').write_text(json.dumps(result, indent=2)+'\n')


if __name__ == '__main__':
    main()
