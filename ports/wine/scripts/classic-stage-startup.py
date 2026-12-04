#!/usr/bin/env python3
"""Overlay audited Wine startup modules, diagnostics or wineserver on a disposable BFS4 image."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

from importlib.util import module_from_spec, spec_from_file_location
from startup_phase_diagnostics import PHASE_BUILD, PHASE_MODULES, check_phase_imports, copy_runpath

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / 'tools'))
import bfs4
from bfs4_update import Editor

spec = spec_from_file_location('classic_audit', HERE / 'classic-audit.py')
audit = module_from_spec(spec)
spec.loader.exec_module(audit)

MODULES = ('services', 'wineboot')
PREFIX = '/WINEGATE/prefix'
PREPARED_MARKER = 'bles-prepared-profile-v1'


def prepare_prefix(editor):
    """Stage the tested service configuration on the disposable copy."""
    editor.find(f'{PREFIX}/.bles-prefix-ready-v1')
    if editor.contents(f'{PREFIX}/.update-timestamp') != b'disable\n':
        raise ValueError('prepared startup requires an initialized BlesKernOS prefix')

    spec = spec_from_file_location('classic_stage_built_runtime', HERE / 'classic-stage-built-runtime.py')
    runtime = module_from_spec(spec)
    spec.loader.exec_module(runtime)
    path = f'{PREFIX}/system.reg'
    registry, eventlog_start = runtime.eventlog_demand_registry(editor.contents(path))
    current = runtime.registry_dword(registry, rb'System\\Select', b'Current')
    control_set = f'ControlSet{int(current[1], 16):03d}'.encode('ascii')
    key = rb'System\\' + control_set + rb'\\Services\\winebus'
    section = re.search(rb'^\[' + re.escape(key) + rb'\][^\r\n]*\r?\n(.*?)(?=^\[|\Z)',
                        registry, re.IGNORECASE | re.MULTILINE | re.DOTALL)
    image_path = rb'"ImagePath"=str(2):"C:\\windows\\system32\\drivers\\winebus.sys"'
    service_type = runtime.registry_dword(registry, key, b'Type')
    if not section or image_path not in section[1] or not service_type or int(service_type[1], 16) != 1:
        raise ValueError('prepared startup requires the stock WineBus driver')
    old_group = b'"Group"="WinePlugPlay"'
    shared_group = b'"Group"="System Bus Extender"'
    if section[1].count(old_group) == 1:
        registry = registry[:section.start(1)] + section[1].replace(old_group, shared_group) + registry[section.end(1):]
    elif section[1].count(shared_group) != 1:
        raise ValueError('prepared startup requires the stock or already shared WineBus group')

    editor.update(path, registry)
    editor.update(f'{PREFIX}/.{PREPARED_MARKER}', f'{PREPARED_MARKER}\n'.encode('ascii'))
    return {'control_set': control_set.decode('ascii'), 'eventlog_start': eventlog_start,
            'winebus_group': 'System Bus Extender', 'marker': PREPARED_MARKER}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--prepared-startup', action='store_true',
                        help='use the experimental prepared-prefix configuration on the staged copy')
    args = parser.parse_args()
    base = args.base.resolve(strict=True)
    out = args.out.resolve()
    build = args.build.resolve(strict=True)
    manifest = json.loads((build / 'manifest.json').read_text(encoding='utf-8'))
    server = manifest.get('build') == 'wineserver completed'
    phase_diagnostics = manifest.get('build') == PHASE_BUILD
    if args.prepared_startup and (server or phase_diagnostics or manifest.get('profile') != 'classic' or
                                  not manifest.get('prepared_startup')):
        parser.error('--prepared-startup requires Classic startup modules built with --prepared-startup')
    if server:
        hashes = {'server/wineserver': manifest['wineserver_sha256']}
    elif phase_diagnostics:
        hashes = manifest.get('startup_modules', {})
        if manifest.get('profile') != 'classic' or set(hashes) != set(PHASE_MODULES):
            parser.error('use a completed Classic --startup-phase-diagnostics build')
    else:
        hashes = manifest.get('startup_modules', {})
        expected = {f'programs/{name}/{name}.exe.so' for name in MODULES}
        if manifest.get('build') != 'startup modules completed' or set(hashes) != expected:
            parser.error('use a completed --startup-modules-only, --startup-phase-diagnostics or --wineserver-only build')
    before = audit.digest(base)
    out.mkdir(parents=True)
    incomplete = out / 'INCOMPLETE'
    incomplete.touch()
    image = out / 'test.img'
    shutil.copyfile(base, image)
    changes = []
    editor = Editor(image)
    try:
        for source, expected_sha256 in sorted(hashes.items()):
            module = build / 'obj' / source
            if audit.digest(module) != expected_sha256:
                raise ValueError(f'build hash mismatch: {source}')
            if server:
                installed_server = out / 'wineserver'
                shutil.copyfile(module, installed_server)
                subprocess.run(['patchelf', '--set-interpreter', '/WINEGATE/lib/ld-linux.so.2',
                                '--add-rpath', '/WINEGATE/lib', installed_server], check=True)
                module = installed_server
                destination = '/OPT/WINE/BIN/WINESERVER'
            else:
                destination = '/OPT/WINE/LIB/WINE/I386-UNIX/' + module.name.upper()
            previous = editor.contents(destination)
            candidate = copy_runpath(module, previous) if phase_diagnostics else module.read_bytes()
            old, new = map(audit.binary_info, (previous, candidate))
            if not all(info and info.get('format') == 'ELF32' and info.get('machine') == 3
                       for info in (old, new)):
                raise ValueError(f'missing Wine i386 ELF: {source}')
            for key in ('needed', 'interpreter'):
                if old.get(key) != new.get(key):
                    raise ValueError(f'ELF dependency change in {source}: {key}')
            if phase_diagnostics:
                check_phase_imports(source, old.get('wine_builtin'), new.get('wine_builtin'))
            elif not server:
                if not all(info.get('wine_builtin') for info in (old, new)):
                    raise ValueError(f'missing Wine builtin: {source}')
                for key in ('imports', 'delay_imports', 'forwarders'):
                    if old['wine_builtin'][key] != new['wine_builtin'][key]:
                        raise ValueError(f'Windows dependency change in {source}: {key}')
            editor.update(destination, candidate)
            changes.append({'path': destination, 'sha256': hashlib.sha256(candidate).hexdigest(),
                            'build_sha256': expected_sha256,
                            'previous_bytes': len(previous), 'bytes': len(candidate)})
        prepared = prepare_prefix(editor) if args.prepared_startup else None
        editor.finish()
    finally:
        editor.fd.close()
    bfs4.check(image)
    if audit.digest(base) != before:
        raise ValueError('source image changed during staging')
    report = {'profile': manifest['profile'], 'base_sha256': before,
              'image_sha256': audit.digest(image), 'modules': changes,
              'logical_bytes_delta': sum(row['bytes'] - row['previous_bytes'] for row in changes)}
    if prepared is not None:
        report['prepared_startup'] = prepared
    if phase_diagnostics:
        report['startup_phase_diagnostics'] = True
    (out / 'artifacts.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    shutil.copyfile(build / 'manifest.json', out / 'build-manifest.json')
    incomplete.unlink()
    print(json.dumps(report))


if __name__ == '__main__':
    main()
