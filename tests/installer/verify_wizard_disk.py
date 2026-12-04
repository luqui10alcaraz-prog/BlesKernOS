#!/usr/bin/env python3
"""Verify persisted setup choices and component boundaries on a stopped BFS4 disk."""
import argparse
import contextlib
from io import StringIO
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bfs4


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("result", type=Path, help="result.json from run_wizard.py")
    args = p.parse_args()
    result = json.loads(args.result.read_text())
    disk = args.result.parent / "installed-disk.img"
    with tempfile.TemporaryDirectory(prefix="bles-installed-check-") as directory:
        tree = Path(directory) / "root"
        modes = Path(directory) / "modes.json"
        fs_output = StringIO()
        with contextlib.redirect_stdout(fs_output):
            bfs4.extract(disk, tree, mode_manifest=modes)
        status = fs_output.getvalue().strip()
        assert status.endswith(", clean"), status
        user = tree / "SYSTEM/USER"
        config = user / "CONFIG"
        start = (user / "START.INI").read_text()
        if result["outcome"] in {"cancelled_before_extraction", "missing_media"}:
            assert "Boot=Setup" in start
            assert (tree / "SYSTEM/SETUP/PACKAGES.INI").is_file()
            assert not (tree / "OPT/WINE").exists()
            print(status)
            return

        assert result["outcome"] == "installed_boot_and_shutdown"
        assert "Boot=Normal" in start and "FirstRunComplete=1" in start
        assert "ComputerName=BLES-PC" in (user / "PROFILE.INI").read_text()
        assert "Name=Usuario" in (user / "PROFILE.INI").read_text()
        assert "timezone=4" in (config / "DATETIME.INI").read_text()
        assert "layout=" + ("ES" if result["adjust_clock"] else "US") in (config / "KEYBD.INI").read_text()
        identity = (config / "LAN.INI").read_text().splitlines()
        assert "name=BLES-PC" in identity
        assert "group=" + result.get("workgroup", "WORKGROUP") in identity
        enabled = result["network"] != "off"
        assert f"enabled={int(enabled)}" in (config / "NETWORK.INI").read_text()
        entries = (config / "STARTUP.INI").read_text().splitlines()
        land = next(entry.split("|") for entry in entries if "/SYSTEM/SERVICES/LAND.BEX" in entry)
        assert land[1] == str(int(enabled)), land
        if result["network"] == "static":
            ini = (config / "NETWORK.INI").read_text()
            for value in ("dhcp=0", "ip=10.0.2.42", "mask=255.255.255.0", "gateway=10.0.2.2",
                          "dns=10.0.2.3", "dns2=" + result.get("dns_secondary", "0.0.0.0")):
                assert value in ini, value
            assert result["lan_queries"] > 0
        if "share" in result:
            assert not (config / "BOOTGFX.INI").exists()
            assert not (config / "DESKFACE.INI").exists()
            if result["share"] != "off":
                registry = (config / "SHARES.DAT").read_bytes()
                flags = 3 if result["share"] == "write" else 1
                assert registry[:9] == b"BKSC\x01\x01\x01\x00" + bytes([flags])
                assert b"COMPARTIR/DOCUMENTS/COMPARTIR" in registry
                assert (tree / "DOCUMENTS/COMPARTIR").is_dir()
                service = next(entry.split("|") for entry in entries if "/SYSTEM/SERVICES/LANFILES.BEX" in entry)
                assert service[1] == "1", service
        else:
            if result["set_display_mode"]:
                assert "mode=auto" not in (config / "BOOTGFX.INI").read_text()
            assert (config / "DESKFACE.INI").read_text().strip() == "1"
        assert (tree / "SYSTEM/SERVICES/VISION.BEX").is_file()
        assert (tree / "SYSTEM/GRAPHICS.PAK").is_file()
        assert not (tree / "SYSTEM/SETUP").exists()

        wine = result["profile"] == "complete"
        tools = result["profile"] in {"complete", "typical"}
        if result["profile"] == "custom":
            tools = False  # run_wizard deselects the applications package
        assert (tree / "WINEGATE/BIN/WINE-LAUNCH.ELF").is_file() == wine
        assert (tree / "SYSTEM/PROGRAMS/USBPERF.BEX").is_file() == tools
        if wine:
            file_modes = {name.casefold(): mode for name, mode in json.loads(modes.read_text()).items()}
            assert file_modes["/opt/wine/bin/wine"] & 0o111
        print(status)
        print("Persistencia, componentes y archivos temporales verificados")


if __name__ == "__main__":
    main()
