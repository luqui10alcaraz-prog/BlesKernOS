#!/usr/bin/env python3
"""Install a compiled Wine profile on a disposable copy of an ATA image."""
import argparse
from contextlib import redirect_stdout
from importlib.util import module_from_spec, spec_from_file_location
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / 'tools'))
import bfs4
from bfs4_update import Editor
from lbs_kernel import install_kernel

spec = spec_from_file_location('classic_package', HERE / 'classic-package.py')
package = module_from_spec(spec)
spec.loader.exec_module(package)
audit = package.audit


def registry_dword(data, key, name):
    section = re.search(rb'^\[' + re.escape(key) + rb'\][^\r\n]*\r?\n(.*?)(?=^\[|\Z)',
                        data, re.IGNORECASE | re.MULTILINE | re.DOTALL)
    if not section:
        return None
    value = re.compile(rb'^"' + re.escape(name) + rb'"=dword:([0-9a-f]{8})\r?$',
                       re.IGNORECASE | re.MULTILINE)
    return value.search(data, section.start(1), section.end(1))


def eventlog_demand_registry(data):
    current = registry_dword(data, rb'System\\Select', b'Current')
    if not current:
        raise ValueError('the existing prefix has no current control set')
    control_set = f'ControlSet{int(current[1], 16):03d}'.encode('ascii')
    service = rb'System\\' + control_set + rb'\\Services\\EventLog'
    start = registry_dword(data, service, b'Start')
    if not start:
        raise ValueError('the existing prefix has no EventLog start configuration')
    if int(start[1], 16) != 2:
        return data, int(start[1], 16)
    return data[:start.start(1)] + b'00000003' + data[start.end(1):], 3


