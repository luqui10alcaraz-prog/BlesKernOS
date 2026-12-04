#!/usr/bin/env python3
"""Check path audit encodings, chunk boundaries and symlink handling."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp) / 'tree'
    root.mkdir()
    (root / 'split').write_bytes(b'x' * (1024 * 1024 - 3) + b'/home/test/build')
    (root / 'wide').write_bytes('/home/test/build'.encode('utf-16le'))
    (root / 'clean').write_bytes(b'no match')
    (root / 'link').symlink_to('clean')
    out = Path(tmp) / 'audit.json'
    subprocess.run([sys.executable, str(ROOT / 'tools/audit_wine_build_paths.py'),
                    '--root', str(root), '--needle', '/home/test/build',
                    '--output', str(out)], check=True)
    report = json.loads(out.read_text())
    assert report['files_scanned'] == 3
    assert {row['path'] for row in report['matches']} == {'split', 'wide'}
    assert report['symlinks'] == [{'path': 'link', 'target': 'clean'}]
    assert subprocess.run([sys.executable, str(ROOT / 'tools/audit_wine_build_paths.py'),
                           '--root', str(root), '--needle', '/home/test/build',
                           '--output', str(out)], capture_output=True).returncode != 0
print('PASS targeted Wine build-path scan')
