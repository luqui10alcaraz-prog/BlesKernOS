#!/usr/bin/env python3
"""Check VISION.BEX ELF imports against the kernel loader's symbol registry.

After building the service (`make build/system/services/vision.o`), run:
    python3 tests/kernel/check_vision_imports.py
This catches imports that would otherwise fail only at guest boot.
"""

import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
LOADER = ROOT / "kernel/exec/elf_loader.c"
VISION = ROOT / "build/system/services/vision.o"


def names(pattern, content):
    return set(re.findall(pattern, content))


def check():
    if not VISION.is_file():
        print(f"Build VISION.BEX first: {VISION}", file=sys.stderr)
        return 2
    source = LOADER.read_text(encoding="utf-8")
    try:
        private = source.split("static uint32_t elf_vision_private_symbol(", 1)[1].split(
            "static uint32_t elf_kernel_symbol(", 1
        )[0]
        general = source.split("static uint32_t elf_kernel_symbol(", 1)[1].split(
            "static bool elf_symbol_is_shared_data(", 1
        )[0]
    except IndexError:
        print("Loader symbol registry layout changed; update this audit", file=sys.stderr)
        return 2

    private_names = names(r"\bVISION_PRIVATE_EXPORT\((\w+)\)", private)
    general_names = names(r"\b(?:EXPORT|ELF_WEAK_EXPORT)\((\w+)\)", general)
    aliases = names(r'(?:kstrcmp|strcmp)\(name,\s*"(\w+)"\)', private + general)
    # These remain private: normal user apps must not import kernel internals.
    if "gui_vision_owner_pid" not in private_names:
        print("Missing Vision-private export: gui_vision_owner_pid", file=sys.stderr)
        return 1

    result = subprocess.run(["nm", "-u", str(VISION)], check=True,
                            capture_output=True, text=True)
    imports = {line.split()[-1] for line in result.stdout.splitlines() if line.strip()}
    if not imports:
        print("Unexpected empty VISION.BEX import list", file=sys.stderr)
        return 2
    missing = imports - (private_names | general_names | aliases)
    print(f"VISION.BEX: {len(imports)} external symbols; {len(missing)} absent from ELF resolver")
    if missing:
        for name in sorted(missing):
            print(f"  UNRESOLVED: {name}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(check())
