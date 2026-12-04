#!/usr/bin/env bash
# Build R5/R6 from exactly one staged payload. Run from the repository root.
set -euo pipefail

if [[ $# != 3 ]]; then
    printf 'Usage: %s BFS4_IMAGE OUTPUT_DIRECTORY WINE_LAUNCH_ELF\n' "$0" >&2
    exit 2
fi
image=$(realpath -e "$1")
launcher=$(realpath -e "$3")
out=$(realpath -m "$2")
mkdir "$out"
mkdir "$out"/{r5,r6,staging}
staging=$out/staging
jobs=${INSTALLER_BUILD_JOBS:-6}

sha256sum "$image" "$launcher" > "$out/inputs.sha256"
make -j"$jobs" ICH4M_DMA=0 build/stage2.bin build/programs/setup.o \
    build/system/drivers/CMOSRTC.DVR build/system/services/vision.o \
    build/boot_cd.bin build/boot_fat32.bin build/mbr.bin > "$out/r5/build.log" 2>&1
cp build/{stage2.bin,kernel.bin,kernel.elf} "$out/r5/"

python3 tools/bfs4.py extract "$image" "$staging/root" \
    --mode-manifest "$staging/mode-manifest.json" > "$out/extract.log" 2>&1
root=$staging/root
cp build/system/drivers/CMOSRTC.DVR "$root/SYSTEM/DRIVERS/CMOSRTC.DVR"
cp build/system/services/vision.o "$root/SYSTEM/SERVICES/VISION.BEX"
cp "$launcher" "$root/WINEGATE/BIN/WINE-LAUNCH.ELF"
gcc -m32 -march=pentium3 -mfpmath=387 -mno-sse -mno-sse2 -ffreestanding \
    -fno-builtin -nostdlib -nostdinc -Os -fno-pic -fno-pie -fno-stack-protector \
    -DUSBPERF_STORAGE_ONLY \
    -I. -Ikernel/libc/include -c tests/userland/usb_perf_smoke.c \
    -o "$root/SYSTEM/PROGRAMS/USBPERF.BEX"
python3 - "$root/SYSTEM/PROGRAMS" <<'PY'
from pathlib import Path
import sys

folder = Path(sys.argv[1])
data = bytes((i * 37 + i // 251) & 255 for i in range(1048576))
for name in ("USBPERF.DAT", "USBSMALL.DAT", "USBRANDOM.DAT"):
    (folder / name).write_bytes(data)
PY
cp docs/performance/WINE-HARDWARE-DIAGNOSTIC-2026-12-03.md "$staging/"

tree=$staging/cd
mkdir -p "$tree/INSTALL" "$tree/DIAG"
cp "$staging/WINE-HARDWARE-DIAGNOSTIC-2026-12-03.md" "$tree/DIAG/WINE.TXT"
cp build/{boot_fat32.bin,mbr.bin} "$staging/"
cp "$staging/boot_fat32.bin" "$tree/INSTALL/BOOTF32.BIN"
cp "$staging/mbr.bin" "$tree/INSTALL/MBR.BIN"
python3 tools/build_cd_bkl_installer.py --source-root "$root" \
    --mode-manifest "$staging/mode-manifest.json" --setup-exe build/programs/setup.o \
    --output "$tree/INSTALL/BOOTSTRAP" --package-dir "$tree/INSTALL/PACKAGES" > "$out/packages.log" 2>&1

make -j"$jobs" ICH4M_DMA=1 build/stage2.bin > "$out/r6/build.log" 2>&1
cp build/{stage2.bin,kernel.bin,kernel.elf} "$out/r6/"

for rev in r5 r6; do
    bits=$out/$rev
    cp "$bits/stage2.bin" "$tree/INSTALL/STAGE2.BIN"
    cp "$bits/kernel.bin" "$tree/INSTALL/KERNEL.BIN"
    truncate -s 0 "$tree/BOOT.IMG"
    truncate -s 1474560 "$tree/BOOT.IMG"
    dd if=build/boot_cd.bin of="$tree/BOOT.IMG" bs=512 conv=notrunc status=none
    dd if="$bits/stage2.bin" of="$tree/BOOT.IMG" bs=512 seek=1 conv=notrunc status=none
    dd if="$bits/kernel.bin" of="$tree/BOOT.IMG" bs=512 seek=9 conv=notrunc status=none
    (cd "$tree"; find . -type f -print0 | sort -z | xargs -0 sha256sum) > "$bits/payload.sha256"
    xorriso -as mkisofs -quiet -V BLES_USER -iso-level 3 -J -R -b BOOT.IMG -c BOOT.CAT \
        "$tree" -o "$out/BlesKernOS-0.10-${rev^^}.iso" > "$bits/iso.log" 2>&1
    verified=$bits/verify-iso
    xorriso -osirrox on -indev "$out/BlesKernOS-0.10-${rev^^}.iso" \
        -extract / "$verified" > "$bits/extract-iso.log" 2>&1
    (cd "$verified"; sha256sum --quiet -c "$bits/payload.sha256")
    xorriso -indev "$out/BlesKernOS-0.10-${rev^^}.iso" -report_el_torito plain > "$bits/el-torito.txt" 2>&1
done

python3 - "$out" <<'PY'
from pathlib import Path
import sys

out = Path(sys.argv[1])
def files(version):
    return {name: digest for digest, name in
            (line.split("  ", 1) for line in
             (out / version / "payload.sha256").read_text().splitlines())}

r5, r6 = files("r5"), files("r6")
assert r5.keys() == r6.keys()
different = {name for name in r5 if r5[name] != r6[name]}
assert different == {"./BOOT.IMG", "./INSTALL/STAGE2.BIN", "./INSTALL/KERNEL.BIN"}, different
(out / "payload-differences.txt").write_text("\n".join(sorted(different)) + "\n")
PY
(cd "$out"; sha256sum BlesKernOS-0.10-R?.iso > SHA256SUMS)
