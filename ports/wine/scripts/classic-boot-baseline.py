#!/usr/bin/env python3
"""Observe serial completion markers from a frozen QEMU disk.

Guest writes use a temporary overlay. Host times include emulator and storage costs.
"""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import time


def sha(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def process_cpu_seconds(proc):
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes

        api = ctypes.WinDLL('kernel32', use_last_error=True)
        api.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        api.OpenProcess.restype = wintypes.HANDLE
        api.GetProcessTimes.argtypes = (wintypes.HANDLE,) + (ctypes.POINTER(wintypes.FILETIME),) * 4
        api.GetProcessTimes.restype = wintypes.BOOL
        api.CloseHandle.argtypes = (wintypes.HANDLE,)
        handle = api.OpenProcess(0x1000, False, proc.pid)
        if not handle:
            return None
        try:
            created, exited, kernel, user = (wintypes.FILETIME() for _ in range(4))
            if api.GetProcessTimes(handle, ctypes.byref(created), ctypes.byref(exited),
                                   ctypes.byref(kernel), ctypes.byref(user)):
                return sum((t.dwHighDateTime << 32) | t.dwLowDateTime for t in (kernel, user)) / 10_000_000
        finally:
            api.CloseHandle(handle)
        return None
    try:
        fields = Path(f'/proc/{proc.pid}/stat').read_text().rsplit(')', 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf('SC_CLK_TCK')
    except (OSError, ValueError, IndexError):
        return None


@contextmanager
def qmp(address):
    with socket.create_connection(address, timeout=3) as monitor:
        with monitor.makefile('rwb') as connection:
            connection.readline()

            def execute(name, arguments=None):
                request = {'execute': name}
                if arguments:
                    request['arguments'] = arguments
                connection.write((json.dumps(request) + '\n').encode())
                connection.flush()
                while True:
                    line = connection.readline()
                    if not line:
                        raise OSError('QMP closed the connection')
                    reply = json.loads(line)
                    if 'error' in reply:
                        raise OSError(str(reply['error']))
                    if 'return' in reply:
                        return reply['return']

            execute('qmp_capabilities')
            yield execute


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--ram', type=int, required=True)
    p.add_argument('--cpu', default='pentium3')
    p.add_argument('--accel', choices=('tcg', 'whpx'), default='tcg')
    p.add_argument('--irqchip', choices=('default', 'on', 'off'),
                   help='PC interrupt controller mode (defaults to off for WHPX)')
    p.add_argument('--seconds', type=int, default=180)
    p.add_argument('--qemu', default='qemu-system-i386')
    p.add_argument('--disk-bus', choices=('ide', 'usb-uhci'), default='ide')
    p.add_argument('--video', choices=('std', 'vmware'), default='std')
    p.add_argument('--capture-ac97', action='store_true', help='attach an emulated AC97 device and capture playback to audio.wav')
    p.add_argument('--cpu-samples', type=int, default=0,
                   help='collect up to this many QMP register samples after target spawn (diagnostic, alters timing)')
    p.add_argument('--cpu-sample-interval', type=float, default=0.5,
                   help='minimum host seconds between diagnostic register samples')
    p.add_argument('--cpu-stack-words', type=int, default=0,
                   help='pause briefly and also inspect this many stack words per sample (0-128)')
    p.add_argument('--audio-backend', choices=('wav', 'dsound'), default='wav',
                   help='QEMU backend for AC97 captures; dsound uses QEMU monitor capture')
    p.add_argument('--until', default='[RAM:IDLE]', help='serial completion marker; not a functionality assertion')
    p.add_argument('--require', action='append', default=[], help='serial evidence required before accepting completion')
    a = p.parse_args()
    image = a.image.resolve(strict=True)
    out = a.out.resolve()
    if out.exists():
        p.error('use a new output directory')
    if (a.ram <= 0 or a.seconds <= 0 or a.cpu_samples < 0 or a.cpu_sample_interval <= 0 or
            not 0 <= a.cpu_stack_words <= 128 or (a.cpu_stack_words and not a.cpu_samples)):
        p.error('RAM, timeout and sample interval must be positive; sample count must be nonnegative')
    out.mkdir(parents=True)
    executable = shutil.which(a.qemu)
    if not executable:
        p.error('QEMU not found')
    before = sha(image)
    version = subprocess.check_output([executable, '--version'], text=True).splitlines()[0]
    serial = out / 'boot.log'
    disk = (['-drive', f'file={image},format=raw,if=ide'] if a.disk_bus == 'ide' else
            ['-drive', f'file={image},format=raw,if=none,id=osdisk',
             '-device', 'piix3-usb-uhci,id=usb',
             '-device', 'usb-storage,bus=usb.0,drive=osdisk,bootindex=1'])
    accel = 'tcg,thread=single' if a.accel == 'tcg' else a.accel
    irqchip = a.irqchip or ('off' if a.accel == 'whpx' else 'default')
    machine = ['-machine', 'pc,kernel-irqchip=' + irqchip] if irqchip != 'default' else []
    command = [executable, '-accel', accel, *machine, '-cpu', a.cpu, '-smp', '1',
               '-m', str(a.ram), '-snapshot', *disk,
               '-vga', a.video, '-display', 'none', '-serial', f'file:{serial}',
               '-monitor', 'none', '-nic', 'none', '-no-reboot', '-no-shutdown']
    qmp_address = None
    if a.capture_ac97 or a.cpu_samples:
        with socket.socket() as listener:
            listener.bind(('127.0.0.1', 0))
            qmp_address = listener.getsockname()
        command += ['-qmp', f'tcp:127.0.0.1:{qmp_address[1]},server=on,wait=off']
    if a.capture_ac97:
        audio = f'{a.audio_backend},id=ac97out'
        if a.audio_backend == 'wav':
            audio += f',path={out / "audio.wav"}'
        command += ['-audiodev', audio,
                    '-device', 'AC97,audiodev=ac97out']
    result = {'schema': 1, 'qemu': version, 'command': command,
              'image_sha256_before': before, 'ram_mib': a.ram, 'cpu': a.cpu,
              'accelerator': a.accel, 'irqchip': irqchip,
              'scope': 'virtual machine serial observations and host process CPU time',
              'completion_marker': a.until,
              'required_markers': a.require,
              'status': 'timeout', 'observations': [], 'ram_samples': [],
              'wine_application_metrics': None,
              'cpu_register_samples': [], 'cpu_sampling_errors': []}
    (out / 'command.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    started = time.monotonic()
    seen = set()
    next_cpu_sample = 0.0
    proc = None
    try:
        with (out / 'qemu.log').open('w') as error:
            proc = subprocess.Popen(command, stdout=error, stderr=subprocess.STDOUT,
                                    cwd=out if a.capture_ac97 else None)
            if a.capture_ac97 and a.audio_backend == 'dsound':
                deadline = time.monotonic() + 25
                while time.monotonic() < deadline:
                    try:
                        with qmp(qmp_address) as execute:
                            reply = execute('human-monitor-command',
                                           {'command-line': 'wavcapture audio.wav ac97out 44100 16 2'})
                            if any(not line.startswith('warning:') for line in reply.splitlines()):
                                raise RuntimeError(reply)
                            if not (out / 'audio.wav').exists():
                                raise RuntimeError('QEMU did not create the monitor WAV capture')
                        break
                    except (ConnectionError, TimeoutError):
                        if proc.poll() is not None:
                            raise
                        time.sleep(0.2)
                else:
                    raise RuntimeError('QMP unavailable for DirectSound capture')
            while time.monotonic() - started < a.seconds:
                log = serial.read_text(errors='replace') if serial.exists() else ''
                # Serial writes can split a number across polls. Wait until
                # the full marker line has arrived before sampling or stopping.
                complete_log = log[:log.rfind('\n') + 1]
                if (a.cpu_samples and '[WINE:STAGE] TARGET spawned' in complete_log and
                        len(result['cpu_register_samples']) < a.cpu_samples and
                        time.monotonic() >= next_cpu_sample):
                    next_cpu_sample = time.monotonic() + a.cpu_sample_interval
                    try:
                        with qmp(qmp_address) as execute:
                            if a.cpu_stack_words:
                                execute('stop')
                            try:
                                registers = execute('human-monitor-command', {'command-line': 'info registers'})
                                stack = None
                                esp = re.search(r'\bESP=([0-9a-fA-F]+)', registers)
                                if a.cpu_stack_words and esp:
                                    stack = execute('human-monitor-command',
                                        {'command-line': f'x /{a.cpu_stack_words}wx 0x{esp.group(1)}'})
                            finally:
                                if a.cpu_stack_words:
                                    execute('cont')
                        match = re.search(r'\bEIP=([0-9a-fA-F]+)', registers)
                        result['cpu_register_samples'].append({
                            'host_seconds': round(time.monotonic()-started, 3),
                            'eip': int(match.group(1), 16) if match else None,
                            'registers': registers, 'stack_words': stack})
                    except (OSError, ValueError) as exc:
                        result['cpu_sampling_errors'].append(str(exc))
                for line in complete_log.splitlines():
                    if line in seen:
                        continue
                    seen.add(line)
                    if any(marker in line for marker in ('[RAM:', '[WINE:', '[BKBOOT]', '[PANIC]',
                                                        '[CLASSIC', '[WINEMEM', '[AUDIO]', '[COMPAT:',
                                                        '[EVENTLOG]', '[DIRECTSOUND]', '[EXC:RAW]', '[AC97]')):
                        result['observations'].append({'host_seconds': round(time.monotonic()-started, 3), 'line': line})
                        if any(marker in line for marker in ('[RAM:IDLE]', '[WINE:DESKTOP] rootless start',
                                                              '[WINE:TIME] x-ready', '[WINE:TIME] first-surface',
                                                              '[WINE:STAGE] TARGET exited', '[AUDIO] QUALITY')):
                            result['observations'][-1]['host_qemu_cpu_seconds'] = process_cpu_seconds(proc)
                    match = re.search(r'\[RAM:([^]]+)\] (.*)', line)
                    if match:
                        result['ram_samples'].append({'stage': match[1], **{k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', match[2])}})
                if any(marker in log for marker in ('[PANIC]', 'PAGE FAULT', '[EARLY EXC]')):
                    result['status'] = 'guest-fault'
                    break
                if '[WINE] application failed' in log or '[CLASSIC] launch=0' in log:
                    result['status'] = 'workload-failed'
                    break
                if a.until in complete_log:
                    missing = [marker for marker in a.require if marker not in complete_log]
                    result['missing_markers'] = missing
                    result['status'] = 'workload-failed' if missing else 'marker-observed'
                    break
                if proc.poll() is not None:
                    result['status'] = 'qemu-exited'
                    result['exit_code'] = proc.returncode
                    break
                time.sleep(0.25)
    except (OSError, RuntimeError) as exc:
        result['status'] = 'capture-failed' if a.capture_ac97 else 'runner-error'
        result['error'] = str(exc)
    finally:
        if proc is not None:
            result['host_qemu_cpu_seconds'] = process_cpu_seconds(proc)
        if proc is not None and proc.poll() is None:
            if qmp_address:
                try:
                    with qmp(qmp_address) as execute:
                        if a.capture_ac97 and a.audio_backend == 'dsound':
                            execute('human-monitor-command', {'command-line': 'stopcapture 0'})
                        if result['status'] == 'timeout':
                            registers = execute('human-monitor-command', {'command-line': 'info registers'})
                            (out / 'timeout-registers.txt').write_text(registers, encoding='utf-8')
                        execute('quit')
                        proc.wait(timeout=8)
                except (OSError, ValueError, subprocess.TimeoutExpired):
                    pass
            if proc.poll() is None:
                proc.terminate()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        result['host_elapsed_seconds'] = round(time.monotonic() - started, 3)
        result['image_sha256_after'] = sha(image)
        result['source_image_unchanged'] = before == result['image_sha256_after']
        (out / 'result.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: result[k] for k in ('status', 'ram_mib', 'cpu', 'host_elapsed_seconds', 'source_image_unchanged')}))
    if result['status'] != 'marker-observed' or not result['source_image_unchanged']:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