def stage_files(root, inventory, profile, disabled):
    config = json.loads((HERE.parent / 'versions/classic-profiles.json').read_text(encoding='utf-8'))
    selected = package.resolve(config, config['profiles'][profile])
    retained, _ = package.select_records(inventory, selected)
    omitted = {name if '.' in name else name + '.dll' for name in disabled}
    if 'winebth.sys' in omitted:
        omitted.add('winebth.so')
    names = {Path(record['path']).name.casefold() for record in inventory['files']
             if record['path'].startswith('opt/wine/')}
    if names & (omitted | {name + '.so' for name in omitted}):
        raise ValueError('a disabled module remains in the installed package')

    files = {}
    for record in retained:
        relative = record['path']
        if not relative.startswith(('opt/wine/', 'WINEGATE/lib/')):
            continue
        if 'parse_error' in record:
            raise ValueError(f'cannot audit {relative}: {record["parse_error"]}')
        source = (root / relative).resolve(strict=True)
        if not source.is_relative_to(root) or not source.is_file():
            raise ValueError(f'package link must resolve to a file within rootfs: {relative}')
        path = '/' + relative.upper()
        if path in files:
            raise ValueError(f'case collision in Wine package: {relative}')
        binary = record.get('binary') or {}
        win32 = binary.get('wine_builtin', binary)
        dependencies = set(win32.get('imports', [])) | set(win32.get('delay_imports', []))
        dependencies.update(audit.forwarder_modules(win32))
        dependencies.update(binary.get('needed', []))
        if dependencies & omitted:
            raise ValueError(f'{relative} depends on a disabled module: {sorted(dependencies & omitted)}')
        files[path] = source

    if not {'/OPT/WINE/BIN/WINE', '/OPT/WINE/BIN/WINEBOOT', '/OPT/WINE/BIN/WINESERVER',
            '/OPT/WINE/SHARE/WINE/WINE.INF', '/WINEGATE/LIB/LD-LINUX.SO.2',
            '/WINEGATE/LIB/LIBC.SO.6'} <= files.keys():
        raise ValueError('Wine package lacks the loader, wineboot, server, INF or glibc runtime')
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--profile', choices=('full', 'core', 'classic'), help='require the package to match this build profile')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--kernel-dir', type=Path, help='install a frozen stage 2 and matching kernel')
    parser.add_argument('--eventlog-demand', action='store_true',
                        help='switch an existing auto-start EventLog to demand start for Classic or Core')
    parser.add_argument('--source-date-epoch', type=int, default=os.environ.get('SOURCE_DATE_EPOCH'),
                        help='fixed UTC timestamp in seconds for staged BFS4 files')
    args = parser.parse_args()
    if args.source_date_epoch is not None and not 0 <= args.source_date_epoch < 2**64:
        parser.error('source date epoch must be an unsigned 64-bit Unix timestamp')
    base = args.base.resolve(strict=True)
    source_package = args.package.resolve(strict=True)
    root = (source_package / 'rootfs').resolve(strict=True)
    out = args.out.resolve()
    if out == source_package or source_package in out.parents:
        parser.error('use a new output directory outside the input package')
    manifest = json.loads((source_package / 'manifest.json').read_text(encoding='utf-8'))
    build = manifest['wine']
    profile = build.get('profile')
    disabled = build.get('disabled_modules', [])
    if profile not in ('full', 'core', 'classic'):
        parser.error('use a package-wine output from a completed Full, Core or Classic build')
    if (profile == 'full' and disabled) or (profile != 'full' and 'winebth.sys' not in disabled):
        parser.error('disabled modules do not match the recorded build profile')
    if args.profile is not None and args.profile != profile:
        parser.error(f'package profile is {profile}, expected {args.profile}')
    if args.eventlog_demand and profile == 'full':
        parser.error('--eventlog-demand requires a Classic or Core package')
    inventory = audit.audit(root)
    files = stage_files(root, inventory, profile, disabled)
    hashes = json.loads((source_package / 'sha256.json').read_text(encoding='utf-8'))
    for notice in sorted((source_package / 'licenses').iterdir()):
        path = '/DOCS/WINE/' + notice.name.upper()
        if not notice.is_file() or notice.is_symlink() or path in files:
            raise ValueError(f'invalid or duplicate package notice: {notice}')
        files[path] = notice
    before = audit.digest(base)
    out.mkdir(parents=True)
    incomplete = out / 'INCOMPLETE'
    incomplete.touch()
    image = out / 'test.img'
    shutil.copyfile(base, image)
    installed = {}
    editor = Editor(image, timestamp=args.source_date_epoch)
    eventlog_start = None
    try:
        with (out / 'install.log').open('w', encoding='utf-8') as log, redirect_stdout(log):
            if args.eventlog_demand:
                registry_path = '/WINEGATE/prefix/system.reg'
                previous = editor.contents(registry_path)
                registry, eventlog_start = eventlog_demand_registry(previous)
                if registry != previous:
                    editor.update(registry_path, registry)
            # The base supplies the native launcher, TinyX and its BlesKernOS GL shim.
            # Refresh all of /OPT/WINE together, including the loader and its data.
            editor.remove('/OPT/WINE')
            for path, source in files.items():
                if path == '/WINEGATE/LIB/LIBGL.SO.1':
                    editor.find(path)
                    continue
                data = source.read_bytes()
                sha = hashlib.sha256(data).hexdigest()
                if hashes.get(source.relative_to(source_package).as_posix()) != sha:
                    raise ValueError(f'package hash mismatch: {source}')
                editor.mkdir(str(Path(path).parent))
                editor.update(path, data)
                installed[path] = {'sha256': sha, 'bytes': len(data)}
        editor.finish()
    finally:
        editor.fd.close()
    if args.kernel_dir:
        install_kernel(image, args.kernel_dir)
    bfs4.check(image)
    if audit.digest(base) != before:
        raise ValueError('source image changed during staging')
    report = {'profile': profile, 'base_sha256': before, 'image_sha256': audit.digest(image),
              'kernel_sha256': audit.digest(args.kernel_dir / 'kernel.bin') if args.kernel_dir else None,
              'disabled_modules': disabled, 'prefix': 'preinitialized from base image',
              'source_date_epoch': args.source_date_epoch,
              'existing_prefix_eventlog_start': eventlog_start,
              'wine_tree_logical_bytes': sum(row['bytes'] for path, row in installed.items()
                                             if path.startswith('/OPT/WINE/')),
              'logical_bytes': sum(row['bytes'] for row in installed.values()),
              'files': installed}
    (out / 'artifacts.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    incomplete.unlink()
    print(json.dumps({key: value for key, value in report.items() if key != 'files'}))


if __name__ == '__main__':
    main()
