#!/usr/bin/env python3
"""Deterministic low-amplitude PCM for DIGITAL384; not an analog listening test."""
import argparse
import json
from pathlib import Path
import wave
import zlib

def pattern(bits):
    raw, slots = bytearray(), bytearray()
    for i in range(65521):
        for v in (((i * 8191 + 17) % 131071) - 65535,
                  ((i * 12289 + 53) % 131071) - 65535):
            if bits == 32:
                # Deliberately exercise low eight bits, including signed samples.
                v = v * 256 + ((i * 137 + 91) & 255)
            b = v.to_bytes(bits // 8, 'little', signed=True)
            raw.extend(b)
            slots.extend(b'\0' * (4 - bits // 8) + b)
    return bytes(raw), bytes(slots)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--rate', type=int, choices=(352800, 384000), default=384000)
    p.add_argument('--bits', type=int, choices=(24, 32), default=24)
    p.add_argument('--seconds', type=int, default=62, metavar='1..600')
    p.add_argument('--output', type=Path)
    a = p.parse_args()
    if not 1 <= a.seconds <= 600:
        p.error('--seconds must be 1..600')
    path = a.output or Path(f'MYY_{a.rate}_{a.bits}b_stereo_{a.seconds}s_STRESS.wav')
    frames = a.rate * a.seconds
    raw, slots = pattern(a.bits)
    align = 2 * (a.bits // 8)
    data_crc = slot_crc = 0
    remaining = frames
    with wave.open(str(path), 'wb') as f:
        f.setparams((2, a.bits // 8, a.rate, frames, 'NONE', 'not compressed'))
        while remaining:
            take = min(remaining, 65521)
            rb, sb = raw[:take*align], slots[:take*8]
            f.writeframesraw(rb)
            data_crc = zlib.crc32(rb, data_crc)
            slot_crc = zlib.crc32(sb, slot_crc)
            remaining -= take
    manifest = dict(file=path.name, rate=a.rate, bits=a.bits, channels=2,
                    seconds=a.seconds, frames=frames, retired=frames,
                    data_crc=f'{data_crc:08x}', slot_crc=f'{slot_crc:08x}',
                    underrun=0, crc_err=0, irq_fault=0,
                    scope='DIGITAL_ONLY_EXPECTED_NOT_DEVICE_RESULT')
    path.with_suffix('.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(manifest, indent=2))

if __name__ == '__main__':
    main()
