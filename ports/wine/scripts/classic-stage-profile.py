#!/usr/bin/env python3
"""Stage selected Wine components on a copy of an audited original BFS4 image."""
import argparse
import contextlib
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / 'tools'))
import bfs4
from bfs4_update import Editor
from lbs_kernel import BOOT_BYTES, expected_boot

spec = importlib.util.spec_from_file_location('classic_package', HERE / 'classic-package.py')
package = importlib.util.module_from_spec(spec)
spec.loader.exec_module(package)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base', type=Path, required=True)
    p.add_argument('--inventory', type=Path, required=True, help='classic-image-audit output of this exact disk')
    p.add_argument('--profile', choices=('full', 'core', 'classic'), required=True)
    p.add_argument('--with-component', action='append', default=[], choices=package.ADDONS)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--kernel-dir', type=Path, help='replace stage 2 and kernel on the new image with a matching build')
    a = p.parse_args()
    base = a.base.resolve(strict=True)
    out = a.out.resolve()
    if out.exists():
        p.error('use a new output directory')
    inventory = json.loads(a.inventory.read_text(encoding='utf-8'))
    if inventory.get('boot_sectors', bfs4.BOOT_SECTORS) != bfs4.BOOT_SECTORS:
        p.error('stage an ATA image before converting it to USB')
    before = package.audit.digest(base)
    if inventory.get('image_sha256_after') != before or not inventory.get('source_unchanged'):
        p.error('installed inventory does not identify this unchanged source image')
    config = json.loads((HERE.parent / 'versions/classic-profiles.json').read_text(encoding='utf-8'))
    selected = package.resolve(config, config['profiles'][a.profile] + a.with_component)
    _, removed = package.select_records(inventory, selected)
    boot = None
    if a.kernel_dir:
        with base.open('rb') as stream:
            boot = expected_boot(stream.read(BOOT_BYTES), a.kernel_dir)
    out.mkdir(parents=True)
    (out / 'INCOMPLETE').write_text('Do not use until staging and checks finish.\n')
    image = out / 'test.img'
    shutil.copyfile(base, image)
    editor = Editor(image)
    try:
        with (out / 'removal.log').open('w') as log, contextlib.redirect_stdout(log):
            for record in removed:
                path = record['path']
                if hashlib.sha256(editor.contents(path)).hexdigest() != record['sha256']:
                    raise ValueError('copied content differs from inventory: ' + path)
                editor.remove(path)
        editor.finish()
    finally:
        editor.fd.close()
    if boot is not None:
        with image.open('r+b') as stream:
            stream.write(boot)
            stream.seek(0)
            if stream.read(BOOT_BYTES) != boot:
                raise ValueError('installed boot area differs from the validated payload')
    bfs4.check(image)
    after = package.audit.digest(base)
    report = {'profile': a.profile, 'components': sorted(selected),
              'status': 'candidate staged; guest not tested', 'removed_files': len(removed),
              'removed_logical_bytes': sum(f['bytes'] for f in removed),
              'base_sha256_before': before, 'base_sha256_after': after,
              'source_unchanged': before == after, 'candidate_sha256': package.audit.digest(image),
              'raw_image_bytes': image.stat().st_size,
              'boot_area_sha256': hashlib.sha256(boot).hexdigest() if boot else None,
              'note': config['note'], 'removed_paths': [f['path'] for f in removed]}
    (out / 'artifacts.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if before != after:
        raise ValueError('source image changed during staging')
    (out / 'INCOMPLETE').unlink()
    print(json.dumps({k: v for k, v in report.items() if k != 'removed_paths'}))


if __name__ == '__main__':
    main()
