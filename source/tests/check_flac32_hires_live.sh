#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export UBSAN_OPTIONS=halt_on_error=1
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c ports/s31/wav_source.c tests/test_hires_flac_resident.c -o "$T/test"
for block in 256 512 1024; do
  python3 - "$T/in.raw" <<'PY'
import random,sys
r=random.Random(384032)
with open(sys.argv[1],'wb') as f: f.write(r.randbytes((384000+13)*8))
PY
  flac -f -s --lax -0 --blocksize="$block" --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=2 --bps=32 --sample-rate=384000 -o "$T/in.flac" "$T/in.raw"
  "$T/test" "$T/in.flac" "$T/in.raw" wide
done

# Larger normal encoder blocks; use real compressed musical waveform geometry
# (synthetic host-only PCM, not a recording and not embedded in firmware).
for block in 2048 4096; do
  python3 - "$T/in.raw" <<'MUSIC'
import math,struct,sys
with open(sys.argv[1],'wb') as f:
    for n in range(384013):
        t=n/384000
        a=int(1000000000*(0.55*math.sin(2*math.pi*220*t)+0.23*math.sin(2*math.pi*329.63*t)+0.15*math.sin(2*math.pi*440*t)))
        b=int(900000000*(0.55*math.sin(2*math.pi*261.63*t)+0.23*math.sin(2*math.pi*392*t)+0.15*math.sin(2*math.pi*523.25*t)))
        f.write(struct.pack('<ii',a,b))
MUSIC
  flac -f -s --lax -8 --blocksize="$block" --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=2 --bps=32 --sample-rate=384000 -o "$T/in.flac" "$T/in.raw"
  "$T/test" "$T/in.flac" "$T/in.raw" wide
done
