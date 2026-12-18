#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
H=third_party/minimp3
${CC:-cc} -std=c11 -O3 -ffp-contract=off -I kernel -I "$H" kernel/mp3_decoder.c kernel/mp3_stream.c tests/mp3_decode_cli.c -o "$T/decoder"
${CC:-cc} -std=c11 -O3 -ffp-contract=off -DMYY_MP3_PLAYER=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I "$H" kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_fast_mp3.c -o "$T/fast"
for spec in '32000 1 -b:a 96k' '44100 2 -b:a 96k' '48000 2 -q:a 7'; do
 set -- $spec;rate=$1;ch=$2;shift 2
 ffmpeg -nostdin -v error -f lavfi -i "sine=frequency=997:sample_rate=$rate:duration=9" -ac "$ch" -c:a libmp3lame "$@" -write_xing 0 "$T/$rate.mp3"
 "$T/decoder" "$T/$rate.mp3" "$T/$rate.raw"
 "$T/fast" "$T/$rate.mp3" "$T/$rate.raw"
done
ffmpeg -nostdin -v error -f lavfi -i 'sine=frequency=777:sample_rate=44100:duration=9' -ac 2 -c:a libmp3lame -q:a 6 -write_xing 1 "$T/tagged.mp3"
python3 - "$T/tagged.mp3" <<'PYTAG'
import sys
with open(sys.argv[1],'ab') as f: f.write(b'TAG'+bytes(125))
PYTAG
"$T/decoder" "$T/tagged.mp3" "$T/tagged.raw"
"$T/fast" "$T/tagged.mp3" "$T/tagged.raw"
