#!/usr/bin/env python3
"""Drive the pointer/modes fixture in a disposable AC97-capture QEMU run."""
import argparse
import json
from pathlib import Path
import re
import socket
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run', type=Path)
    parser.add_argument('--timeout', type=float, default=100)
    args = parser.parse_args()
    deadline = time.monotonic() + args.timeout
    command_file = args.run / 'command.json'
    while not command_file.exists() and time.monotonic() < deadline:
        time.sleep(0.05)
    command = json.loads(command_file.read_text(encoding='utf-8'))['command']
    address = command[command.index('-qmp') + 1].split(',', 1)[0]
    if not address.startswith('tcp:127.0.0.1:'):
        parser.error('expected a local QMP endpoint')
    port = int(address.rsplit(':', 1)[-1])
    while True:
        try:
            monitor = socket.create_connection(('127.0.0.1', port), 2)
            break
        except ConnectionRefusedError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.05)

    acted = set()
    log = args.run / 'boot.log'
    with monitor, monitor.makefile('rwb') as wire:
        wire.readline()

        def call(name, arguments=None):
            message = {'execute': name, 'arguments': arguments or {}}
            wire.write((json.dumps(message) + '\n').encode())
            wire.flush()
            while True:
                reply = json.loads(wire.readline())
                if 'error' in reply:
                    raise RuntimeError(reply['error'])
                if 'return' in reply:
                    return

        call('qmp_capabilities')
        while time.monotonic() < deadline:
            contents = log.read_text(errors='replace') if log.exists() else ''
            for cycle in re.findall(r'\[COMPAT:POINTER\] CENTER cycle=(\d+)', contents):
                if cycle in acted:
                    continue
                call('human-monitor-command', {'command-line': 'mouse_move 35 0'})
                acted.add(cycle)
            summary = re.search(r'\[COMPAT:POINTER\] checked=(\d+) expected=(\d+)', contents)
            if summary:
                print('\n'.join(line for line in contents.splitlines()
                                if line.startswith(('[COMPAT:MODES]', '[COMPAT:POINTER]'))))
                return 0 if len(acted) == 12 and summary[1] == summary[2] and (
                    '[COMPAT:MODES] 400x300=1 640x480=1 restore=1' in contents) else 1
            time.sleep(0.04)
    return 2


if __name__ == '__main__':
    raise SystemExit(main())
