#!/bin/sh
# Exercise actual shared rearm code with a fake register bank. This checks
# write ordering and ownership, not ESP32-S31 electrical/register semantics.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#define TICKS_PER_MS 16000u
#define MASK52 ((UINT64_C(1)<<52)-1)
#define HP_SYS_CLKRST_REG_SYSTIMER_CLK_SRC_SEL 1u
#define HP_SYS_CLKRST_REG_SYSTIMER_APB_CLK_EN 2u
#define HP_SYS_CLKRST_REG_SYSTIMER_CLK_EN 4u
#define HP_SYS_CLKRST_REG_SYSTIMER_RST_EN 8u
#define SYSTIMER_TARGET0_WORK_EN (1u<<24)
#define SYSTIMER_TARGET1_WORK_EN (1u<<23)
#define SYSTIMER_TIMER_UNIT0_CORE0_STALL_EN (1u<<28)
#define SYSTIMER_TIMER_UNIT0_CORE1_STALL_EN (1u<<27)
#define SYSTIMER_TIMER_UNIT1_CORE0_STALL_EN (1u<<26)
#define SYSTIMER_TIMER_UNIT1_CORE1_STALL_EN (1u<<25)
#define SYSTIMER_TIMER_UNIT0_WORK_EN (1u<<30)
#define SYSTIMER_TIMER_UNIT1_WORK_EN (1u<<29)
#define SYSTIMER_CLK_EN (1u<<31)
#define SYSTIMER_TARGET0_PERIOD_MODE (1u<<30)
#define SYSTIMER_TARGET1_PERIOD_MODE (1u<<30)
#define SYSTIMER_TARGET1_TIMER_UNIT_SEL (1u<<31)
#define SYSTIMER_TIMER_COMP0_LOAD 1u
#define SYSTIMER_TIMER_COMP1_LOAD 1u
enum { HP_SYS_CLKRST_SYSTIMER_CTRL0_REG, SYSTIMER_CONF_REG, SYSTIMER_INT_ENA_REG,
       SYSTIMER_TARGET0_CONF_REG, SYSTIMER_TARGET1_CONF_REG, SYSTIMER_COMP0_LOAD_REG,SYSTIMER_COMP1_LOAD_REG,
       SYSTIMER_INT_CLR_REG,SYSTIMER_INT_RAW_REG,SYSTIMER_INT_ST_REG,
       SYSTIMER_TARGET0_HI_REG,SYSTIMER_TARGET1_HI_REG,SYSTIMER_TARGET0_LO_REG,SYSTIMER_TARGET1_LO_REG,NREG };
static uint32_t r[NREG];
static unsigned toggles[2],loads[2],ones[2],periods[2];
static uint64_t counter[2];
static bool resident;
static unsigned mask(unsigned h){return 1u<<h;}
static uint32_t work(unsigned h){return h?SYSTIMER_TARGET1_WORK_EN:SYSTIMER_TARGET0_WORK_EN;}
static uint32_t REG_READ(unsigned reg){return r[reg];}
static void REG_WRITE(unsigned reg,uint32_t v){
    if(reg==SYSTIMER_INT_CLR_REG){r[SYSTIMER_INT_RAW_REG]&=~v;r[SYSTIMER_INT_ST_REG]&=~v;return;}
    if(reg==SYSTIMER_TARGET0_CONF_REG||reg==SYSTIMER_TARGET1_CONF_REG){
        unsigned h=reg-SYSTIMER_TARGET0_CONF_REG;
        if(resident)assert(!(r[SYSTIMER_CONF_REG]&work(h)));
        if(!(r[reg]&SYSTIMER_TARGET0_PERIOD_MODE)&&(v&SYSTIMER_TARGET0_PERIOD_MODE))toggles[h]++;
    }
    if(reg==SYSTIMER_COMP0_LOAD_REG||reg==SYSTIMER_COMP1_LOAD_REG){unsigned h=reg-SYSTIMER_COMP0_LOAD_REG;assert(v==1);loads[h]++;}
    r[reg]=v;
}
#define REG_SET_BIT(reg,bits) REG_WRITE(reg,REG_READ(reg)|(bits))
#define REG_CLR_BIT(reg,bits) REG_WRITE(reg,REG_READ(reg)&~(bits))
#define BARRIER() ((void)0)
#define esp_rom_printf printf
static bool snapshot(unsigned h,uint64_t *v){counter[h]=(counter[h]+16)&MASK52;*v=counter[h];return true;}
static bool idle_wait_bit(uint32_t reg,uint32_t bit){
    unsigned h=bit==1?0:1;
    assert((r[SYSTIMER_CONF_REG]&work(h))&&(r[SYSTIMER_INT_ENA_REG]&bit));
    if(reg==SYSTIMER_INT_RAW_REG){
        assert(!(r[reg]&bit)); /* fresh, not a stale previous alarm */
        uint32_t cfg=r[SYSTIMER_TARGET0_CONF_REG+h];
        assert(!!(cfg&SYSTIMER_TARGET1_TIMER_UNIT_SEL)==!!h);
        if(cfg&SYSTIMER_TARGET0_PERIOD_MODE){assert((cfg&0x3fffffffu)==TICKS_PER_MS);assert(toggles[h]==1&&loads[h]==3);periods[h]++;}
        else {uint64_t target=((uint64_t)r[SYSTIMER_TARGET0_HI_REG+h]<<32)|r[SYSTIMER_TARGET0_LO_REG+h];assert(((target-counter[h])&MASK52)==2*TICKS_PER_MS);assert(loads[h]==1);ones[h]++;}
        counter[h]=(counter[h]+2*TICKS_PER_MS)&MASK52;
        r[SYSTIMER_INT_RAW_REG]|=bit;r[SYSTIMER_INT_ST_REG]|=bit;
    }
    return (r[reg]&bit)!=0;
}
C
sed -n '/^static void configure_timer_clock(void)/,/^static bool local_preflight/{ /^static bool local_preflight/d; p; }' ports/s31/bringup.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
int main(void){
    /* Exact old boot sequence first, then retire both alarm channels. */
    configure_timers();assert((r[SYSTIMER_CONF_REG]&(work(0)|work(1)))==(work(0)|work(1)));
    REG_CLR_BIT(SYSTIMER_CONF_REG,work(0)|work(1));REG_CLR_BIT(SYSTIMER_INT_ENA_REG,3);
    memset(loads,0,sizeof(loads));memset(toggles,0,sizeof(toggles));
    r[SYSTIMER_INT_RAW_REG]=r[SYSTIMER_INT_ST_REG]=3;
    counter[0]=MASK52-16000;counter[1]=1234567;
    resident=true;configure_resident_timers();
    for(unsigned h=0;h<2;h++){
        bool en=(MYY_WFI_CORE_MASK&mask(h))!=0;
        assert(!!(r[SYSTIMER_CONF_REG]&work(h))==en);
        assert(!!(r[SYSTIMER_INT_ENA_REG]&mask(h))==en);
        assert(ones[h]==(unsigned)en&&periods[h]==(unsigned)en&&loads[h]==(en?3u:0u));
    }
    printf("PASS actual shared timer rearm ordering mask=%u (mock; not S31 hardware)\n",MYY_WFI_CORE_MASK);
}
C
for mask in 0 1 2 3; do
  ${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_WFI_CORE_MASK=$mask "$T/check.c" -o "$T/check"
  "$T/check"
done
