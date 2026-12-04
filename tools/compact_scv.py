#!/usr/bin/env python3
"""Compact an i386 ET_REL program while keeping runtime imports and entry.

Section merging preserves section-relative symbol values and relocation
offsets.  The optional gzip envelope is consumed by the native ELF loader;
it is a standard gzip stream, not another executable format.
"""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile

ENTRY = 'bleskernos_program_main'
SCRIPT = '''SECTIONS {
 .text : { *(.text .text.*) }
 .rodata : { *(.rodata .rodata.*) }
 .data : { *(.data .data.*) }
 .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
 /DISCARD/ : { *(.comment .note.GNU-stack .eh_frame .debug* .stab*) }
}
'''


def inspect(data):
    if len(data) < 52:
        raise ValueError('truncated ELF header')
    header = struct.unpack_from('<16sHHIIIIIHHHHHH', data)
    if header[0][:7] != b'\x7fELF\x01\x01\x01' or header[1:3] != (1, 3):
        raise ValueError('expected little-endian i386 ELF32 ET_REL')
    offset, size, count, names_index = header[6], header[11], header[12], header[13]
    if size != 40 or not count or names_index >= count or offset + size*count > len(data):
        raise ValueError('invalid ELF section table')
    sections = [struct.unpack_from('<IIIIIIIIII', data, offset+i*size) for i in range(count)]

    def contents(index):
        if not 0 <= index < count:
            raise ValueError('invalid section reference')
        section = sections[index]
        start, length = section[4:6]
        if section[1] == 8:
            return b''
        if start + length > len(data):
            raise ValueError('section outside ELF')
        return data[start:start+length]

    def string(strings, at):
        end = strings.find(b'\0', at)
        if at >= len(strings) or end < at:
            raise ValueError('invalid ELF string')
        return strings[at:end].decode('utf-8', errors='strict')

    for index in range(count):
        contents(index)
    section_names = contents(names_index)
    names = [string(section_names, section[0]) for section in sections]
    imports, symbols, entry_ok = set(), {}, False
    for index, section in enumerate(sections):
        if section[1] != 2:
            continue
        raw, strings = contents(index), contents(section[6])
        if section[9] != 16 or len(raw) % 16:
            raise ValueError('invalid ELF symbol table')
        table = []
        for at in range(0, len(raw), 16):
            symbol = struct.unpack_from('<IIIBBH', raw, at)
            name, value, _, info, _, target = symbol
            name = string(strings, name)
            table.append(symbol)
            if name and target == 0 and info >> 4 in (1, 2):
                imports.add(name)
            if name == ENTRY and 0 < target < count:
                entry_ok |= bool(sections[target][2] & 4 and value < sections[target][5])
        symbols[index] = table
    if not entry_ok or not symbols:
        raise ValueError('missing executable entry/symbol table')
    relocations = 0
    for index, section in enumerate(sections):
        if section[1] != 9:
            continue
        raw, target, table = contents(index), section[7], symbols.get(section[6])
        if target >= count or table is None or section[9] != 8 or len(raw) % 8:
            raise ValueError('invalid ELF relocation table')
        for at in range(0, len(raw), 8):
            position, info = struct.unpack_from('<II', raw, at)
            kind = info & 255
            if info >> 8 >= len(table) or kind not in (0, 1, 2):
                raise ValueError('unsupported ELF relocation')
            if kind and position + 4 > sections[target][5]:
                raise ValueError('relocation outside destination section')
            relocations += 1
    return {'bytes': len(data), 'sections': count, 'relocations': relocations,
            'imports': sorted(imports), 'section_names': names,
            'sha256': hashlib.sha256(data).hexdigest()}


def compact(source, output, *, compressed=False, raw_output=None, ld='ld', strip='strip'):
    source, output = Path(source), Path(output)
    before = inspect(source.read_bytes())
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.compact-scv-', dir=output.parent) as temporary:
        temporary = Path(temporary)
        script, merged = temporary/'sections.ld', temporary/'merged.o'
        script.write_text(SCRIPT)
        subprocess.run([ld, '-m', 'elf_i386', '-r', '--gc-sections', '-u', ENTRY,
                        '-T', str(script), str(source.resolve()), '-o', str(merged)], check=True)
        subprocess.run([strip, '--strip-unneeded', str(merged)], check=True)
        data = merged.read_bytes()
        after = inspect(data)
        added_imports = set(after['imports']) - set(before['imports'])
        if added_imports:
            raise ValueError('compaction introduced imports: '+', '.join(sorted(added_imports)))
        if raw_output is not None:
            Path(raw_output).write_bytes(data)
        packed = gzip.compress(data, compresslevel=9, mtime=0) if compressed else data
        candidate = temporary/'published.scv'
        candidate.write_bytes(packed)
        candidate.replace(output)
    return {'before': before, 'after': after, 'gzip': compressed,
            'output_bytes': len(packed), 'output_sha256': hashlib.sha256(packed).hexdigest()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--gzip', action='store_true', help='requires native gzip-capable ELF loader')
    parser.add_argument('--raw-output', type=Path, help='also retain the compact ELF for inspection')
    parser.add_argument('--report', type=Path)
    arguments = parser.parse_args()
    try:
        report = compact(arguments.source, arguments.output, compressed=arguments.gzip,
                         raw_output=arguments.raw_output)
    except (ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'compact_scv: {error}\n')
    if arguments.report:
        arguments.report.write_text(json.dumps(report, indent=2)+'\n')
    print(f'{arguments.output}: {report["before"]["bytes"]} -> {report["output_bytes"]} bytes; '
          f'{report["before"]["sections"]} -> {report["after"]["sections"]} ELF sections')


if __name__ == '__main__':
    main()
