#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_player_persistence.c -o "$T/check"
"$T/check"
cat > "$T/abi.c" <<'C'
#include "player_persistence.h"
static music_library m;
static mp_verify v;
bool qual(const pj_io *io,fs_volume *vol,unsigned (*fmt)(const char *)){mp_state s;mp_verify_start(&v,vol);mp_verify_step(&v,&m,fmt);return mp_catalog_save(&m,io,1,2)&&mp_catalog_restore(&m,io,1,2,fmt)&&mp_state_restore(io,1,2,&s)&&mp_state_save(io,1,2,&s);}
C
for model in 0 1; do
    set --;if [ "$model" = 1 ];then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int';fi
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror "$@" -I kernel -c "$T/abi.c" -o "$T/$model.o"
done
echo 'PASS journal/catalog/state actual RV32 two ABI models (objects only)'
