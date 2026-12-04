#!/usr/bin/env python3
"""Correlate dirty Wine file pages with sections and ELF relocation targets."""
import argparse
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from bfs4_update import Editor

PAGE = 4096


def elf_pages(data):
    if data[:7] != b"\x7fELF\x01\x01\x01":
        return None
    phoff, shoff = struct.unpack_from("<II", data, 28)
    phsize, phcount, shsize, shcount, strings_index = struct.unpack_from("<5H", data, 42)
    segments = [
        struct.unpack_from("<8I", data, phoff + n * phsize) for n in range(phcount)
    ]
    sections = [
        struct.unpack_from("<10I", data, shoff + n * shsize) for n in range(shcount)
    ]
    if not sections or strings_index >= len(sections):
        return None
    strings_start, size = sections[strings_index][4:6]
    strings = data[strings_start:strings_start + size]
    file_sections = {}
    target_pages = set()
    text_targets = set()
    for section in sections:
        name_offset, kind, flags, _, offset, size, _, _, _, entsize = section
        if flags & 2 and kind != 8 and size:
            name = strings[name_offset:].split(b"\0", 1)[0].decode(errors="replace")
            file_sections[name] = (offset, offset + size)
        if kind not in (4, 9) or not flags & 2 or entsize < 8:
            continue
        for pos in range(offset, offset + size, entsize):
            target, = struct.unpack_from("<I", data, pos)
            for seg_kind, file_offset, vaddr, _, file_size, _, seg_flags, _ in segments:
                if seg_kind == 1 and vaddr <= target < vaddr + file_size:
                    page = (file_offset + target - vaddr) // PAGE * PAGE
                    target_pages.add(page)
                    if not seg_flags & 2:
                        text_targets.add(page)
                    break
    return file_sections, target_pages, text_targets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snapshot", type=Path, required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    snapshot = json.loads(args.snapshot.read_text(encoding="utf-8"))
    if "kernel_audit_since_boot" not in snapshot:
        parser.error("use a capture from a WINE_MEMORY_AUDIT=1 kernel")
    editor = Editor(args.image)
    report = []
    skipped = []
    try:
        for module in snapshot["file_mappings"]:
            path = module["path"]
            dirty = set(module["private_dirty_file_offsets"])
            if not dirty or not path.lower().endswith(".so"):
                continue
            try:
                elf = elf_pages(editor.contents(path))
            except (FileNotFoundError, struct.error):
                skipped.append(path)
                continue
            if elf is None:
                skipped.append(path)
                continue
            sections, relocations, text_relocations = elf
            report.append({
                "path": path,
                "private_dirty_resident_bytes": module["private_pte_dirty_bytes"],
                "same_file_offset_identical_extra_bytes": module["same_file_offset_identical_extra_bytes"],
                "distinct_dirty_offsets": len(dirty),
                "distinct_offsets_with_relocations": len(dirty & relocations),
                "distinct_offsets_with_readonly_segment_relocations": len(dirty & text_relocations),
                "sections_overlapping_dirty_offsets": {
                    name: count
                    for name, (start, end) in sections.items()
                    if (count := sum(page < end and start < page + PAGE for page in dirty))
                },
            })
    finally:
        editor.fd.close()
    args.out.write_text(json.dumps({
        "scope": "Distinct file offsets, not physical frames. Dirty pages can straddle "
                 "sections. Overlap with a relocation target does not prove who wrote the page. "
                 "Identical content at one capture does not justify sharing writable pages.",
        "snapshot": str(args.snapshot), "image": str(args.image),
        "modules": sorted(report, key=lambda row: -row["private_dirty_resident_bytes"]),
        "skipped": skipped,
    }, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
