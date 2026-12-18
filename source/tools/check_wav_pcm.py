#!/usr/bin/env python3
"""Independent RIFF PCM validator and original low-amplitude test WAV generator.
Checks source bytes and little-endian 32-bit stereo DMA slot bytes, excluding
prefix, EOF padding, and extra silence. No third-party dependencies.
"""
import argparse
import math
import struct
import wave
import zlib
from pathlib import Path

RATES = (32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000)
PCM_GUID = bytes.fromhex('0100000000001000800000aa00389b71')


def info(f):
    h = f.read(12)
    if len(h) != 12 or h[:4] != b'RIFF' or h[8:] != b'WAVE':
        raise ValueError('not little-endian RIFF/WAVE')
    end = struct.unpack_from('<I', h, 4)[0] + 8
    f.seek(0, 2)
    if end > f.tell():
        raise ValueError('truncated RIFF')
    fmt = data = None
    pos = 12
    while pos + 8 <= end:
        f.seek(pos)
        tag, n = struct.unpack('<4sI', f.read(8))
        start = pos + 8
        pos = start + n + (n & 1)
        if pos > end:
            raise ValueError('truncated chunk')
        if tag == b'fmt ':
            if fmt is not None or n < 16:
                raise ValueError('bad fmt')
            p = f.read(min(n, 40))
            codec, channels, rate, avg, align, bits = struct.unpack_from('<HHIIHH', p)
            if codec == 0xfffe:
                if n < 40 or p[24:40] != PCM_GUID or struct.unpack_from('<H', p, 18)[0] != bits:
                    raise ValueError('unsupported extensible PCM')
            elif codec != 1:
                raise ValueError('not PCM')
            if channels not in (1, 2) or rate not in RATES or bits not in (16, 24, 32) or align != channels * (bits // 8) or avg != rate * align:
                raise ValueError('unsupported geometry')
            fmt = rate, bits, channels, align
        elif tag == b'data':
            if data is not None:
                raise ValueError('duplicate data')
            data = start, n
        if fmt and data:
            rate, bits, channels, align = fmt
            offset, length = data
            if not length or length % align:
                raise ValueError('incomplete frames')
            return rate, bits, channels, align, offset, length
    raise ValueError('missing chunks')


def check(path):
    with open(path, 'rb') as f:
        rate, bits, ch, align, offset, n = info(f)
        f.seek(offset)
        data_crc = slots_crc = 0
        left = n
        width = bits // 8
        while left:
            raw = f.read(min(left, align * 4096))
            if not raw or len(raw) % align:
                raise ValueError('truncated PCM')
            left -= len(raw)
            data_crc = zlib.crc32(raw, data_crc)
            # 32-bit left-aligned little endian: low bytes are zero.
            slots = bytearray()
            pad = b'\0' * (4 - width)
            for i in range(0, len(raw), align):
                l = pad + raw[i:i+width]
                r = l if ch == 1 else pad + raw[i+width:i+2*width]
                slots += l + r
            slots_crc = zlib.crc32(slots, slots_crc)
        result = f'RATE={rate} BITS={bits} CH={ch} FRAMES={n//align} DATA_CRC={data_crc:08x} SLOT_CRC={slots_crc:08x}'
        print(f'{path}: {result}')
        return result


def generate(root):
    root = Path(root)
    for rate, bits, frames in [(48000, 16, 192013), (192000, 24, 1920031)]:
        dest = root / f'{rate//1000}k_{bits}bit' / 'MYYPLAY.WAV'
        dest.parent.mkdir(parents=True, exist_ok=True)
        width = bits // 8
        peak = int(((1 << (bits-1))-1) * 0.05)  # <= -26 dBFS
        with wave.open(str(dest), 'wb') as f:
            f.setnchannels(2); f.setsampwidth(width); f.setframerate(rate)
            block = bytearray()
            for i in range(frames):
                envelope = min(1., i / (rate * .02), (frames-1-i) / (rate*.02))
                # Distinct L/R sine frequencies, original diagnostic audio.
                for freq in (440, 660):
                    x = round(peak * envelope * math.sin(2*math.pi*freq*i/rate))
                    block += x.to_bytes(width, 'little', signed=True)
                if len(block) >= 65536:
                    f.writeframesraw(block); block.clear()
            if block:
                f.writeframesraw(block)
        check(dest)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('file', nargs='?'); p.add_argument('--generate', metavar='DIRECTORY')
    a = p.parse_args()
    if a.generate:
        generate(a.generate)
    elif a.file:
        check(a.file)
    else:
        p.error('provide a WAV file or --generate DIRECTORY')
