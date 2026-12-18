#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_library_cache.c -o "$T/check"
"$T/check"
cat > "$T/abi.c" <<'C'
#include "music_library_cache.h"
static music_library m;
bool qual(fs_volume *v,fs_entry *e,unsigned (*format)(const char *)){mlc_start(&m,v);mlc_step(&m,v,format);return mlc_entry(&m,v,0,e,0);}
C
for model in 0 1; do
    set --;if [ "$model" = 1 ];then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int';fi
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror "$@" -I kernel -c "$T/abi.c" -o "$T/$model.o"
done
echo 'PASS actual manifest loader RV32 two ABI models (objects only)'
python3 tests/test_library_index_tool.py
