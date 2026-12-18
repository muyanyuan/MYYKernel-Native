#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
mkdir -p "$T/soc" "$T/esp_private"
cat > "$T/esp_flash.h" <<'C'
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef struct esp_flash_t esp_flash_t;
extern esp_flash_t *esp_flash_default_chip;
#define ESP_OK 0
int esp_flash_get_size(esp_flash_t *,uint32_t *);
int esp_flash_read(esp_flash_t *,void *,uint32_t,uint32_t);
int esp_flash_write(esp_flash_t *,const void *,uint32_t,uint32_t);
int esp_flash_erase_region(esp_flash_t *,uint32_t,uint32_t);
C
printf 'int esp_flash_init_default_chip(void);\nint esp_flash_app_disable_os_functions(esp_flash_t *);\n' > "$T/esp_private/esp_flash_internal.h"
printf 'bool esp_efuse_is_flash_encryption_enabled(void);\n' > "$T/esp_efuse.h"
printf '#define IRAM_ATTR __attribute__((section(".iram1")))\n#define DRAM_ATTR __attribute__((section(".dram1")))\n' > "$T/esp_attr.h"
printf 'void esp_cpu_branch_prediction_disable(void);\nvoid esp_cpu_branch_prediction_enable(void);\n' > "$T/esp_cpu.h"
printf 'bool esp_ptr_in_dram(const void *);\n' > "$T/esp_memory_utils.h"
printf '#define SOC_BRANCH_PREDICTOR_SUPPORTED 1\n' > "$T/soc/soc_caps.h"
printf '#define REG_WRITE(a,b) ((void)(a),(void)(b))\n' > "$T/soc/soc.h"
printf '#define RTC_WDT_WPROTECT_REG 0u\n#define RTC_WDT_FEED_REG 4u\n#define RTC_WDT_FEED 1u\n' > "$T/soc/rtc_wdt_reg.h"
# GCC's misleading-indentation diagnostic differs from Clang. Syntax-only
# checks the actual source with declaration stubs, without assembling RV32 CSR
# instructions on the host. Keep this regression in the normal test suite.
for enabled in 0 1; do
 ${GCC:-gcc} -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wmisleading-indentation -fsyntax-only -DMYY_PERSIST_FLASH="$enabled" -I "$T" -I ports/s31 -I kernel ports/s31/player_flash.c
done
echo 'PASS GCC strict syntax, persistence on/off (declaration stubs)'
for model in 0 1; do
 set --;if [ "$model" = 1 ];then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int';fi
 clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -DMYY_PERSIST_FLASH=1 "$@" -I "$T" -I ports/s31 -I kernel -c ports/s31/player_flash.c -o "$T/flash-$model.o"
done
echo 'PASS experimental flash adapter RV32 declaration-only objects (not actual SDK or cache/flash qualification)'
