#!/usr/bin/env python3
"""Read-only inventory of Wine actually installed on a stopped BFS4 disk.

Preserves pathname case and symlink content. Does not follow links or mount the
filesystem. Unlike the package audit, reports allocated data extent bytes too.
"""
import argparse
from collections import Counter
import importlib.util
import json
from pathlib import Path, PurePosixPath
import struct
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import bfs4 as bfs

spec = importlib.util.spec_from_file_location('classic_audit', HERE / 'classic-audit.py')
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--boot-sectors', type=int, default=bfs.BOOT_SECTORS,
                   help='BFS4 offset: 4096 for ATA, 6144 for the generated USB disk')
    a = p.parse_args()
    image = a.image.resolve(strict=True)
    if a.output.exists():
        p.error('use a new output file')
    before = audit.digest(image)
    bfs.check(image, a.boot_sectors)
    files, groups = [], Counter()
    start = a.boot_sectors * 512
    with image.open('rb') as stream:
        def read(block, size):
            stream.seek(start + block * bfs.BLOCK)
            data = stream.read(size)
            if len(data) != size:
                raise ValueError('truncated filesystem')
            return data
        superblock = struct.unpack(bfs.SUPER_FORMAT, read(0, struct.calcsize(bfs.SUPER_FORMAT)))
        imap = read(superblock[7], superblock[8] * bfs.BLOCK)
        table = read(superblock[9], superblock[10] * bfs.BLOCK)
        nodes = {i: struct.unpack_from(bfs.INODE_FORMAT, table, i * bfs.INODE_SIZE)
                 for i in range(1, superblock[11]) if bfs.bit_get(imap, i)}
        paths = {1: PurePosixPath('/')}
        pending = set(nodes) - {1}
        while pending:
            ready = [i for i in sorted(pending) if nodes[i][1] in paths]
            if not ready:
                raise ValueError('orphaned/cyclic filesystem paths')
            for number in ready:
                inode = nodes[number]
                name = inode[27].split(b'\0', 1)[0].decode('utf-8')
                if name in ('', '.', '..') or '/' in name or '\\' in name:
                    raise ValueError('invalid path component')
                path = paths[inode[1]] / name
                paths[number] = path
                pending.remove(number)
                normalized = str(path).casefold()
                prefixes = ('/opt/wine/', '/winegate/', '/system/wine/')
                standalone = ('/system/programs/wine.bex', '/system/control/wine.cpl')
                if not normalized.startswith(prefixes) and normalized not in standalone:
                    continue
                kind = inode[3] & 0o170000
                if kind == bfs.MODE_DIR:
                    continue
                extents = [tuple(inode[10+i*2:12+i*2]) for i in range(min(inode[9], 8))]
                if inode[9] > 8:
                    indirect = read(inode[26], bfs.BLOCK)
                    extents.extend(struct.unpack_from('<II', indirect, (i-8)*8) for i in range(8, inode[9]))
                content = b''.join(read(block, count*bfs.BLOCK) for block, count in extents)[:inode[2]]
                if len(content) != inode[2]:
                    raise ValueError('incomplete inode content')
                row = {'path': str(path), 'bytes': inode[2], 'mode': oct(inode[3]),
                       'sha256': __import__('hashlib').sha256(content).hexdigest(),
                       'allocated_data_bytes': sum(count for _, count in extents)*bfs.BLOCK,
                       'indirect_metadata_bytes': bfs.BLOCK if inode[26] else 0}
                if kind == bfs.MODE_LINK:
                    row['symlink'] = content.decode('utf-8')
                else:
                    try:
                        row['binary'] = audit.binary_info(content)
                    except (ValueError, struct.error, StopIteration, IndexError) as error:
                        row['parse_error'] = str(error) or type(error).__name__
                files.append(row)
                groups['/'.join(str(path).split('/')[:3])] += inode[2]
    after = audit.digest(image)
    report = {'schema': 1, 'wine_builtin_imports_scanned': True, 'pe_export_forwarders_scanned': True,
              'boot_sectors': a.boot_sectors, 'scope': 'installed /OPT/WINE, /WINEGATE, /SYSTEM/WINE and native Wine program/control panel',
              'image_sha256_before': before, 'image_sha256_after': after,
              'source_unchanged': before == after, 'files': sorted(files, key=lambda x: x['path']),
              'logical_bytes': sum(x['bytes'] for x in files),
              'allocated_data_bytes': sum(x['allocated_data_bytes'] for x in files),
              'groups': dict(sorted(groups.items()))}
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: v for k, v in report.items() if k != 'files'}))
    if before != after:
        raise RuntimeError('source image changed during inventory')


if __name__ == '__main__':
    main()
