#!/usr/bin/env python3
"""Summarize sampled guest observations; never infer compatibility from a window."""
import argparse
import hashlib
import json
from pathlib import Path
import re


def summarize(log):
    global_samples, processes, counts = [], [], []
    thread_cpu_samples = []
    for line in log.splitlines():
        m = re.match(r'\[WINEMEM\] stage=(\S+) (.*)', line)
        if m:
            fields = {k: int(v) for k, v in re.findall(r'(\w+)=(-?\d+)', m[2])}
            if fields.get('status') != 0:
                continue
            row = {'stage': m[1], **fields}
            if row.get('pid') == 0:
                row['physical_pages_bytes'] = (row['heap_pages'] + row['vm_pages']) * 4096
                global_samples.append(row)
            else:
                processes.append(row)
        m = re.match(r'\[CLASSIC:COUNT\] stage=(\S+) (.*)', line)
        if m:
            counts.append({'stage': m[1], **{k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', m[2])}})
        m = re.fullmatch(r'\[CLASSIC:THREAD\] stage=(\S+) tid=(\d+) pid=(\d+) name=(.*?) cpu_ticks=(\d+)', line)
        if m:
            thread_cpu_samples.append({'stage': m[1], 'tid': int(m[2]), 'pid': int(m[3]),
                                       'name': m[4], 'cpu_ticks': int(m[5])})
    baseline = next((x for x in global_samples if x['stage'] == 'baseline'), None)
    for sample in global_samples:
        sample['physical_increment_bytes'] = sample['physical_pages_bytes'] - baseline['physical_pages_bytes'] if baseline else None
    surfaces = [{'ms_from_launcher_start': int(ms), 'title': title} for ms, title in
                re.findall(r'\[WINE:TIME\] first-surface ms=(\d+) title=([^\r\n]*)', log)]
    return {'schema': 1, 'baseline_observed': baseline is not None,
            'fixture_complete': '[CLASSIC] DONE' in log,
            'launch_accepted': '[CLASSIC] launch=1' in log,
            'application_failure_observed': '[WINE] application failed' in log,
            'first_surfaces': surfaces, 'global_samples': global_samples,
            'process_samples': processes, 'process_thread_counts': counts,
            'thread_cpu_samples': thread_cpu_samples,
            'sampled_max_physical_bytes': max((x['physical_pages_bytes'] for x in global_samples), default=None),
            'functional_response': None, 'exact_peak': None, 'private_shared_physical_split': None,
            'cold_warm_comparison': None, 'release_after_close': None,
            'notes': ['Physical counts are global heap plus frame pages; do not add system_bytes to them.',
                      'RSS may count shared pages in multiple processes; do not sum RSS.',
                      'virtual/committed counters cover mmap/brk and do not fully cover ELF mappings.',
                      'CPU ticks are cumulative for sampled live threads. Exited threads may be absent.',
                      'Samples every five guest seconds plus probe overhead are not an absolute peak.',
                      'A first surface is not proof of input, save operations, graphics correctness or stability.']}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--run', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    if a.output.exists():
        p.error('use a new output file')
    source = a.run / 'boot.log'
    raw = source.read_bytes()
    result = summarize(raw.decode(errors='replace'))
    result['serial_sha256'] = hashlib.sha256(raw).hexdigest()
    result['run'] = json.loads((a.run / 'result.json').read_text(encoding='utf-8'))
    result['run'].pop('observations', None)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: result[k] for k in ('fixture_complete', 'application_failure_observed', 'first_surfaces', 'sampled_max_physical_bytes')}))


if __name__ == '__main__':
    main()
