#!/usr/bin/env python3
"""Create the optional MYYLIB.IDX at the root of a FAT32/exFAT music card.
Only writes the index file, never music files or raw sectors. Python 3.8+.
"""
import argparse
import os
from pathlib import Path
import struct
import zlib

MAX_TRACKS = 16384
MAX_NAME_BYTES = 2 * 1024 * 1024
MAX_DEPTH = 16
NAME = 'MYYLIB.IDX'


def build(root):
    root = Path(root).resolve(strict=True)
    if not root.is_dir():
        raise ValueError('Choose the music card root directory')
    records = bytearray()
    count = names = skipped = 0
    def fail(err):
        raise err
    for folder, dirs, files in os.walk(root, topdown=True, onerror=fail, followlinks=False):
        here = Path(folder)
        depth = len(here.relative_to(root).parts)
        dirs[:] = sorted((d for d in dirs if not (here / d).is_symlink() and d not in ('$RECYCLE.BIN', 'System Volume Information', '.Trashes', '.Spotlight-V100')), key=str.casefold)
        if depth + 1 >= MAX_DEPTH:
            skipped += len(dirs)
            dirs.clear()
        for name in sorted(files, key=str.casefold):
            p = here / name
            if p.suffix.lower() not in ('.wav', '.flac', '.mp3') or p.is_symlink():
                continue
            size = p.stat().st_size
            if not size:
                skipped += 1
                continue
            parts = p.relative_to(root).parts
            raw = '/'.join(parts).encode('utf-8')
            if len(raw) > 4095 or len(parts) > MAX_DEPTH or any(not 0 < len(part.encode('utf-8')) <= 765 or any(ord(c) < 32 or ord(c) == 127 or c in '\\:' for c in part) for part in parts):
                raise ValueError(f'Path unsupported by firmware: {p}')
            if count == MAX_TRACKS or names + len(raw) + 1 > MAX_NAME_BYTES:
                raise ValueError('Firmware index capacity exceeded; old index left unchanged')
            records += struct.pack('<HQ', len(raw), size) + raw
            count += 1
            names += len(raw) + 1
    if not count:
        raise ValueError('No supported WAV/FLAC/MP3 files; old index left unchanged')
    payload = struct.pack('<8sII', b'MYYLIDX1', count, zlib.crc32(records)) + records
    dst = root / NAME
    # Do not overwrite a symlink or a preexisting unrelated temporary file.
    tmp = root / 'MYYLIB.TMP'
    with tmp.open('xb') as f:
        f.write(payload)
        f.flush()
        os.fsync(f.fileno())
    try:
        os.replace(tmp, dst)
    except BaseException:
        tmp.unlink()
        raise
    return count, len(payload), skipped, dst


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('root', nargs='?', help='TF card root, e.g. E:/')
    args = ap.parse_args()
    root = args.root or input('TF card root (e.g. E:/): ').strip().strip('"')
    if not root:
        ap.error('Card root required')
    try:
        count, size, skipped, path = build(root)
    except (OSError, ValueError) as exc:
        ap.exit(1, f'ERROR: {exc}\n')
    print(f'OK: {count} tracks, {size} bytes, skipped {skipped}: {path}')
    print('Safely eject the card. Rebuild after adding, deleting, or renaming music.')


if __name__ == '__main__':
    main()
