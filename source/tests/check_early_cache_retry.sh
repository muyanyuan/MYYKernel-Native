#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export UBSAN_OPTIONS=halt_on_error=1
python3 - "$T/noise.raw" <<'PY'
import random,sys
r=random.Random(15121)
with open(sys.argv[1],'wb') as f:
 for i in range(16384*2): f.write(r.randrange(1<<24).to_bytes(3,'little'))
PY
flac -f -s --lax -0 --blocksize=4096 --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=2 --bps=24 --sample-rate=48000 -o "$T/noise.flac" "$T/noise.raw"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c ports/s31/wav_source.c tests/test_early_cache_retry.c -o "$T/check"
"$T/check" "$T/noise.flac" "$T/noise.raw"
