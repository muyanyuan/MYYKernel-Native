#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include "idle_policy.h"
#include "s31_context.h"
#define MYY_RESIDENT_PREEMPT_PROBE 1
#define MYY_RESIDENT_TICKLESS 1
#define IRAM __attribute__((section(".iram1.myy_s31_c")))
#define TIMER_IRQ 18u
#define IPI_IRQ 19u
#define STACK_MARK 0xa5u
#define SYSTIMER_INT_ST_REG 1u
#define SYSTIMER_INT_CLR_REG 2u
#define SOC_DIRAM_DRAM_LOW 0x2f000000u
#define SOC_DIRAM_DRAM_HIGH 0x2f080000u
extern _Atomic unsigned idle_ready;
typedef struct {myy_idle_clock clock;unsigned qual,tick_state;bool tick_masked_ok;_Atomic unsigned tick_armed;} myy_idle_hart;
extern myy_idle_hart idle_hart[2];
extern unsigned hart(void),mask(unsigned),stack_used(const volatile uint8_t *,unsigned);
extern unsigned REG_READ(unsigned);
extern void REG_WRITE(unsigned,unsigned),idle_line(unsigned,unsigned);
extern bool tickless_program(unsigned,uint32_t,bool),tickless_stop(unsigned),tickless_qualify(unsigned,myy_idle_hart *),tickless_restore(unsigned,myy_idle_hart *);
extern int esp_rom_printf(const char *,...) __attribute__((format(printf,1,2)));
#define BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#define CSR_READ(csr) ({uint32_t v; __asm__ volatile("csrr %0," #csr:"=r"(v));v;})
#define IRQ_OFF() __asm__ volatile("csrci mstatus,8":::"memory")
#define IRQ_ON() __asm__ volatile("csrsi mstatus,8":::"memory")
#define MYY_NATIVE_PREEMPT_PROBE 1
static _Atomic unsigned np_ipi_active[2],np_ipi_pending[2],np_ipi_tx[2],np_ipi_rx[2];
extern void ipi_send(unsigned);
extern bool idle_dispatch(unsigned,uint32_t);
void np_irq_mock(unsigned h);
#include "resident_preempt.inc"
#include "native_preempt_runtime.inc"
void np_irq_mock(unsigned h){np_irq_notify(h);np_audio_diag();}
nk_frame *check_dispatch(unsigned h,nk_frame *f){nk_frame *n=rp_dispatch(h,f);return n?n:np_dispatch(h,f);}
C
for managed in 0 1; do
for pie in 0 1; do
 for audio in 0 1; do
 clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=gnu11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wformat=2 -DMYY_PIE_PROBE=$pie -DMYY_NATIVE_AUDIO_CONCURRENT=$audio -DMYY_NATIVE_MANAGED_STACK=$managed -DMYY_NATIVE_AUDIO_LONG=$managed -I kernel -I ports/s31 -c "$T/check.c" -o "$T/preempt-$pie-$audio.o"
 clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=gnu11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror -Wformat=2 -DMYY_PIE_PROBE=$pie -DMYY_RESIDENT_PREEMPT_PROBE=1 -DMYY_NATIVE_PREEMPT_PROBE=1 -I kernel -I ports/s31 -c ports/s31/thread_runtime.c -o "$T/thread-$pie.o"
 done
done
done
echo 'PASS actual resident preempt C and thread integration RV32 object compile, PIE, audio, managed stack and long mode on/off (hardware declarations only)'
