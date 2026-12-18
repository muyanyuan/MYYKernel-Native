#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c tests/test_input_window.c -o "$T/check"
"$T/check"
# Compile the normal-player branch that allocates/attaches the prefix buffers.
mkdir -p "$T/stub/soc"
printf '#define REG_WRITE(a,b) ((void)(a),(void)(b))\n' > "$T/stub/soc/soc.h"
printf '#define RTC_WDT_WPROTECT_REG 0u\n#define RTC_WDT_FEED_REG 4u\n#define RTC_WDT_FEED 1u\n' > "$T/stub/soc/rtc_wdt_reg.h"
printf '#define EXT_RAM_BSS_ATTR __attribute__((section(".ext_ram.bss.myy")))\n' > "$T/stub/esp_attr.h"
for model in 0 1; do
    set --;if [ "$model" = 1 ];then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int';fi
    for f in kernel/storage_ro.c ports/s31/sd_resident.c; do
        clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror "$@" -DMYY_NORMAL_PLAYER=1 -I "$T/stub" -I kernel -I ports/s31 -c "$f" -o "$T/object.o"
    done
done
printf 'PASS RV32 normal-player prefix buffers and storage window objects (both ABI models, declaration stubs)\n'
