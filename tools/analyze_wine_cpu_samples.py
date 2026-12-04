#!/usr/bin/env python3
"""Summarize sampled QEMU EIPs against a matching `nm -n -S` kernel listing."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--result', type=Path, required=True)
    p.add_argument('--symbols', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    a = p.parse_args()
    symbols = []
    pattern = re.compile(r'^([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([tT])\s+(\S+)')
    for line in a.symbols.read_text(encoding='utf-8-sig').splitlines():
        if m := pattern.match(line):
            start, size = int(m[1], 16), int(m[2], 16)
            if size:
                symbols.append((start, start + size, m[4]))
    if not symbols:
        p.error('no sized text symbols found; use nm -n -S on the exact kernel ELF')
    result = json.loads(a.result.read_text(encoding='utf-8'))
    samples = result.get('cpu_register_samples', [])
    if not samples:
        p.error('no CPU register samples in result')
    counts = Counter()
    for sample in samples:
        eip = sample.get('eip')
        if eip is None:
            counts['unparsed'] += 1
            continue
        matches = [(end-start, name) for start, end, name in symbols if start <= eip < end]
        counts[min(matches)[1] if matches else 'outside_sized_kernel_text'] += 1
    report = {'scope': 'QMP EIP samples; not cycle counts, physical measurements, or proof of causality',
              'samples': len(samples), 'sampling_errors': result.get('cpu_sampling_errors', []),
              'counts': dict(counts.most_common())}
    with a.out.open('x', encoding='utf-8') as stream:
        json.dump(report, stream, indent=2)
        stream.write('\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
