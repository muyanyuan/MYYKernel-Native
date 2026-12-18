#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_fast_flac.c -o "$T/fast"
ffmpeg -nostdin -v error -f lavfi -i 'sine=frequency=997:sample_rate=32000:duration=8' -ac 1 -f s16le "$T/ref.raw"
flac -s --force-raw-format --endian=little --sign=signed --channels=1 --bps=16 --sample-rate=32000 --blocksize=1024 --seekpoint=1s -o "$T/song.flac" "$T/ref.raw"
"$T/fast" "$T/song.flac" "$T/ref.raw"
metaflac --remove --block-type=SEEKTABLE "$T/song.flac"
"$T/fast" "$T/song.flac" "$T/ref.raw"
