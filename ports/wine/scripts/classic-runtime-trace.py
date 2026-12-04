#!/usr/bin/env python3
"""Join Wine's loader and SCM observations with an installed-image inventory."""
import argparse
from collections import defaultdict
from importlib.util import module_from_spec, spec_from_file_location
import json
from pathlib import Path
import re


LOAD = re.compile(r'^(\w+):trace:loaddll:\w+ Loaded L"([^"]+)" .*: (\w+)')
START = re.compile(r'^\w+:trace:service:process_send_start_message .*? L"([^"]+)"')
FAILED_AUTO = re.compile(r'^\w+:fixme:service:scmdatabase_autostart_services Auto-start service L"([^"]+)" failed to start: (\d+)')
spec = spec_from_file_location('classic_audit', Path(__file__).with_name('classic-audit.py'))
audit = module_from_spec(spec)
spec.loader.exec_module(audit)


def summarize(log, inventory):
    observed = defaultdict(list)
    starts = []
    failed = []
    first_surface = None
    for line_number, line in enumerate(log.splitlines(), 1):
        if match := LOAD.match(line):
            thread, path, kind = match.groups()
            name = path.rsplit('\\', 1)[-1].casefold()
            observed[name].append({'tid': thread, 'line': line_number, 'kind': kind})
        if match := START.match(line):
            starts.append({'service': match[1], 'line': line_number})
        if match := FAILED_AUTO.match(line):
            failed.append({'service': match[1], 'error': int(match[2]), 'line': line_number})
        if '[WINE:TIME] first-surface' in line and first_surface is None:
            first_surface = line_number

    installed = defaultdict(list)
    imported_by = defaultdict(set)
    forwarded_by = defaultdict(set)
    for record in inventory['files']:
        name = record['path'].rsplit('/', 1)[-1].casefold().removesuffix('.so')
        installed[name].append(record)
        binary = record.get('binary') or {}
        for format_info in (binary, binary.get('wine_builtin', {})):
            for dependency in set(format_info.get('imports', []) + format_info.get('delay_imports', [])):
                imported_by[dependency.casefold()].add(record['path'])
            for dependency in audit.forwarder_modules(format_info):
                forwarded_by[dependency].add(record['path'])

    return {
        'scope': 'observed Windows module loads and service start requests in this trace',
        'first_surface_line': first_surface,
        'pe_export_forwarders_scanned': inventory.get('pe_export_forwarders_scanned', False),
        'service_start_requests': starts,
        'failed_auto_starts': failed,
        'modules': {
            name: {
                'loads': observed.get(name, []),
                'installed_logical_bytes': sum(item['bytes'] for item in installed[name]),
                'installed_paths': [item['path'] for item in installed[name]],
                'static_importers': sorted(imported_by[name]),
                'static_forwarders': sorted(forwarded_by[name]),
            }
            for name in sorted(set(observed) | {name for name in installed if name.endswith(('.dll', '.exe', '.sys'))})
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log', type=Path, required=True)
    parser.add_argument('--inventory', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    report = summarize(args.log.read_text(encoding='utf-8', errors='replace'),
                       json.loads(args.inventory.read_text(encoding='utf-8')))
    with args.out.open('x', encoding='utf-8') as stream:
        json.dump(report, stream, indent=2)
        stream.write('\n')


if __name__ == '__main__':
    main()
