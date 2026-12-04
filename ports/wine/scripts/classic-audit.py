#!/usr/bin/env python3
"""Read-only, host-independent inventory of an installed Wine rootfs.

Byte counts describe logical file sizes, never RAM or allocated disk blocks.
PE imports and ELF DT_NEEDED are lower bounds: dlopen/LoadLibrary still need
guest traces. No DLL is removed by this tool.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import struct


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def binary_info(data):
    def unpack(fmt, offset):
        return struct.unpack_from('<' + fmt, data, offset)

    def string(offset, end=None):
        end = len(data) if end is None else min(end, len(data))
        if not 0 <= offset < end:
            raise ValueError('string outside file')
        stop = data.find(b'\0', offset, end)
        if stop < 0:
            raise ValueError('unterminated string')
        return data[offset:stop].decode('ascii', errors='replace')

    def pe_dependencies(opt, optional_size, rva):
        magic = unpack('H', opt)[0]
        if magic not in (0x10b, 0x20b):
            raise ValueError('unknown PE optional header')
        directories = opt + (96 if magic == 0x10b else 112)
        number = unpack('I', directories - 4)[0]
        result = {'imports': [], 'delay_imports': [], 'forwarders': []}
        if number:
            if directories + 8 > opt + optional_size:
                raise ValueError('PE export directory outside optional header')
            address, size = unpack('II', directories)
            if address:
                if size < 40:
                    raise ValueError('short PE export directory')
                export = rva(address)
                count = unpack('I', export + 20)[0]
                functions = unpack('I', export + 28)[0]
                if count > len(data) // 4:
                    raise ValueError('invalid PE export count')
                forwards = set()
                for i in range(count):
                    target = unpack('I', rva((functions + 4*i) & 0xffffffff))[0]
                    relative = (target - address) & 0xffffffff
                    if target and relative < size:
                        position = rva(target)
                        forwards.add(string(position, position + size - relative))
                result['forwarders'] = sorted(forwards)
        for index, key, step, field in [(1, 'imports', 20, 12), (13, 'delay_imports', 32, 4)]:
            if number <= index:
                continue
            if directories + (index + 1) * 8 > opt + optional_size:
                raise ValueError('PE directory outside optional header')
            address, size = unpack('II', directories + index * 8)
            if not address:
                continue
            for delta in range(0, size, step):
                position = rva((address + delta) & 0xffffffff)
                if data[position:position + step] == b'\0' * step:
                    break
                name = unpack('I', position + field)[0]
                if index == 13 and not (unpack('I', position)[0] & 1):
                    imagebase = unpack('I' if magic == 0x10b else 'Q', opt + (28 if magic == 0x10b else 24))[0]
                    name -= imagebase
                result[key].append(string(rva(name & 0xffffffff)).lower())
            else:
                raise ValueError('unterminated PE import descriptors')
        return result

    if data[:4] == b'\x7fELF':
        if data[4:6] != b'\x01\x01':
            return {'format': 'ELF-other', 'machine': unpack('H', 18)[0]}
        phoff = unpack('I', 28)[0]
        size, count = unpack('HH', 42)
        loads, dynamics, interp = [], [], None
        if count and size < 32:
            raise ValueError('invalid ELF program-header size')
        for i in range(count):
            kind, offset, va, _, filesz, _, _, _ = unpack('8I', phoff + size * i)
            if offset + filesz > len(data):
                raise ValueError('ELF segment outside file')
            if kind == 1:
                loads.append((va, offset, filesz))
            if kind == 2:
                dynamics.append((offset, filesz))
            if kind == 3:
                interp = string(offset, offset + filesz)
        entries = []
        for offset, filesz in dynamics:
            for pos in range(offset, offset + filesz, 8):
                tag, value = unpack('II', pos)
                if tag == 0:
                    break
                entries.append((tag, value))
        needed = [v for k, v in entries if k == 1]
        names = []
        if needed:
            table = next(v for k, v in entries if k == 5)
            table_size = next(v for k, v in entries if k == 10)
            va, offset, filesz = next(x for x in loads if x[0] <= table < x[0] + x[2])
            base = offset + table - va
            if table - va + table_size > filesz:
                raise ValueError('ELF string table outside segment')
            names = [string(base + n, base + table_size) for n in needed]
        result = {'format': 'ELF32', 'machine': unpack('H', 18)[0],
                  'needed': names, 'interpreter': interp}
        # --without-mingw Wine stores real Win32 imports in its ELF builtins.
        # Their adjacent fake PE files intentionally have empty imports.
        # winebuild's output_rva() uses __wine_spec_nt_header as the RVA base;
        # offsets to an earlier segment wrap modulo 2**32.
        shoff = unpack('I', 32)[0]
        shsize, shcount = unpack('HH', 46)
        if shcount and shsize < 40:
            raise ValueError('invalid ELF section-header size')
        sections = [unpack('10I', shoff + i*shsize) for i in range(shcount)]
        builtin = None
        for section in sections:
            if section[1] not in (2, 11):
                continue
            if section[9] < 16 or section[5] % section[9]:
                raise ValueError('invalid ELF symbol table')
            strings = sections[section[6]]
            for pos in range(section[4], section[4] + section[5], section[9]):
                name, value, _, _, _, index = unpack('IIIBBH', pos)
                if index and name and string(strings[4] + name, strings[4] + strings[5]) == '__wine_spec_nt_header':
                    builtin = value
                    break
            if builtin is not None:
                break
        if builtin is not None:
            def elf_va(value):
                for va, offset, size in loads:
                    if va <= value < va + size:
                        return offset + value - va
                raise ValueError('Wine builtin RVA outside ELF file segments')
            nt = elf_va(builtin)
            if data[nt:nt + 4] != b'PE\0\0':
                raise ValueError('invalid Wine builtin NT signature')
            imports = pe_dependencies(nt + 24, unpack('H', nt + 20)[0],
                                   lambda value: elf_va((builtin + value) & 0xffffffff))
            result['wine_builtin'] = {'nt_header_va': builtin, **imports}
        return result
    if data[:2] != b'MZ':
        return None
    pe = unpack('I', 0x3c)[0]
    if data[pe:pe + 4] != b'PE\0\0':
        return {'format': 'MZ-non-PE'}
    machine, count = unpack('HH', pe + 4)
    optional_size = unpack('H', pe + 20)[0]
    opt = pe + 24
    magic = unpack('H', opt)[0]
    if magic not in (0x10b, 0x20b):
        raise ValueError('unknown PE optional header')
    header_size = unpack('I', opt + 60)[0]
    sections = []
    for i in range(count):
        _, va, rawsize, raw = unpack('4I', opt + optional_size + i * 40 + 8)
        sections.append((va, raw, rawsize))

    def rva(value):
        if 0 <= value < min(header_size, len(data)):
            return value
        for va, raw, size in sections:
            if va <= value < va + size and raw + value - va < len(data):
                return raw + value - va
        raise ValueError('PE RVA outside file-backed sections')

    result = {'format': 'PE32' if magic == 0x10b else 'PE32+',
              'machine': machine, **pe_dependencies(opt, optional_size, rva)}
    return result


def forwarder_modules(binary):
    dependencies = set()
    for target in binary.get('forwarders', []):
        module, separator, _ = target.casefold().rpartition('.')
        if separator and module:
            if not module.endswith(('.dll', '.exe', '.ocx', '.drv', '.sys')):
                module += '.dll'
            dependencies.add(module)
    return dependencies


def audit(root):
    files, groups, hashes = [], Counter(), defaultdict(list)
    for path in sorted(root.rglob('*')):
        relative = path.relative_to(root).as_posix()
        if path.is_symlink():
            files.append({'path': relative, 'symlink': str(path.readlink())})
            continue
        if not path.is_file():
            continue
        size = path.stat().st_size
        sha = digest(path)
        record = {'path': relative, 'bytes': size, 'sha256': sha}
        hashes[(sha, size)].append(relative)
        group = '/'.join(relative.split('/')[:3])
        groups[group] += size
        with path.open('rb') as stream:
            header = stream.read(4)
            if header[:2] == b'MZ' or header == b'\x7fELF':
                stream.seek(0)
                try:
                    record['binary'] = binary_info(stream.read())
                except (ValueError, struct.error, StopIteration, IndexError) as error:
                    record['parse_error'] = str(error) or type(error).__name__
        files.append(record)
    duplicates = [{'sha256': sha, 'bytes_each': size, 'paths': paths,
                   'duplicate_logical_bytes': size * (len(paths) - 1)}
                  for (sha, size), paths in hashes.items() if len(paths) > 1 and size]
    return {'schema': 1, 'wine_builtin_imports_scanned': True, 'pe_export_forwarders_scanned': True,
            'scope': str(root), 'size_semantics': 'logical bytes; not RAM or allocated blocks',
            'dependency_scope': 'PE and Wine ELF builtin imports, delays and export forwarders, plus ELF DT_NEEDED; dynamic loading not complete',
            'logical_bytes': sum(f.get('bytes', 0) for f in files),
            'regular_files': sum('bytes' in f for f in files),
            'symlinks': sum('symlink' in f for f in files),
            'groups': dict(sorted(groups.items())), 'duplicates': duplicates, 'files': files}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--rootfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    root = args.rootfs.resolve(strict=True)
    output = args.output.resolve()
    if not root.is_dir() or output == root or root in output.parents:
        p.error('output must be outside the input rootfs directory')
    if output.exists():
        p.error('use a new output file to preserve previous measurements')
    report = audit(root)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('logical_bytes', 'regular_files', 'symlinks', 'groups')}))


if __name__ == '__main__':
    main()
