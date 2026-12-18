#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
command -v ffmpeg >/dev/null
${CC:-cc} -std=c11 -O2 -ffp-contract=off -fsanitize=undefined -DMYY_MP3_PLAYER=1 -DMYY_MP3_NEXT_PRIME=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I third_party/minimp3 kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_next_mp3_prime.c -o "$T/test"
for rate in 32000 44100 48000; do
  for spec in '991 2 a' '1207 2 b'; do
    set -- $spec
    ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=$1:sample_rate=$rate:duration=0.65" -ac "$2" -c:a libmp3lame -b:a 128k -write_xing 0 "$T/$3.mp3"
  done
  "$T/test" "$T/a.mp3" "$T/b.mp3"
done
