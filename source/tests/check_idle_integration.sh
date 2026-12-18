#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include "idle_policy.h"
#include "idle_rearm.h"
#include "idle_runtime.h"
#include "profile.h"
#define CSR_READ(csr) ({uint32_t v; __asm__ volatile("csrr %0," #csr:"=r"(v));v;})
#define IRQ_OFF() __asm__ volatile("csrci mstatus,8":::"memory")
#define IRQ_ON() __asm__ volatile("csrsi mstatus,8":::"memory")
#define BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#define TICKS_PER_MS 16000u
#define SYSTIMER_TARGET0_WORK_EN (1u<<24)
#define SYSTIMER_TARGET1_WORK_EN (1u<<23)
#define SYSTIMER_TARGET0_PERIOD_MODE (1u<<30)
#define SYSTIMER_TARGET1_PERIOD_MODE (1u<<30)
#define SYSTIMER_TARGET1_TIMER_UNIT_SEL (1u<<31)
#define SYSTIMER_TIMER_COMP0_LOAD 1u
#define SYSTIMER_TIMER_COMP1_LOAD 1u
enum { SYSTIMER_CONF_REG=10,SYSTIMER_INT_ENA_REG,SYSTIMER_TARGET0_CONF_REG,SYSTIMER_TARGET1_CONF_REG,SYSTIMER_COMP0_LOAD_REG,SYSTIMER_COMP1_LOAD_REG,SYSTIMER_TARGET0_HI_REG,SYSTIMER_TARGET1_HI_REG,SYSTIMER_TARGET0_LO_REG,SYSTIMER_TARGET1_LO_REG };
#define REG_SET_BIT(reg,bits) REG_WRITE(reg,REG_READ(reg)|(bits))
#define REG_CLR_BIT(reg,bits) REG_WRITE(reg,REG_READ(reg)&~(bits))
#define IRAM __attribute__((section(".iram1.myy_s31_c")))
#define TIMER_IRQ 18u
#define IPI_IRQ 19u
#define SYSTIMER_INT_ST_REG 1u
#define SYSTIMER_INT_CLR_REG 2u
#define SYSTIMER_INT_RAW_REG 3u
#define CLIC_INT_CTRL_REG(x) (100u+(x))
#define CLIC_INT_IP 1u
extern bool configure_local_route(unsigned,bool);
extern void idle_hw_capture(unsigned,myy_timer_diag*);
#define BYTE_CLIC_INT_IE_REG(x) (x)
extern uint32_t REG_READ(uint32_t);
extern void REG_WRITE(uint32_t,uint32_t);
extern unsigned hart(void);
extern uint32_t mask(unsigned);
extern bool snapshot(unsigned,uint64_t*);
extern uint32_t ipi_reg(unsigned);
extern void ipi_clear(unsigned),ipi_send(unsigned),esp_rom_delay_us(uint32_t);
extern int esp_rom_printf(const char*,...) __attribute__((format(printf,1,2)));
C
sed -n '/^\/\* Reuse the already qualified periodic SYSTIMER/,/^static IRAM void local_stop/{ /^static IRAM void local_stop/d; p; }' ports/s31/bringup.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
bool verify_idle_dispatch(unsigned h,uint32_t cause){return idle_dispatch(h,cause);}
void verify_idle_enable(void){atomic_store_explicit(&idle_ready,1,memory_order_release);}
C
for mode in 0 1; do
 for tick in 0 1; do
  clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=gnu11 -Wall -Wextra -Werror -Wformat=2 -O2 -DMYY_RESIDENT_WFI=$mode -DMYY_RESIDENT_TICKLESS=$tick -I kernel -I ports/s31 -c "$T/check.c" -o "$T/idle-$mode-$tick.o"
 done
done
echo 'PASS real idle runtime section RV32 object compile (WFI and tickless ON/OFF; hardware declarations, no S31 SDK/link)'
