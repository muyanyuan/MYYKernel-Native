#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export UBSAN_OPTIONS=halt_on_error=1
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c ports/s31/wav_source.c tests/test_legacy_flac_prime.c -o "$T/test"
for bits in 16 24; do
 for block in 1024 4096; do
  ffmpeg -nostdin -v error -f lavfi -i "sine=frequency=997:sample_rate=48000:duration=12" -ac 2 -f s${bits}le -y "$T/tone.raw"
  flac -f -s --lax -8 --blocksize="$block" --no-padding --seekpoint=48000 --force-raw-format --endian=little --sign=signed --channels=2 --bps="$bits" --sample-rate=48000 -o "$T/tone.flac" "$T/tone.raw"
  metaflac --list --block-type=SEEKTABLE "$T/tone.flac"
  "$T/test" "$T/tone.flac" "$T/tone.raw" sparse
 done
done
