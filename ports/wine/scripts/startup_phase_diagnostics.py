"""Build and stage the modules used by the Classic startup phase trace."""
from pathlib import Path
import shutil
import subprocess
import tempfile


PHASE_BUILD = 'startup phase diagnostics completed'
PHASE_MODULES = (
    'dlls/ntdll/ntdll.so',
    'dlls/ntdll/ntdll.dll.so',
    'dlls/user32/user32.dll.so',
    'dlls/win32u/win32u.so',
    'dlls/winex11.drv/winex11.so',
    'programs/explorer/explorer.exe.so',
    'programs/notepad/notepad.exe.so',
)


def copy_runpath(module, previous):
    """Apply the staged module's search path to a disposable copy of the build."""
    with tempfile.TemporaryDirectory() as directory:
        control = Path(directory) / 'control.so'
        control.write_bytes(previous)
        candidate = Path(directory) / module.name
        shutil.copyfile(module, candidate)
        path = subprocess.check_output(['patchelf', '--print-rpath', control], text=True).rstrip('\n')
        if path:
            dynamic = subprocess.check_output(['readelf', '-d', control], text=True)
            command = ['patchelf', '--force-rpath'] if '(RPATH)' in dynamic else ['patchelf']
            command.extend(('--set-rpath', path, candidate))
        else:
            command = ['patchelf', '--remove-rpath', candidate]
        subprocess.run(command, check=True)
        return candidate.read_bytes()


def check_phase_imports(source, old, new):
    """Allow Notepad's read-only NTDLL debug import and keep all other PE dependencies."""
    unix_only = ('dlls/ntdll/ntdll.so', 'dlls/win32u/win32u.so', 'dlls/winex11.drv/winex11.so')
    if source in unix_only and not old and not new:
        return
    if not old or not new:
        raise ValueError(f'missing Wine builtin: {source}')
    for key in ('imports', 'delay_imports', 'forwarders'):
        previous, candidate = old[key], new[key]
        if (source == 'programs/notepad/notepad.exe.so' and key == 'imports' and
                'ntdll.dll' not in previous and 'ntdll.dll' in candidate):
            # NTDLL is mapped before import fixup in every Wine process.
            candidate = candidate.copy()
            candidate.remove('ntdll.dll')
        if previous != candidate:
            raise ValueError(f'Windows dependency change in {source}: {key}')
