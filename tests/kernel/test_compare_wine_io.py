#!/usr/bin/env python3
"""Exercise the evidence comparator without local build artifacts."""
import json
import tempfile
import unittest
from pathlib import Path

from compare_wine_io import ARTIFACT_KEYS, COUNTERS, compare

def make_run(folder, *, kernel="k", base="same", disk="ide", ram=192, result="PASS",
             fixture="fixture", count=10, end_count=25, complete=True):
    folder.mkdir()
    meta = {k: "same" for k in ARTIFACT_KEYS}
    meta.update(kernel_sha256=kernel, kernel_elf_sha256=kernel+"-elf", base_image_sha256=base,
                disk_bus=disk, fresh_prefix=False, swap_mib=0,
                swap_image_sha256=None, fixture_sha256=fixture)
    def sample(n):
        return {"host_qemu_cpu_seconds": n,
                "query_blockstats": [{"device": "ide0-hd0" if disk=="ide" else "osdisk",
                "stats": {k:n for k in COUNTERS}}]}
    r = dict(result=result, ram_mib=ram, smp=1, accel="tcg", cpu="pentium3",
             disk_bus=disk, fresh_prefix=False,
             cycles=[dict(first_surface_ms=1234,
                          normal_close_to_launcher_cleanup_host_seconds=3.0,
                          keyboard_clipboard_verified=complete,
                          normal_exit_code=0, close_memory_samples_complete=True)],
             first_launch_resources={"launch_marker":sample(count),
                                     "first_surface_marker":sample(end_count)},
             samples={"global_samples":[dict(stage=s,physical_pages_bytes=4096)
                     for s in ("baseline","open-1","closed-1","closed-late-1")]})
    (folder/"artifacts.json").write_text(json.dumps(meta))
    (folder/"result.json").write_text(json.dumps(r))
    (folder/"boot.log").write_text("[WINE:TIME] first-surface ms=1234 title=notepad.exe\n")

class CompareTests(unittest.TestCase):
    def pair(self, **kwargs):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        a,b=Path(tmp.name)/"a",Path(tmp.name)/"b"
        make_run(a)
        make_run(b,**kwargs)
        return a,b

    def test_subtract_before_compare(self):
        a,b=self.pair(count=20,end_count=30)
        m=compare(a,b,[])["metrics"]["wr_operations"]
        self.assertEqual((m["control"],m["candidate"],m["delta"]),(15,10,-5))

    def test_kernel_difference_requires_declaration(self):
        a,b=self.pair(kernel="new")
        with self.assertRaisesRegex(ValueError,"uncontrolled differences"):
            compare(a,b,[])
        self.assertEqual(set(compare(a,b,["kernel"])["declared_differences"]),
                         {"kernel_sha256","kernel_elf_sha256"})

    def test_bus_difference_requires_declaration(self):
        a,b=self.pair(disk="usb-uhci")
        with self.assertRaisesRegex(ValueError,"disk_bus"):
            compare(a,b,[])
        self.assertEqual(set(compare(a,b,["disk_bus"])["declared_differences"]),
                         {"disk_bus"})

    def test_fixture_and_ram_mismatch(self):
        a,b=self.pair(fixture="other",ram=128,kernel="new")
        with self.assertRaisesRegex(ValueError,"fixture_sha256, ram_mib"):
            compare(a,b,["kernel"])

    def test_wrong_surface(self):
        a,b=self.pair()
        (b/"boot.log").write_text("[WINE:TIME] first-surface ms=1234 title=conhost.exe\n")
        with self.assertRaisesRegex(ValueError,"Notepad first-surface"):
            compare(a,b,[])

    def test_interactive_metrics_and_mismatch(self):
        a,b=self.pair()
        def add_timing(p,ms):
            f=p/"result.json"
            r=json.loads(f.read_text())
            r["cycles"][0]["interactive_timing"]={
                "launch_observed_to_first_typed_glyph_host_ms":ms,
                "first_key_to_glyph_host_ms":100,
                "method":"same observation"}
            f.write_text(json.dumps(r))
        add_timing(b,2000)
        with self.assertRaisesRegex(ValueError,"interactive_timing_method"):
            compare(a,b,[])
        add_timing(a,2500)
        self.assertEqual(compare(a,b,[])["metrics"]["launch_observed_to_first_typed_glyph_host_ms"]["delta"],-500)

    def test_invalid_run(self):
        for kw in (dict(result="FAIL"),dict(complete=False),
                   dict(count=30,end_count=20)):
            with self.subTest(**kw):
                a,b=self.pair(**kw)
                with self.assertRaises(ValueError):
                    compare(a,b,[])

if __name__ == "__main__":
    unittest.main()
