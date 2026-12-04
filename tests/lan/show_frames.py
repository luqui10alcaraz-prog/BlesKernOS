#!/usr/bin/env python3
"""Print ARP and TCP summaries from a QEMU filter-dump pcap."""
import argparse
from pathlib import Path
import socket
import struct

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("capture", type=Path)
args = parser.parse_args()
raw = args.capture.read_bytes()
if raw[:4] == b"\xd4\xc3\xb2\xa1":
    endian = "<"
elif raw[:4] == b"\xa1\xb2\xc3\xd4":
    endian = ">"
else:
    raise ValueError("unsupported pcap")
p = 24
while p + 16 <= len(raw):
    sec, usec, size, original = struct.unpack_from(endian + "IIII", raw, p)
    p += 16
    frame = raw[p:p+size]
    p += size
    if len(frame) < 14:
        continue
    mac = lambda v: ":".join(f"{b:02x}" for b in v)
    eth = int.from_bytes(frame[12:14], "big")
    ip = lambda v: socket.inet_ntoa(v)
    if eth == 0x0806 and len(frame) >= 42:
        print(f"{sec}.{usec:06d} ARP op={int.from_bytes(frame[20:22], 'big')} "
              f"{ip(frame[28:32])} {mac(frame[22:28])} -> {ip(frame[38:42])}")
    elif eth == 0x0800 and len(frame) >= 34 and frame[23] == 6:
        offset = 14 + (frame[14] & 15) * 4
        if len(frame) < offset + 20:
            continue
        source, dest, seq, ack = struct.unpack_from("!HHII", frame, offset)
        header = (frame[offset+12] >> 4) * 4
        total = int.from_bytes(frame[16:18], "big")
        payload = max(0, total-(offset-14)-header)
        flags = frame[offset+13]
        print(f"{sec}.{usec:06d} TCP {ip(frame[26:30])}:{source} -> "
              f"{ip(frame[30:34])}:{dest} flags={flags:02x} seq={seq} ack={ack} "
              f"bytes={payload} mac={mac(frame[6:12])}->{mac(frame[:6])}")
