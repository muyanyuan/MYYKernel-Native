#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
python3 - "$T" <<'PY'
import sys,random,struct,zlib
from pathlib import Path
p=Path(sys.argv[1]);r=random.Random(145)
for name in ['a','b']:
    with (p/(name+'.raw')).open('wb') as f:
        for _ in range(12288*2):f.write(r.getrandbits(24).to_bytes(3,'little'))
# Real uncompressed PNG PICTURE with >64 KiB of incompressible payload.
def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
w=h=192
pix=b''.join(b'\0'+bytes(r.getrandbits(8) for _ in range(w*3)) for _ in range(h))
(p/'cover.png').write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(pix))+chunk(b'IEND',b''))
PY
for n in a b; do flac -f -s --force-raw-format --endian=little --sign=signed --channels=2 --bps=24 --sample-rate=48000 --blocksize=4096 --no-padding --no-seektable -o "$T/$n.flac" "$T/$n.raw"; done
metaflac --import-picture-from="$T/cover.png" --dont-use-padding "$T/b.flac"
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Wno-misleading-indentation -fsanitize=undefined -DMYY_FLAC_CONTINUOUS=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_flac_targeted.c -o "$T/test"
"$T/test" "$T/a.flac" "$T/b.flac" "$T/b.raw"
