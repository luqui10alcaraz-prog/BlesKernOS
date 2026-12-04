#!/usr/bin/env python3
"""Find specified build-path byte strings in a stopped Wine package tree.

This is a targeted scan, not a general privacy certification. Symlinks are
reported but never followed, and matching contents are not copied to output.
"""
import argparse
import json
from pathlib import Path


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--root', type=Path, required=True)
    p.add_argument('--needle', action='append', required=True,
                   help='path fragment to search as UTF-8 and UTF-16LE')
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    root = a.root.resolve(strict=True)
    if not root.is_dir() or not all(a.needle):
        p.error('root must be a directory and needles must be nonempty')
    patterns = [(i, encoding, text.encode(encoding))
                for i, text in enumerate(a.needle)
                for encoding in ('utf-8', 'utf-16le')]
    overlap = max(len(pattern) for _, _, pattern in patterns) - 1
    matches, symlinks, count = [], [], 0
    for path in sorted(root.rglob('*')):
        relative = path.relative_to(root).as_posix()
        if path.is_symlink():
            symlinks.append({'path': relative, 'target': str(path.readlink())})
            continue
        if not path.is_file():
            continue
        count += 1
        hits, tail = set(), b''
        with path.open('rb') as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b''):
                window = tail + chunk
                hits.update((i, encoding) for i, encoding, pattern in patterns
                            if pattern in window)
                tail = window[-overlap:] if overlap else b''
        if hits:
            matches.append({'path': relative, 'patterns': [
                {'needle_index': i, 'encoding': encoding}
                for i, encoding in sorted(hits)]})
    report = {'scope': 'specified byte strings in regular files; not a privacy certification',
              'files_scanned': count, 'needle_count': len(a.needle),
              'files_with_matches': len(matches), 'matches': matches,
              'symlinks': symlinks}
    a.output.parent.mkdir(parents=True, exist_ok=True)
    if a.output.exists():
        p.error('output must be new')
    a.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('files_scanned', 'files_with_matches', 'scope')}))


if __name__ == '__main__':
    main()
