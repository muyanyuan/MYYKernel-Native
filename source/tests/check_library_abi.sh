#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include "music_library.h"
#include "play_order.h"
#include "ui_desktop.h"
static music_library m;
static myy_play_order order;
unsigned shuffle(unsigned count,unsigned index,uint32_t seed){po_shuffle(&order,count,index,seed);return po_move(&order,index,count,MYY_ORDER_SHUFFLE,1);}
unsigned qual(fs_volume *v,unsigned (*format)(const char *),myy_desktop *d,myy_touch t){(void)ml_start(&m,v);ml_step(&m,format);fs_entry e;if(ml_entry(&m,0,&e))ml_preview(e.name,d->media_name,DESK_NAME_CHARS);return myy_desktop_update(d,t,10);}
C
for model in 0 1; do
    set --;if [ "$model" = 1 ];then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int';fi
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wno-unknown-attributes "$@" -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -c "$T/check.c" -o "$T/$model.o"
done
echo 'PASS actual compact catalog/UI header RV32 two ABI models (objects only)'
