#!/usr/bin/env python3
"""Reproducibility, dependency closure and preservation tests for packaging."""
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parents[1] / 'scripts'


def module(name):
    spec = importlib.util.spec_from_file_location(name, SCRIPTS / (name + '.py'))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


audit = module('classic-audit')
package = module('classic-package')
stage = module('classic-stage-built-runtime')
summary = module('classic-summarize')


class ClassicTests(unittest.TestCase):
    def test_sampled_physical_memory_is_not_summed_rss_or_virtual(self):
        result = summary.summarize('''[WINEMEM] stage=baseline pid=0 status=0 heap_pages=10 vm_pages=2 system_bytes=1
[WINEMEM] stage=open pid=0 status=0 heap_pages=12 vm_pages=5 system_bytes=999999
[WINEMEM] stage=open pid=7 status=0 rss=7 virtual=2000000000
[WINEMEM] stage=open pid=8 status=0 rss=7 virtual=2000000000
[WINE:TIME] first-surface ms=1234 title=notepad.exe
[CLASSIC] DONE observations-only
''')
        self.assertEqual(result['global_samples'][1]['physical_increment_bytes'], 5*4096)
        self.assertEqual(result['sampled_max_physical_bytes'], 17*4096)
        self.assertIsNone(result['exact_peak'])
        self.assertIsNone(result['functional_response'])
        self.assertEqual(result['first_surfaces'][0]['ms_from_launcher_start'], 1234)

    def test_pe_imports_and_delay_imports(self):
        data = bytearray(1024)
        data[:2] = b'MZ'
        struct.pack_into('<I', data, 0x3c, 0x80)
        data[0x80:0x84] = b'PE\0\0'
        struct.pack_into('<HH', data, 0x84, 0x14c, 1)
        struct.pack_into('<H', data, 0x94, 224)
        opt = 0x98
        struct.pack_into('<H', data, opt, 0x10b)
        struct.pack_into('<I', data, opt + 60, 512)
        struct.pack_into('<I', data, opt + 92, 16)
        struct.pack_into('<II', data, opt + 96, 0x1080, 112)
        struct.pack_into('<II', data, opt + 104, 0x1000, 40)
        struct.pack_into('<II', data, opt + 96 + 13*8, 0x1040, 64)
        struct.pack_into('<4I', data, opt + 224 + 8, 512, 0x1000, 512, 512)
        struct.pack_into('<I', data, 512 + 12, 0x1100)
        struct.pack_into('<II', data, 576, 1, 0x1120)
        struct.pack_into('<I', data, 640 + 20, 2)
        struct.pack_into('<I', data, 640 + 28, 0x10a8)
        struct.pack_into('<II', data, 680, 0x10b0, 0x11b0)
        data[688:705] = b'KERNELBASE.Sleep\0'
        data[768:781] = b'KERNEL32.dll\0'
        data[800:811] = b'WINMM.dll\0\0'
        result = audit.binary_info(data)
        self.assertEqual(result['imports'], ['kernel32.dll'])
        self.assertEqual(result['delay_imports'], ['winmm.dll'])
        self.assertEqual(result['forwarders'], ['KERNELBASE.Sleep'])
        struct.pack_into('<I', data, 524, 0x9000)
        with self.assertRaises(ValueError):
            audit.binary_info(data)

    def test_component_closure_and_cycles(self):
        config = {'components': {'runtime': {'requires': []}, 'sdk': {'requires': ['runtime']}}}
        self.assertEqual(package.resolve(config, ['sdk']), {'sdk', 'runtime'})
        config['components']['runtime']['requires'] = ['sdk']
        with self.assertRaises(ValueError):
            package.resolve(config, ['sdk'])
        with self.assertRaises(ValueError):
            package.resolve(config, ['missing'])

    def test_optional_d3dx_dependency_from_elf_builtin(self):
        optional = {'path': '/OPT/WINE/lib/wine/i386-unix/d3dx9_43.dll.so'}
        retained = {'path': '/OPT/WINE/lib/wine/i386-unix/ddraw.dll.so',
                    'binary': {'wine_builtin': {'imports': [], 'delay_imports': ['d3dx9_43.dll']}}}
        inventory = {'files': [optional, retained], 'wine_builtin_imports_scanned': True}
        with self.assertRaisesRegex(ValueError, 'statically imports omitted modules'):
            package.select_records(inventory, {'runtime'})
        retained['binary']['wine_builtin'] = {'forwarders': ['D3DX9_43.#5']}
        with self.assertRaisesRegex(ValueError, 'statically imports omitted modules'):
            package.select_records(inventory, {'runtime'})
        self.assertEqual(package.select_records(inventory, {'runtime', 'd3dx9'}),
                         ([optional, retained], []))

    def test_compiled_profile_rejects_excluded_dxgi_and_imports(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            with self.assertRaisesRegex(ValueError, 'disabled module remains'):
                stage.stage_files(root, {'files': [
                    {'path': 'opt/wine/lib/wine/i386-unix/dxgi.dll.so'}]},
                    'classic', ['dxgi'])
            path = 'opt/wine/lib/wine/i386-unix/example.dll.so'
            (root / path).parent.mkdir(parents=True)
            (root / path).touch()
            manifest = {'files': [{'path': path, 'binary': {
                'wine_builtin': {'delay_imports': ['dxgi.dll']}}}]}
            with self.assertRaisesRegex(ValueError, 'depends on a disabled module'):
                stage.stage_files(root, manifest, 'classic', ['dxgi'])

    def test_full_preserved_classic_addons_and_stale_audit_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            source = folder / 'original'
            root = source / 'rootfs'
            entries = {'opt/wine/bin/wine': b'loader', 'opt/wine/bin/wineserver': b'server',
                       'opt/wine/include/wine/test.h': b'header',
                       'opt/wine/lib/wine/i386-unix/libwinecrt0.a': b'archive',
                       'opt/wine/lib/wine/i386-windows/ntdll.dll': b'NT internals',
                       'opt/wine/lib/wine/i386-windows/d3d11.dll': b'dynamic runtime retained',
                       'opt/wine/share/man/man1/wine.1': b'manual'}
            for path, content in entries.items():
                target = root / path
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(content)
            (source / 'licenses').mkdir()
            (source / 'licenses/LICENSE').write_text('license fixture')
            original = audit.audit(root)
            self.assertEqual(original, audit.audit(root))
            baseline = folder / 'audit.json'
            baseline.write_text(json.dumps(original))

            def build(profile, name, *extra):
                return subprocess.run([sys.executable, str(SCRIPTS / 'classic-package.py'),
                    '--package', str(source), '--audit', str(baseline), '--profile', profile,
                    '--out', str(folder / name), *extra], capture_output=True, text=True)

            self.assertEqual(build('full', 'full').returncode, 0)
            for path, content in entries.items():
                self.assertEqual((folder / 'full/rootfs' / path).read_bytes(), content)
            self.assertEqual(build('classic', 'classic').returncode, 0)
            for path in entries:
                self.assertEqual((folder / 'classic/rootfs' / path).exists(), package.component(path) == 'runtime')
            self.assertTrue((folder / 'classic/licenses/LICENSE').is_file())
            self.assertEqual(build('core', 'addons', '--with-component', 'sdk', '--with-component', 'manuals').returncode, 0)
            self.assertEqual(audit.audit(folder / 'addons/rootfs')['logical_bytes'], original['logical_bytes'])
            self.assertEqual(original, audit.audit(root))
            self.assertNotEqual(build('classic', 'classic').returncode, 0, 'must reject existing destination')
            (root / 'opt/wine/bin/wine').write_bytes(b'stale loader')
            failed = build('classic', 'stale')
            self.assertNotEqual(failed.returncode, 0)
            self.assertTrue((folder / 'stale/INCOMPLETE').is_file())


if __name__ == '__main__':
    unittest.main()
