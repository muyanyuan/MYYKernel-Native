#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
ulimit -c 0
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export UBSAN_OPTIONS=halt_on_error=1
flags="-std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -I kernel -I ports/s31"
storage="kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c"
for test in ahead_policy source_control dac_rate; do
    cc $flags tests/test_$test.c -o "$T/$test"
    "$T/$test"
done
cc $flags $storage tests/test_cache_read.c -o "$T/cache"
"$T/cache"
cc $flags $storage -DMYY_STORAGE_HOST_TEST -DMYY_SD_ASYNC_PROBE=1 ports/s31/sd_resident.c tests/test_storage_resident.c -o "$T/resident"
"$T/resident"
cc $flags $storage kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c ports/s31/wav_source.c tests/test_wav.c -o "$T/wav"
"$T/wav"
python3 - "$T" <<'PY'
import sys,wave,pathlib
t=pathlib.Path(sys.argv[1])
with wave.open(str(t/'a.wav'),'wb') as f:
    f.setparams((2,3,48000,0,'NONE',''))
    f.writeframes(bytes(14400*6))
frame=bytes.fromhex('fffb9400')+bytes(380)
tag=bytearray(frame)
tag[36:48]=b'Info'+(1).to_bytes(4,'big')+(200).to_bytes(4,'big')
tag[48:57]=b'LAME3.100'
tag[69:72]=bytes.fromhex('240300')
(t/'b.mp3').write_bytes(tag+frame*200+b'TAG'+bytes(125))
PY
${CC:-cc} -std=c11 -O2 -ffp-contract=off -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -fsanitize=undefined -DMYY_MP3_GAPLESS_TRIM=1 -DMYY_CROSS_FORMAT=1 -DMYY_FLAC_CONTINUOUS=1 -DMYY_MP3_PLAYER=1 -DMYY_MP3_NEXT_PRIME=1 -DMYY_MP3_CONTINUOUS=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I third_party/minimp3 kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_long_gapless.c -o "$T/test"
"$T/test" "$T/a.wav" "$T/b.mp3"
"$T/test" "$T/a.wav" "$T/b.mp3" chained
