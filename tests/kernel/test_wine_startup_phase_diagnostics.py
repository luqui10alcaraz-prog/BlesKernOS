#!/usr/bin/env python3
"""Check that startup diagnostics preserve the control's Win32 imports."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPTS = Path(__file__).resolve().parents[2] / 'ports/wine/scripts'
sys.path.insert(0, str(SCRIPTS))
from startup_phase_diagnostics import PHASE_BUILD, PHASE_MODULES, check_phase_imports


class StartupPhaseDiagnosticsTest(unittest.TestCase):
    def test_notepad_can_import_ntdll_for_trace_only(self):
        old = {'imports': ['kernel32.dll', 'user32.dll'], 'delay_imports': [], 'forwarders': []}
        new = dict(old, imports=['kernel32.dll', 'ntdll.dll', 'user32.dll'])
        check_phase_imports('programs/notepad/notepad.exe.so', old, new)
        with self.assertRaisesRegex(ValueError, 'dependency change.*imports'):
            check_phase_imports('programs/explorer/explorer.exe.so', old, new)
        with self.assertRaisesRegex(ValueError, 'dependency change.*imports'):
            check_phase_imports('programs/notepad/notepad.exe.so', old, dict(new, imports=['ntdll.dll']))
        with self.assertRaisesRegex(ValueError, 'dependency change.*delay_imports'):
            check_phase_imports('programs/notepad/notepad.exe.so', old,
                                dict(new, delay_imports=['ole32.dll']))

    def test_unix_modules_do_not_need_pe_headers(self):
        check_phase_imports('dlls/win32u/win32u.so', None, None)
        with self.assertRaisesRegex(ValueError, 'missing Wine builtin'):
            check_phase_imports('dlls/ntdll/ntdll.dll.so', None, None)

    def test_stage_rejects_incomplete_diagnostic_manifest(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            base = work / 'base.img'
            base.touch()
            output = work / 'staged'
            manifest = {'profile': 'classic', 'build': PHASE_BUILD,
                        'startup_modules': dict.fromkeys(PHASE_MODULES[:-1], 'unused')}
            (work / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
            result = subprocess.run([sys.executable, str(SCRIPTS / 'classic-stage-startup.py'),
                                     '--base', str(base), '--build', str(work), '--out', str(output)],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn('completed Classic --startup-phase-diagnostics build', result.stderr)
            self.assertFalse(output.exists())


if __name__ == '__main__':
    unittest.main()
