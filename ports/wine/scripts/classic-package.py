#!/usr/bin/env python3
"""Package Wine profiles with a guard against removing statically imported DLLs."""
import argparse
import importlib.util
import json
from pathlib import Path, PurePosixPath
import re
import shutil

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('classic_audit', HERE / 'classic-audit.py')
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)

ADDONS = ('sdk', 'manuals', 'd3dx9', 'modern-d3dx')
RUNTIME_ADDONS = {'d3dx9', 'modern-d3dx'}


def module_name(path):
    name = PurePosixPath(path).name.casefold()
    return name.removesuffix('.so') if name.endswith('.dll.so') else name


def component(path):
    name = path.lower()
    if (name.startswith('opt/wine/include/') or
        (name.startswith('opt/wine/lib/wine/') and name.endswith('.a')) or
        name.startswith('opt/wine/share/aclocal/') or
        name in {'opt/wine/bin/' + tool for tool in
                 ('winegcc', 'wineg++', 'winecpp', 'winebuild', 'winedump', 'winemaker')}):
        return 'sdk'
    if name.startswith('opt/wine/share/man/'):
        return 'manuals'
    module_folders = ('opt/wine/lib/wine/i386-unix/', 'opt/wine/lib/wine/i386-windows/',
                      'winegate/prefix/drive_c/windows/system32/', 'system/wine/windows/system32/')
    if any(name.startswith(folder) and '/' not in name[len(folder):] for folder in module_folders):
        module = module_name(name)
        if re.fullmatch(r'd3dx9_\d+\.dll', module):
            return 'd3dx9'
        if re.fullmatch(r'(d3dx(?:10|11)_\d+|d3d12(?:core)?)\.dll', module):
            return 'modern-d3dx'
    return 'runtime'


def select_records(inventory, selected):
    retained, removed = [], []
    for row in inventory['files']:
        (retained if component(row['path'].lstrip('/')) in selected else removed).append(row)
    omitted_modules = {module_name(row['path']) for row in removed
                       if component(row['path'].lstrip('/')) in RUNTIME_ADDONS}
    if omitted_modules:
        if not inventory.get('wine_builtin_imports_scanned'):
            raise ValueError('regenerate inventory with Wine ELF builtin imports before selecting runtime components')
        if any('parse_error' in row for row in inventory['files']):
            raise ValueError('resolve binary parsing errors before selecting runtime components')
        for row in retained:
            binary = row.get('binary') or {}
            win32 = binary.get('wine_builtin', binary)
            imported = set(win32.get('imports', [])) | set(win32.get('delay_imports', []))
            imported.update(audit.forwarder_modules(win32))
            imported.update(module_name(name) for name in binary.get('needed', []))
            missing = imported & omitted_modules
            if missing:
                raise ValueError(f'{row["path"]} statically imports omitted modules: {", ".join(sorted(missing))}')
    return retained, removed


def resolve(config, selected):
    result, visiting = set(), set()
    def visit(name):
        if name in visiting:
            raise ValueError('component dependency cycle: ' + name)
        if name in result:
            return
        if name not in config['components']:
            raise ValueError('unknown component: ' + name)
        visiting.add(name)
        for required in config['components'][name]['requires']:
            visit(required)
        visiting.remove(name)
        result.add(name)
    for name in selected:
        visit(name)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--package', type=Path, required=True, help='original directory containing rootfs and licenses')
    p.add_argument('--audit', type=Path, required=True)
    p.add_argument('--profile', choices=('core', 'classic', 'full'), required=True)
    p.add_argument('--with-component', action='append', default=[], choices=ADDONS)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--plan-only', action='store_true')
    a = p.parse_args()
    package = a.package.resolve(strict=True)
    root = package / 'rootfs'
    out = a.out.resolve()
    if out.exists() or package == out or package in out.parents or out in package.parents:
        p.error('use a new output outside the original package')
    if not (package / 'licenses').is_dir():
        p.error('source licenses are required')
    config = json.loads((HERE.parent / 'versions/classic-profiles.json').read_text(encoding='utf-8'))
    baseline = json.loads(a.audit.read_text(encoding='utf-8'))
    if baseline.get('schema') != 1:
        p.error('unsupported audit schema')
    selected = resolve(config, config['profiles'][a.profile] + a.with_component)
    known = {f['path'] for f in baseline['files']}
    actual = {x.relative_to(root).as_posix() for x in root.rglob('*') if x.is_file() or x.is_symlink()}
    if known != actual:
        p.error('source file set differs from audit; create a fresh audit')
    chosen, _ = select_records(baseline, selected)
    report = {'schema': 1, 'profile': a.profile, 'components': sorted(selected),
              'status': 'plan-only' if a.plan_only else 'packaged; guest not tested',
              'runtime_policy': config['note'], 'source_audit_sha256': audit.digest(a.audit),
              'logical_bytes': sum(f.get('bytes', 0) for f in chosen),
              'original_logical_bytes': baseline['logical_bytes'],
              'files': chosen}
    out.mkdir(parents=True)
    if not a.plan_only:
        (out / 'INCOMPLETE').write_text('Packaging in progress. Do not install.\n')
        for record in chosen:
            relative = Path(record['path'])
            if relative.is_absolute() or '..' in relative.parts:
                raise ValueError('unsafe audit path')
            source = root / relative
            dest = out / 'rootfs' / relative
            dest.parent.mkdir(parents=True, exist_ok=True)
            if 'symlink' in record:
                if not source.is_symlink() or str(source.readlink()) != record['symlink']:
                    raise ValueError('symlink differs from audit: ' + str(source))
                dest.symlink_to(source.readlink())
            else:
                if source.is_symlink():
                    raise ValueError('file changed to symlink: ' + str(source))
                shutil.copy2(source, dest)
                if audit.digest(dest) != record['sha256']:
                    raise ValueError('content differs from audit: ' + str(source))
        shutil.copytree(package / 'licenses', out / 'licenses', symlinks=True)
        if (package / 'build').exists():
            shutil.copytree(package / 'build', out / 'build', symlinks=True)
    (out / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if not a.plan_only:
        (out / 'INCOMPLETE').unlink()
    print(json.dumps({k: v for k, v in report.items() if k != 'files'}))


if __name__ == '__main__':
    main()
