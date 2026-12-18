#!/bin/sh
# Compile actual stream suffix against declaration-only register stubs.
# Object compilation only; no MMIO execution.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/soc"
printf '#define EXT_RAM_BSS_ATTR __attribute__((section(".ext_ram.bss.myy")))\n' > "$T/esp_attr.h"
printf 'extern int esp_rom_printf(const char *,...);\n' > "$T/esp_rom_sys.h"
cat > "$T/soc/clic_reg.h" <<'C'
#define BYTE_CLIC_INT_IE_REG(x) 1u
#define BYTE_CLIC_INT_ATTR_REG(x) 2u
#define BYTE_CLIC_INT_CTL_REG(x) 3u
C
cat > "$T/soc/interrupt_core0_reg.h" <<'C'
#define INTERRUPT_CORE0_AHB_PDMA_OUT_CH0_INTR_MAP_REG 1u
#define INTERRUPT_CORE0_AHB_PDMA_OUT_CH0_INTR_MAP 1u
C
cat > "$T/check.c" <<'C'
#include <stdint.h>
#include <stdbool.h>
#include "audio_rt.h"
#include "profile.h"
typedef struct {uint32_t ctrl,buf,next;} audio_desc;
static volatile audio_desc desc[MYY_I2S_N];
static __attribute__((used)) uint32_t silence[MYY_I2S_BYTES/4];
#define FENCE() ((void)0)
#define REG_WRITE(a,b) ((void)(a),(void)(b))
#define REG_READ(a) ((void)(a),0u)
#define REG_SET_BIT(a,b) REG_WRITE(a,b)
#define REG_CLR_BIT(a,b) REG_WRITE(a,b)
#define REG_SET_FIELD(a,b,c) ((void)(a),(void)(b),(void)(c))
#define RAW 0u
#define CLR 0u
#define DCONF 0u
#define TX 0u
#define I2S_INT_RAW_REG(n) (n)
C
for x in GPIO_OUT1_W1TC_REG AHB_DMA_OUT_INT_ENA_CH0_REG AHB_DMA_OUT_EOF_CH0_INT_CLR AHB_DMA_OUT_DONE_CH0_INT_CLR AHB_DMA_OUT_EOF_CH0_INT_RAW AHB_DMA_OUT_AUTO_WRBACK_CH0 AHB_DMA_OUT_CONF1_CH0_REG AHB_DMA_OUT_CHECK_OWNER_CH0 AHB_DMA_OUT_LINK_CH0_REG AHB_DMA_OUTLINK_START_CH0 I2S_TX_START I2S_TX_HUNG_INT_RAW IO_MUX_GPIO50_REG IO_MUX_GPIO51_REG IO_MUX_GPIO52_REG I2S1_O_SD_PAD_OUT_IDX I2S1_O_WS_PAD_OUT_IDX I2S1_O_BCK_PAD_OUT_IDX; do
  printf '#define %s 1u\n' "$x" >> "$T/check.c"
done
cat >> "$T/check.c" <<'C'
extern int esp_rom_printf(const char *,...) __attribute__((format(printf,1,2)));
extern uint32_t cyc(void);
extern bool ref_now(uint32_t *),ref_ready(void),i2s_tx_stopped(void),select_stopped(unsigned),apll_open(myy_apll_plan),config(myy_rate_plan,bool);
extern void stop(bool),apll_close(void),dma_config(bool,bool),route(unsigned,uint32_t,unsigned),myy_rwdt_feed(void),myy_s31_dac_hold_reset(void);
C
sed -n '/^#include "pcm_engine.h"/,$p' ports/s31/i2s_probe.c >> "$T/check.c"
for model in 0 1; do
  set --
  if [ "$model" = 1 ]; then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int'; fi
  for player in 0 1; do
    for analog in 0 1; do
      clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wformat=2 "$@" -DMYY_WAV_PLAYER=$player -DMYY_WAV_ANALOG=$analog -DMYY_SOURCE_ANALOG=$analog -DMYY_SOURCE_ANALOG_HIGH=$analog -I kernel -I ports/s31 -I "$T" -c "$T/check.c" -o "$T/check.o"
    done
  done
  for cross in 0 1; do
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wformat=2 "$@" -DMYY_NORMAL_PLAYER=1 -DMYY_WAV_PLAYER=1 -DMYY_WAV_ANALOG=0 -DMYY_SOURCE_ANALOG=1 -DMYY_SOURCE_ANALOG_HIGH=1 -DMYY_WAV_CONTINUOUS=$cross -I kernel -I ports/s31 -I "$T" -c "$T/check.c" -o "$T/normal.o"
  done
  for fast in 0 1; do
    for f in kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c ports/s31/wav_source.c; do
      clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O3 -ffreestanding -fno-builtin -Wall -Wextra -Werror "$@" -DESP_PLATFORM -DMYY_FLAC_FAST_SRAM=$fast -I "$T" -I kernel -I ports/s31 -c "$f" -o "$T/wav.o"
    done
  done
done
cat > "$T/dac.c" <<'C'
#include "tone_model.h"
extern bool ready;
extern unsigned selected_rate;
extern bool rd(void *,uint32_t,uint8_t *),wr(void *,uint32_t,uint8_t);
extern void reset(void *,bool),myy_rwdt_feed(void),myy_s31_dac_hold_reset(void);
C
sed -n '/^#if MYY_WAV_PLAYER/,$p' ports/s31/dac_probe.c >> "$T/dac.c"
for model in 0 1; do
    set --
    if [ "$model" = 1 ]; then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int'; fi
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror "$@" -DMYY_WAV_PLAYER=1 -I ports/s31 -c "$T/dac.c" -o "$T/dac.o"
done
echo 'PASS WAV actual stream suffix RV32 object compile (two uint32_t models, player/analog flags, stub hardware)'
echo 'PASS WAV DAC wrapper RV32 compile (stub transport; no analog hardware)'
