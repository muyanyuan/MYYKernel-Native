#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export UBSAN_OPTIONS=halt_on_error=1
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c ports/s31/wav_source.c tests/test_hires_flac_resident.c -o "$T/test"
for rate in 88200 96000 176400 192000 352800 384000; do
  for bits in 16 24; do
    python3 - "$T/in.raw" "$rate" "$bits" <<'PY'
import random,sys
p,rate,bits=sys.argv[1:];rate,bits=int(rate),int(bits);r=random.Random(156)
with open(p,'wb') as f:
    for i in range(rate+13):
        for c in range(2):f.write(r.getrandbits(bits).to_bytes(bits//8,'little'))
PY
    flac -f -s --lax -0 --blocksize=1024 --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=2 --bps="$bits" --sample-rate="$rate" -o "$T/in.flac" "$T/in.raw"
    "$T/test" "$T/in.flac" "$T/in.raw"
  done
done

# Compressed LPC/tone and mono samples, plus smaller block geometry.
for block in 256 512 1024; do
  ffmpeg -nostdin -v error -f lavfi -i 'sine=frequency=997:sample_rate=384000:duration=1' -ac 1 -f s24le -y "$T/tone.raw"
  flac -f -s --lax -8 --blocksize="$block" --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=1 --bps=24 --sample-rate=384000 -o "$T/tone.flac" "$T/tone.raw"
  "$T/test" "$T/tone.flac" "$T/tone.raw"
done

# Common large blocks, high entropy and compressed stereo at 384 kHz.
for block in 576 2048 4096 4608; do
  for level in 0 8; do
    if [ "$level" = 0 ]; then
      python3 - "$T/large.raw" <<'LARGE'
import random,sys
r=random.Random(158)
with open(sys.argv[1],'wb') as f:
    f.write(r.randbytes((384000+13)*6))
LARGE
    else
      ffmpeg -nostdin -v error -f lavfi -i 'sine=frequency=997:sample_rate=384000:duration=1' -ac 2 -f s24le -y "$T/large.raw"
    fi
    flac -f -s --lax -"$level" --blocksize="$block" --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=2 --bps=24 --sample-rate=384000 -o "$T/large.flac" "$T/large.raw"
    "$T/test" "$T/large.flac" "$T/large.raw"
  done
done
