#!/usr/bin/env python3
"""Generate two adjacent, phase-continuous low-amplitude PCM24 WAV files.
Use a fresh test folder; verify actual catalog order before playback.
"""
from pathlib import Path
import argparse
import math
import wave

p = argparse.ArgumentParser()
p.add_argument('output', type=Path, nargs='?', default=Path('MYY-CROSS-TEST'))
p.add_argument('--aligned', action='store_true', help='use exact 256-frame first boundary')
a = p.parse_args()
a.output.mkdir(parents=True, exist_ok=True)
rate = 44100
first = (rate * 12 // 256) * 256 + (0 if a.aligned else 137)
second = rate * 8
for name, start, frames in [('MYY-CROSS-01.wav', 0, first), ('MYY-CROSS-02.wav', first, second)]:
    with wave.open(str(a.output / name), 'wb') as w:
        w.setparams((2, 3, rate, frames, 'NONE', 'not compressed'))
        for pos in range(start, start + frames, 4096):
            buf = bytearray()
            for i in range(pos, min(pos + 4096, start + frames)):
                # Continuous 440Hz sine at -24 dBFS, no reset at the track boundary.
                v = round(0.0630957 * 8388607 * math.sin(2 * math.pi * 440 * i / rate))
                x = v.to_bytes(3, 'little', signed=True)
                buf.extend(x + x)
            w.writeframesraw(buf)
    print(f'{name}: {frames} frames at {rate} Hz (stereo PCM24)')
print(f'Total {first + second} frames; first boundary mod 256 = {first % 256}')
