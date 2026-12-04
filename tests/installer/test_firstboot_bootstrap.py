#!/usr/bin/env python3
"""Regression: Vision must exist before the BKL first-boot wizard can run."""
from __future__ import annotations

import importlib.util
import json
import pathlib
import struct
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location(
    "cd_bkl", ROOT / "tools/build_cd_bkl_installer.py"
)
assert spec and spec.loader
cd = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cd)


def put(root: pathlib.Path, rel: str, content: bytes = b"BEX demo\n") -> None:
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(content)


def check() -> None:
    assert cd.classify(pathlib.Path("SYSTEM/SERVICES/VISION.BEX")) is None
    assert cd.classify(pathlib.Path("SYSTEM/SERVICES/PRINTSPL.BEX")) == "CORE"
    assert cd.classify(pathlib.Path("SYSTEM/SERVICES/LAND.BEX")) == "CORE"
    assert cd.classify(pathlib.Path("SYSTEM/GRAPHICS.PAK")) == "CORE"
    assert cd.classify(pathlib.Path("SYSTEM/DEVEL/EXAMPLE.EXE")) == "PROGRAMS"
    assert cd.classify(pathlib.Path("SYSTEM/DRIVERS/VESA.DVR")) is None
    with tempfile.TemporaryDirectory(prefix="bk-installer-firstboot-") as tmp:
        td = pathlib.Path(tmp)
        source, out, setup = td / "root", td / "bootstrap", td / "SETUP.BEX"
        put(source, "SYSTEM/SERVICES/VISION.BEX", b"vision-service")
        put(source, "SYSTEM/DRIVERS/VESA.DVR")
        put(source, "SYSTEM/WALLPAPR/NOCHE.BMP")
        put(source, "SYSTEM/WALLPAPR/CLASSIC.BMP", b"classic-tile")
        put(source, "SYSTEM/PROGRAMS/EXAMPLE.BEX")
        put(source, "SYSTEM/FONTS/ARIMO.BFN", b"arimo")
        put(source, "SYSTEM/FONTS/HELVETICABOLDBITMAP.BFN", b"helvetica")
        put(source, "SYSTEM/GRAPHICS.PAK")
        wine_files = ("OPT/WINE/BIN/WINE", "WINEGATE/BIN/WINE-LAUNCH.ELF",
                      "SYSTEM/WINE/WINDOWS/SYSTEM32/NOTEPAD.EXE", "DOCS/WINE/COPYING.LIB",
                      "SYSTEM/PROGRAMS/WINE.BEX", "SYSTEM/CONTROL/WINE.CPL")
        for path in wine_files:
            put(source, path)
        setup.write_bytes(b"setup-wizard")
        modes = td / "modes.json"
        executable = ("/" + wine_files[0]).encode()
        modes.write_text(json.dumps({executable.decode(): 0o755}))
        import subprocess
        run = subprocess.run([
            "python3", str(ROOT / "tools/build_cd_bkl_installer.py"),
            "--source-root", str(source), "--output", str(out),
            "--setup-exe", str(setup), "--mode-manifest", str(modes),
        ], capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        assert (out / "SYSTEM/SERVICES/VISION.BEX").read_bytes() == b"vision-service"
        assert (out / "SYSTEM/PROGRAMS/SETUP.BEX").read_bytes() == b"setup-wizard"
        group = {p.name: cd.classify(p.relative_to(source))
                 for p in source.rglob("*") if p.is_file()}
        assert (out / "SYSTEM/WALLPAPR/CLASSIC.BMP").read_bytes() == b"classic-tile"
        assert group["CLASSIC.BMP"] is None
        assert group["VISION.BEX"] is None
        assert (out / "SYSTEM/FONTS/ARIMO.BFN").read_bytes() == b"arimo"
        assert (out / "SYSTEM/FONTS/HELVETICABOLDBITMAP.BFN").read_bytes() == b"helvetica"
        assert group["EXAMPLE.BEX"] == "PROGRAMS"
        archives = {p.stem: p.read_bytes() for p in (out / "SYSTEM/SETUP").glob("*.BKL")}
        for path in wine_files:
            encoded = ("/" + path).encode()
            assert encoded in archives["WINE"], path
            assert all(encoded not in archives[name] for name in ("CORE", "PROGRAMS", "ASSETS")), path
        prefix = struct.pack("<BH", 3, len(executable)) + executable
        mode_position = archives["WINE"].index(prefix) + len(prefix) + struct.calcsize("<BIII")
        assert struct.unpack_from("<H", archives["WINE"], mode_position) == (0o755,)
        ordinary = ("/" + wine_files[1]).encode()
        assert struct.pack("<BH", 2, len(ordinary)) + ordinary in archives["WINE"]
        streaming, packages = td / "stream" / "BOOTSTRAP", td / "stream" / "PACKAGES"
        run = subprocess.run([
            "python3", str(ROOT / "tools/build_cd_bkl_installer.py"),
            "--source-root", str(source), "--output", str(streaming),
            "--package-dir", str(packages), "--setup-exe", str(setup),
            "--mode-manifest", str(modes),
        ], capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        settings = streaming / "SYSTEM/SETUP"
        assert not list(settings.glob("*.BKL"))
        assert b"Media=CDROM\r\n" in (settings / "PACKAGES.INI").read_bytes()
        catalog = (settings / "CATALOG.TXT").read_text(encoding="ascii").splitlines()
        assert catalog[0] == "BKL3-COMPONENTS-1"
        assert catalog[1] == "CORE 1 " + str(len(b"BEX demo\n"))
        media_id = (settings / "CDMEDIA.ID").read_bytes()
        assert len(media_id) == 64 and media_id == (packages / "CDMEDIA.ID").read_bytes()
        assert {p.stem: p.read_bytes() for p in packages.glob("*.BKL")} == archives
        (source / "SYSTEM/SERVICES/VISION.BEX").unlink()
        run = subprocess.run([
            "python3", str(ROOT / "tools/build_cd_bkl_installer.py"),
            "--source-root", str(source), "--output", str(out),
            "--setup-exe", str(setup),
        ], capture_output=True, text=True)
        assert run.returncode != 0, "Missing Vision must fail before ISO creation"
        assert "VISION.BEX" in run.stderr
    print("PASS: first-boot Vision and Classic wallpaper bootstrap / fail-closed on missing Vision")


if __name__ == "__main__":
    check()
