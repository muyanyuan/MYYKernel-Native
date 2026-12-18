#!/usr/bin/env python3
"""Compare ordinary PC file contents with MYYK FS FILE log (no disk writes)."""
import argparse
import pathlib
import zlib
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('file', type=pathlib.Path)
a = p.parse_args()
with a.file.open('rb') as f:
    f.seek(0, 2)
    size = f.tell()
    f.seek(0)
    head = f.read(1024)
    f.seek(max(0, size - 512))
    tail = f.read(512)
print(f'SIZE_HI={size >> 32} SIZE_LO={size & 0xffffffff} HEAD_BYTES={len(head)} HEAD_CRC={zlib.crc32(head):08x} TAIL_BYTES={len(tail)} TAIL_CRC={zlib.crc32(tail):08x}')

with a.file.open('rb') as f:
    crc = 0
    while chunk := f.read(1024 * 1024):
        crc = zlib.crc32(chunk, crc)
print(f'BYTES={size} CRC32={crc:08x}')
