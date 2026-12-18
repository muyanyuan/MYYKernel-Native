#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
H=third_party/minimp3
[ -f "$H/minimp3_myy.h" ]
# Actual decoder, not the declaration-only stub. Bare-metal libc declarations
# only; does not link vendor SDK. No SIMD, same flags as target.
mkdir -p "$T/stub"
cat > "$T/stub/stdlib.h" <<'C'
#include <stddef.h>
int abs(int);
C
cat > "$T/stub/string.h" <<'C'
#include <stddef.h>
void *memcpy(void *,const void *,size_t);
void *memset(void *,int,size_t);
void *memmove(void *,const void *,size_t);
int memcmp(const void *,const void *,size_t);
C
printf '#define EXT_RAM_BSS_ATTR __attribute__((section(".ext_ram.bss.myy")))\n' > "$T/stub/esp_attr.h"
for model in 0 1; do
    set --
    if [ "$model" = 1 ]; then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int'; fi
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O3 -ffp-contract=off -ffreestanding -fno-builtin -Wall -Wextra "$@" -DESP_PLATFORM -I "$T/stub" -I "$H" -I kernel -c kernel/mp3_decoder.c -o "$T/real-$model.o"
done
printf '%s\n' 'PASS actual minimp3 RV32 decoder object compile (two ABI models, libc declarations only)'
if ! command -v ffmpeg >/dev/null 2>&1; then echo 'SKIP real MP3 file vectors (ffmpeg required)';exit 0;fi
${CC:-cc} -std=c11 -O3 -ffp-contract=off -I kernel -I "$H" kernel/mp3_decoder.c kernel/mp3_stream.c tests/mp3_decode_cli.c -o "$T/decoder"
${CC:-cc} -std=c11 -O3 -ffp-contract=off -DMYY_MP3_PLAYER=1 -I kernel -I ports/s31 -I "$H" kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_mp3_seek.c -o "$T/seek"
for spec in '32000 1 -b:a 96k' '44100 2 -b:a 192k' '48000 2 -q:a 4'; do
    set -- $spec;rate=$1;ch=$2;shift 2
    ffmpeg -nostdin -v error -f lavfi -i "sine=frequency=997:sample_rate=$rate:duration=1.1" -ac "$ch" -c:a libmp3lame "$@" -write_xing 0 "$T/$rate.mp3"
    "$T/decoder" "$T/$rate.mp3" "$T/$rate.raw"
    "$T/seek" "$T/$rate.mp3" "$T/$rate.raw"
    # Actual decoded PCM is nonzero, contains complete 24-bit samples.
    python3 - "$T/$rate.raw" "$ch" <<'PY'
import sys,zlib
from pathlib import Path
b=Path(sys.argv[1]).read_bytes(); ch=int(sys.argv[2]); assert len(b)>0 and len(b)%(1152*ch*3)==0 and any(b)
print('PASS real host MP3 decode',len(b)//(ch*3),'frames',f'CRC={zlib.crc32(b):08x}')
PY
done
