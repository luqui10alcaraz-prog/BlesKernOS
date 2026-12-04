"""Exercise the shipped Windows binary against independent BFS4 fixtures.

Run: py -3 tests/platform/test_bfs4_windows.py [--exe PATH] [--ui]
No physical disks are opened by these tests.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bfs4


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/bfs4-reader-windows/BlesKernOS-BFS4-Reader.exe")
    parser.add_argument("--ui", action="store_true")
    parser.add_argument("--output", type=Path, default=ROOT / "build/bfs4-reader-windows/tests")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    results = []
    with tempfile.TemporaryDirectory(prefix="bfs4-reader-") as scratch:
        work = Path(scratch)
        source = work / "source"
        source.mkdir()
        payload = b"[ATIR128:BOOT] fixture\r\n[GFX:MODE] 800x600x32 pitch=3200\r\n"
        (source / "ATI_BOOT.TXT").write_bytes(payload)
        (source / "empty.txt").write_bytes(b"")
        nested = source / "Carpeta con espacios"
        nested.mkdir()
        (nested / "ni\u00f1o.txt").write_bytes("Espa\u00f1ol \U0001f642\n".encode())
        binary = bytes(range(256)) * 9000  # crosses the 1 MiB copy boundary
        (nested / "binary.bin").write_bytes(binary)
        ata = work / "ata.img"
        with ata.open("wb") as f:
            f.truncate(16 * 1024 * 1024)
        bfs4.build(ata, source, 16, "PRUEBA")
        originals = {ata: digest(ata)}
        serial = 0

        def run(name, image, path="/ATI_BOOT.TXT", expected=payload, ok=True):
            nonlocal serial
            serial += 1
            destination = work / ("extracted-%02d" % serial)
            before = digest(image)
            p = subprocess.run([str(args.exe.resolve()), "/extract", str(image), path, str(destination)], timeout=30)
            assert digest(image) == before, name + ": source was modified"
            if ok:
                assert p.returncode == 0, (name, destination.with_name(destination.name + ".error.txt").read_text())
                assert destination.read_bytes() == expected, name + ": wrong contents"
            else:
                assert p.returncode != 0 and not destination.exists(), name + ": corrupt image accepted"
                assert Path(str(destination) + ".error.txt").exists(), name + ": missing diagnostic"
            results.append(name)

        def changed(name, change):
            target = work / (name + ".img")
            shutil.copyfile(ata, target)
            with target.open("r+b") as f:
                change(f)
            return target

        start = 4096 * 512
        raw = ata.read_bytes()
        super_fields = struct.unpack_from(bfs4.SUPER_FORMAT, raw, start)
        table = start + super_fields[9] * 4096
        inode_numbers = {}
        for i in range(1, super_fields[11]):
            inode = raw[table + i * 256:table + (i + 1) * 256]
            if struct.unpack_from("<I", inode)[0]:
                inode_numbers[inode[120:248].split(b"\0", 1)[0].decode()] = i

        def patch_inode(f, name, mutate):
            offset = table + inode_numbers[name] * 256
            f.seek(offset)
            b = bytearray(f.read(256))
            mutate(b)
            struct.pack_into("<I", b, 248, 0)
            struct.pack_into("<I", b, 248, zlib.crc32(b))
            f.seek(offset)
            f.write(b)

        run("ATA", ata)
        run("case insensitive lookup", ata, "/ati_boot.txt")
        run("empty", ata, "/empty.txt", b"")
        run("UTF8 nested", ata, "/Carpeta con espacios/ni\u00f1o.txt", "Espa\u00f1ol \U0001f642\n".encode())
        run("binary multi-chunk", ata, "/Carpeta con espacios/binary.bin", binary)
        run("missing file", ata, "/NO_EXISTE.TXT", ok=False)

        usb = work / "usb.img"
        mbr = bytearray(1024 * 1024)
        mbr[446] = 0x80
        mbr[450] = 0x83
        struct.pack_into("<II", mbr, 454, 2048, len(raw) // 512)
        mbr[510:512] = b"\x55\xaa"
        usb.write_bytes(mbr + raw)
        run("USB MBR", usb)

        direct = work / "direct.img"
        direct.write_bytes(raw[start:])
        run("direct superblock", direct)

        dirty = changed("dirty", lambda f: patch_super(f, start, 56, 0x44495254))
        run("DIRTY consistent", dirty)
        bad_crc = changed("bad-super-crc", lambda f: put(f, start + 80, b"X"))
        run("reject super CRC", bad_crc, ok=False)
        bad_inode = changed("bad-inode-crc", lambda f: put(f, table + inode_numbers["ATI_BOOT.TXT"] * 256 + 20, b"\xff"))
        run("reject inode CRC", bad_inode, ok=False)
        outside = changed("outside-extent", lambda f: patch_inode(f, "ATI_BOOT.TXT", lambda b: struct.pack_into("<I", b, 52, 0xfffffff0)))
        run("reject extent bounds", outside, ok=False)
        traversal = changed("traversal", lambda f: patch_inode(f, "ATI_BOOT.TXT", lambda b: b.__setitem__(slice(120, 248), b"../escape".ljust(128, b"\0"))))
        run("reject traversal", traversal, ok=False)
        cycle = changed("cycle", lambda f: patch_inode(f, "Carpeta con espacios", lambda b: struct.pack_into("<I", b, 4, inode_numbers["Carpeta con espacios"])))
        run("reject directory cycle", cycle, ok=False)
        overlap = changed("overlap", lambda f: patch_inode(f, "empty.txt", lambda b: (
            struct.pack_into("<Q", b, 8, len(payload)), struct.pack_into("<I", b, 48, 1),
            b.__setitem__(slice(52, 60), raw[table + inode_numbers["ATI_BOOT.TXT"] * 256 + 52:table + inode_numbers["ATI_BOOT.TXT"] * 256 + 60]))))
        run("reject overlap", overlap, ok=False)

        short_partition = work / "short-partition.img"
        shortened = bytearray(usb.read_bytes())
        struct.pack_into("<I", shortened, 458, 8192)
        short_partition.write_bytes(shortened)
        run("respect partition boundary", short_partition, ok=False)

        # Nine fragmented extents, with data in deliberately non-monotonic order.
        # All blocks are allocated inside the original binary file's extent.
        binary_offset = table + inode_numbers["binary.bin"] * 256
        begin = struct.unpack_from("<I", raw, binary_offset + 52)[0]
        sequence = [begin + n for n in (1, 9, 3, 7, 5, 2, 8, 4, 6)]
        fragmented_data = b"".join(bytes([i + 1]) * 4096 for i in range(9))

        def fragmented(f):
            for i, block in enumerate(sequence):
                put(f, start + block * 4096, bytes([i + 1]) * 4096)
            indirect = begin + 10
            put(f, start + indirect * 4096, struct.pack("<II", sequence[8], 1).ljust(4096, b"\0"))

            def edit(b):
                struct.pack_into("<Q", b, 8, len(fragmented_data))
                struct.pack_into("<I", b, 48, 9)
                for i in range(8):
                    struct.pack_into("<II", b, 52 + i * 8, sequence[i], 1)
                struct.pack_into("<I", b, 116, indirect)
            patch_inode(f, "binary.bin", edit)
        frag = changed("indirect", fragmented)
        run("fragmented indirect extents", frag, "/Carpeta con espacios/binary.bin", fragmented_data)

        def journal(f, active=0, sequence=1, bank=0, bad=False):
            b = bytearray(512)
            struct.pack_into("<7I", b, 0, 0x314a3442, sequence, 1, active, 0, 4096, len(raw) // 512)
            struct.pack_into("<I", b, 508, zlib.crc32(b[:508]) ^ int(bad))
            put(f, (3840 + bank) * 512, b)
        checkpoint = changed("checkpoint", journal)
        run("journal checkpoint", checkpoint)
        pending = changed("pending", lambda f: journal(f, active=1))
        run("reject pending journal", pending, ok=False)
        damaged = changed("damaged-journal", lambda f: journal(f, bad=True))
        run("reject damaged journal", damaged, ok=False)
        newest = changed("newest-pending", lambda f: (journal(f), journal(f, active=1, sequence=2, bank=1)))
        run("choose newest journal bank", newest, ok=False)
        wrapped = changed("wrapped-checkpoint", lambda f: (journal(f, active=1, sequence=0xffffffff), journal(f, sequence=0, bank=1)))
        run("journal sequence wraps", wrapped)

        # No overwrite, including the source image itself.
        destination = work / "existing.txt"
        destination.write_bytes(b"KEEP")
        p = subprocess.run([str(args.exe.resolve()), "/extract", str(ata), "/ATI_BOOT.TXT", str(destination)], timeout=30)
        assert p.returncode != 0 and destination.read_bytes() == b"KEEP"
        results.append("preserve existing destination")
        p = subprocess.run([str(args.exe.resolve()), "/extract", str(ata), "/ATI_BOOT.TXT", str(ata)], timeout=30)
        assert p.returncode != 0 and digest(ata) == originals[ata]
        results.append("prevent source overwrite")
        listing = work / "list.txt"
        p = subprocess.run([str(args.exe.resolve()), "/list", str(usb), str(listing)], timeout=30)
        assert p.returncode == 0 and "/ATI_BOOT.TXT\t" in listing.read_text(encoding="utf-8")
        results.append("directory listing")

        # Current real project images: validate without modifying or needing ATI hardware.
        for name in ("bleskernos-ata-ati-bios-1024.img", "bleskernos-usb-ati-bios-1024.img"):
            image = ROOT / "build/ati-firmware-boot-2026-10-29" / name
            if image.exists():
                before = digest(image)
                listing = work / (name + ".txt")
                p = subprocess.run([str(args.exe.resolve()), "/list", str(image), str(listing)], timeout=60)
                assert p.returncode == 0, Path(str(listing) + ".error.txt").read_text() if p.returncode else ""
                assert digest(image) == before
                assert "/SYSTEM/" in listing.read_text(encoding="utf-8").upper()
                results.append("real image " + name)
        if args.ui:
            screenshot = args.output.resolve() / "reader.png"
            p = subprocess.run([str(args.exe.resolve()), "/smoke-ui", str(ata), str(screenshot)], timeout=40)
            assert p.returncode == 0 and screenshot.exists()
            results.append("WinForms UI opens image and previews log")
        # Query actual Windows device names and WMI metadata; do not open handles
        # for reading sectors. Check the native fallback independently of WMI.
        catalogs = []
        for option in ("/devices", "/devices-native"):
            report = work / (option[1:] + ".txt")
            p = subprocess.run([str(args.exe.resolve()), option, str(report)], timeout=30)
            assert p.returncode == 0
            paths = {line.split("\t")[0] for line in report.read_text(encoding="utf-8").splitlines() if line.startswith("\\\\.\\PhysicalDrive")}
            assert paths, "Windows native physical-device enumeration returned no disks"
            catalogs.append(paths)
            results.append("enumerate physical devices " + option)
        assert catalogs[1] <= catalogs[0]
        results.append("WMI and native catalog merge")
        if args.ui:
            screenshot = args.output.resolve() / "devices.png"
            report = work / "selected-device.txt"
            p = subprocess.run([str(args.exe.resolve()), "/smoke-devices", str(screenshot), str(report)], timeout=40)
            assert p.returncode == 0 and screenshot.exists()
            text = report.read_text(encoding="utf-8")
            assert "refresh=ok" in text and "source_opened=false" in text
            results.append("WinForms device selection and refresh without opening a disk")
        assert digest(ata) == originals[ata]
    report = {"passed": len(results), "tests": results, "physical_disks_tested": False}
    (args.output / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))


def put(f, offset, data):
    f.seek(offset)
    f.write(data)


def patch_super(f, start, offset, value):
    f.seek(start)
    s = bytearray(f.read(108))
    struct.pack_into("<I", s, offset, value)
    struct.pack_into("<I", s, 104, 0)
    struct.pack_into("<I", s, 104, zlib.crc32(s))
    put(f, start, s)


if __name__ == "__main__":
    main()
