#!/bin/sh
# Compile actual storage sources under two RV32 fixed-width typedef models.
# The long model mirrors the reported picolibc typedefs, not the full SDK.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/soc"
printf '#define REG_WRITE(a,b) ((void)(a),(void)(b))\n' > "$T/soc/soc.h"
printf '#define RTC_WDT_WPROTECT_REG 0u\n#define RTC_WDT_FEED_REG 4u\n#define RTC_WDT_FEED 1u\n' > "$T/soc/rtc_wdt_reg.h"
printf '#define EXT_RAM_BSS_ATTR __attribute__((section(".ext_ram.bss.myy")))\n' > "$T/esp_attr.h"
cat > "$T/abi.h" <<'EOT'
#include <stdint.h>
/* Standard stdlib.h declaration, injected without vendor SDK headers. */
typedef struct {int quot, rem;} div_t;
extern div_t div(int, int);
_Static_assert(sizeof(uint32_t)==4, "uint32_t width");
#if MYY_ABI_LONG
_Static_assert(_Generic((uint32_t)0,unsigned long:1,default:0), "expected long typedef");
#else
_Static_assert(_Generic((uint32_t)0,unsigned int:1,default:0), "expected int typedef");
#endif
EOT
for model in 0 1; do
  set --
  if [ "$model" = 1 ]; then
    set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int'
  fi
  for div1 in 0 1; do
    for f in kernel/sd_native.c kernel/fs_ro.c kernel/storage_ro.c ports/s31/sd_host.c ports/s31/fs_probe.c ports/s31/sd_resident.c; do
      clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wformat=2 "$@" -DMYY_ABI_LONG=$model -DMYY_SD_CLOCK_DIV1=$div1 -DMYY_SD_ASYNC_PROBE=1 -DMYY_SD_ASYNC_PLAY=1 -DMYY_NORMAL_PLAYER=1 -DMYY_SD_FAST_PROBE=1 -DMYY_FS_PROBE=1 -include "$T/abi.h" -I kernel -I ports/s31 -I "$T" -c "$f" -o "$T/$(basename "$f")-$model-$div1.o"
    done
    echo "PASS RV32 storage ABI model=$model div1=$div1 (six objects; stdlib div declaration present)"
  done
done
