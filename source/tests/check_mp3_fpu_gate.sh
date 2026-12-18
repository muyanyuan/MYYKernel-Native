#!/bin/sh
# Actual RV32 gate + adapters compile/link with a declaration-level decoder stub.
# Not a decoder, no S31 hardware execution.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
mkdir -p "$T/soc"
printf '#define EXT_RAM_BSS_ATTR __attribute__((section(".ext_ram.bss.myy")))\n' > "$T/esp_attr.h"
printf '#define REG_WRITE(a,b) ((void)(a),(void)(b))\n' > "$T/soc/soc.h"
printf '#define RTC_WDT_WPROTECT_REG 0u\n#define RTC_WDT_FEED_REG 4u\n#define RTC_WDT_FEED 1u\n' > "$T/soc/rtc_wdt_reg.h"
cat > "$T/minimp3_myy.h" <<'C'
#define MINIMP3_MAX_SAMPLES_PER_FRAME 2304
typedef struct {unsigned n;int reserv;unsigned char header[4];} mp3dec_t;
typedef struct {int frame_offset,frame_bytes,layer,hz,channels;} mp3dec_frame_info_t;
static inline void mp3dec_init(mp3dec_t *d){d->n=0;}
static inline int mp3dec_decode_frame(mp3dec_t *d,const unsigned char *b,int n,float *s,mp3dec_frame_info_t *i){d->n++;s[0]=(float)b[0];i->frame_bytes=n;return 0;}
C
for model in 0 1; do
  set --
  if [ "$model" = 1 ]; then set -- -U__UINT32_TYPE__ '-D__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ '-D__INT32_TYPE__=long int'; fi
  for f in kernel/mp3_decoder.c kernel/mp3_stream.c ports/s31/mp3_fpu_gate.c ports/s31/wav_source.c; do
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O3 -ffp-contract=off -ffreestanding -fno-builtin -Wall -Wextra -Werror "$@" -DESP_PLATFORM -DMYY_MP3_PLAYER=1 -I "$T" -I kernel -I ports/s31 -c "$f" -o "$T/$(basename "$f").o"
  done
  clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -c ports/s31/mp3_fpu_gate.S -o "$T/gate.o"
  ld.lld -r "$T/gate.o" "$T/mp3_decoder.c.o" "$T/mp3_stream.c.o" "$T/mp3_fpu_gate.c.o" "$T/wav_source.c.o" -o "$T/combined.o"
  for sym in mp3_decoder_reset mp3_decoder_frame mp3_pack24 myy_mp3_fpu_probe myy_mp3_fpu_check mp3_decoder_reset_impl mp3_decoder_frame_impl mp3_pack24_impl; do
    readelf -sW "$T/combined.o" | awk -v s="$sym" '$8==s && $7!="UND" {ok=1} END {exit !ok}'
  done
  echo "PASS RV32 FPU gate + actual source adapters relocatable link, uint32 model=$model (stub decoder)"
done
# Confirm original trap has a full, conditional FP context and FCSR save/restore.
python3 - <<'PY'
from pathlib import Path
s=Path('ports/s31/trap_s31.S').read_text().split('.Lfp_restored:')[0]
for i in range(32):
    assert f'fsw f{i},{144+4*i}(sp)' in s and f'flw f{i},{144+4*i}(sp)' in s
assert 'beqz t0,.Lfp_saved' in s and 'beqz t0,.Lfp_restored' in s and 'frcsr t0' in s and 'fscsr t0' in s
s=Path('ports/s31/mp3_fpu_gate.S').read_text()
assert s.index('csrrs t1,mstatus,t0') < s.index('frcsr t2') < s.index('call \\body')
assert 'csrc mstatus,t0' in s and 'csrci mstatus,8' not in s
print('PASS source contract: gate precedes FP, trap saves/restores 32 FPR + FCSR, no MIE masking')
PY
