#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -O2 -ffp-contract=off -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -fsanitize=undefined -DMYY_MP3_GAPLESS_TRIM=1 -DMYY_CROSS_FORMAT=1 -DMYY_FLAC_CONTINUOUS=1 -DMYY_MP3_PLAYER=1 -DMYY_MP3_NEXT_PRIME=1 -DMYY_MP3_CONTINUOUS=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I third_party/minimp3 kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_long_gapless.c -o "$T/test"
for rate in 32000 44100 48000; do
 for ch in 1 2; do
   ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=991:sample_rate=$rate:duration=0.3" -ac "$ch" -c:a pcm_s24le "$T/a.wav"
   ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=777:sample_rate=$rate:duration=4" -ac "$ch" -c:a pcm_s16le "$T/c.wav"
   for mode in cbr vbr; do
     if [ "$mode" = cbr ]; then lame --silent -b 128 "$T/c.wav" "$T/c.mp3"; else lame --silent -V 0 "$T/c.wav" "$T/c.mp3"; fi
     "$T/test" "$T/a.wav" "$T/c.mp3"
   done
 done
done

ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=991:sample_rate=48000:duration=0.3" -ac 2 -c:a pcm_s24le "$T/a.wav"
ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=777:sample_rate=48000:duration=30" -ac 2 -c:a pcm_s16le "$T/c.wav"
lame --silent -b 320 "$T/c.wav" "$T/c.mp3"
"$T/test" "$T/a.wav" "$T/c.mp3"
