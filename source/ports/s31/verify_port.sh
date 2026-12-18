#!/bin/sh
set -eu
: "${IDF_PATH:?Set IDF_PATH to the extracted ESP-IDF v6.1 directory}"
: "${CC:=riscv32-esp-elf-gcc}"
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
OUT="${1:-$HERE/build-check}"
mkdir -p "$OUT"
FLAGS="-march=rv32imafc_zicsr_zifencei_zaamo_zalrsc -mabi=ilp32f -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -msmall-data-limit=0 -Os -Wall -Wextra -Werror"
"$CC" --version
for src in "$HERE/bringup.c" "$HERE/amoled_probe.c" "$HERE/touch_probe.c" "$HERE/dac_probe.c" "$HERE/i2s_probe.c" "$HERE/gdma_probe.c" "$HERE/ppa_probe.c" "$HERE/dma2d_cold_probe.c" "$HERE/trap_s31.S" "$ROOT/kernel/native.c" "$ROOT/kernel/ipc.c" "$ROOT/kernel/resources.c" "$ROOT/kernel/arena.c" "$ROOT/kernel/service_sync.c" "$ROOT/kernel/service_probe.c" "$ROOT/kernel/wireless_abi.c" "$ROOT/graphics/render.c"; do
    name=$(basename "$src"); name=${name%.*}
    "$CC" $FLAGS -I"$ROOT/kernel" -I"$ROOT/graphics" \
      -I"$IDF_PATH/components/soc/esp32s31/include" \
      -I"$IDF_PATH/components/soc/esp32s31/register" \
      -I"$IDF_PATH/components/esp_common/include" \
      -c "$src" -o "$OUT/$name.o"
done
"$CC" $FLAGS -r -nostdlib "$OUT/bringup.o" "$OUT/amoled_probe.o" "$OUT/touch_probe.o" "$OUT/dac_probe.o" "$OUT/i2s_probe.o" "$OUT/gdma_probe.o" "$OUT/ppa_probe.o" "$OUT/dma2d_cold_probe.o" "$OUT/trap_s31.o" "$OUT/native.o" "$OUT/ipc.o" "$OUT/resources.o" "$OUT/arena.o" "$OUT/service_sync.o" "$OUT/service_probe.o" "$OUT/wireless_abi.o" "$OUT/render.o" -o "$OUT/myy_s31_port.o"
"${CC%gcc}nm" -u "$OUT/myy_s31_port.o"
"${CC%gcc}objdump" -d "$OUT/myy_s31_port.o" > "$OUT/disassembly.txt"
echo "S31 objects compiled and relocatably linked. NOT a bootable image."
