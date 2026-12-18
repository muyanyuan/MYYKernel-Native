#!/bin/sh
# Exercise actual tickless foreground + ISR C against a fake CLIC/SYSTIMER.
# This is not a hardware emulator; WFI behavior is injected by the mock.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "idle_policy.h"
#include "idle_rearm.h"
#include "idle_runtime.h"
#include "profile.h"
#define TIMER_IRQ 18u
#define IPI_IRQ 19u
#define SYSTIMER_INT_ST_REG 1u
#define SYSTIMER_INT_CLR_REG 2u
#define SYSTIMER_INT_RAW_REG 3u
#define CLIC_INT_CTRL_REG(x) (200u+(x))
#define CLIC_INT_IP 1u
#define IRAM
#define TICKS_PER_MS 16000u
#define SYSTIMER_TARGET0_WORK_EN (1u<<24)
#define SYSTIMER_TARGET1_WORK_EN (1u<<23)
#define SYSTIMER_TARGET0_PERIOD_MODE (1u<<30)
#define SYSTIMER_TARGET1_PERIOD_MODE (1u<<30)
#define SYSTIMER_TARGET1_TIMER_UNIT_SEL (1u<<31)
#define SYSTIMER_TIMER_COMP0_LOAD 1u
#define SYSTIMER_TIMER_COMP1_LOAD 1u
enum { SYSTIMER_CONF_REG=10,SYSTIMER_INT_ENA_REG,SYSTIMER_TARGET0_CONF_REG,SYSTIMER_TARGET1_CONF_REG,SYSTIMER_COMP0_LOAD_REG,SYSTIMER_COMP1_LOAD_REG,SYSTIMER_TARGET0_HI_REG,SYSTIMER_TARGET1_HI_REG,SYSTIMER_TARGET0_LO_REG,SYSTIMER_TARGET1_LO_REG,NREG };
static uint32_t regs[NREG];
static uint64_t alarm_us[2];
static bool fired[2],one_fail[2],inject_ipi,fail_reperiod;
static unsigned work(unsigned k){return k?SYSTIMER_TARGET1_WORK_EN:SYSTIMER_TARGET0_WORK_EN;}
static unsigned h;
static uint8_t line[2][48];
static bool raw_ok[2],status_ok[2],pending_ok[2],route_ok[2],ipi_ok[2],storm[2];
static bool mie[2],route[2],timer_pending[2],ipi_pending[2],clock_ok[2],noop[2];
static uint64_t now_us;
static uint32_t mc[2];
static unsigned wfi_count[2];
static bool idle_dispatch(unsigned,uint32_t);
static void deliver(void){
    if(!mie[h])return;
    if(route[h]&&raw_ok[h]&&status_ok[h]&&pending_ok[h]&&line[h][TIMER_IRQ]&&timer_pending[h]){
        assert(idle_dispatch(h,0x80000000u|TIMER_IRQ));
        if(storm[h])for(unsigned i=0;i<3;i++){timer_pending[h]=true;assert(idle_dispatch(h,0x80000000u|TIMER_IRQ));}
    }
    if(ipi_ok[h]&&line[h][IPI_IRQ]&&ipi_pending[h])assert(idle_dispatch(h,0x80000000u|IPI_IRQ));
}
static void advance(unsigned us,bool awake){
    uint64_t old=now_us;now_us+=us;
    if(awake)mc[h]+=us*320u;
    for(unsigned k=0;k<2;k++){
        if(!(regs[SYSTIMER_CONF_REG]&work(k))||!(regs[SYSTIMER_INT_ENA_REG]&(1u<<k)))continue;
        if(regs[SYSTIMER_TARGET0_CONF_REG+k]&SYSTIMER_TARGET0_PERIOD_MODE){if(!(fail_reperiod&&one_fail[k]&&alarm_us[k])&&now_us/1000u!=old/1000u)timer_pending[k]=true;}
        else if(!one_fail[k]&&!fired[k]&&now_us>=alarm_us[k]){timer_pending[k]=true;fired[k]=true;}
    }
    deliver();
}
static uint32_t mock_cpu(void){advance(1,true);return mc[h];}
#define CSR_READ(csr) CSR_READ_##csr()
#define CSR_READ_mcycle() mock_cpu()
#define CSR_READ_mstatus() (mie[h]?8u:0u)
#define IRQ_OFF() do{mie[h]=false;}while(0)
#define IRQ_ON() do{mie[h]=true;deliver();}while(0)
#define BARRIER() ((void)0)
#define BYTE_CLIC_INT_IE_REG(x) ((uintptr_t)&line[h][x])
static unsigned hart(void){return h;}
static unsigned mask(unsigned x){return 1u<<x;}
static uint32_t REG_READ(uint32_t reg){
    if(reg==CLIC_INT_CTRL_REG(TIMER_IRQ))return raw_ok[h]&&status_ok[h]&&pending_ok[h]&&line[h][TIMER_IRQ]&&timer_pending[h];
    if(reg>=10&&reg<NREG)return regs[reg];
    assert(reg==SYSTIMER_INT_ST_REG||reg==SYSTIMER_INT_RAW_REG);
    return (timer_pending[0]&&raw_ok[0]&&(reg==SYSTIMER_INT_RAW_REG||status_ok[0]))+2u*(timer_pending[1]&&raw_ok[1]&&(reg==SYSTIMER_INT_RAW_REG||status_ok[1]));
}
static void REG_WRITE(uint32_t reg,uint32_t v){
    if(reg==2){for(unsigned k=0;k<2;k++)if(v&mask(k))timer_pending[k]=false;return;}
    assert(reg>=10&&reg<NREG);
    if(reg==SYSTIMER_TARGET0_CONF_REG||reg==SYSTIMER_TARGET1_CONF_REG){unsigned k=reg-SYSTIMER_TARGET0_CONF_REG;assert(!(regs[SYSTIMER_CONF_REG]&work(k)));}
    if(reg==SYSTIMER_COMP0_LOAD_REG||reg==SYSTIMER_COMP1_LOAD_REG){unsigned k=reg-SYSTIMER_COMP0_LOAD_REG;assert(v==1);alarm_us[k]=(((uint64_t)regs[SYSTIMER_TARGET0_HI_REG+k]<<32)|regs[SYSTIMER_TARGET0_LO_REG+k])/16;fired[k]=false;}
    regs[reg]=v;
}
static uint32_t ipi_reg(unsigned x){return x+100;}
/* REG_READ must also support the doorbell; use a wrapper for extracted code. */
static uint32_t mock_reg_read(uint32_t reg){return reg>=100&&reg<102?ipi_pending[reg-100]:REG_READ(reg);}
#define REG_READ mock_reg_read
#define REG_SET_BIT(reg,bits) REG_WRITE(reg,REG_READ(reg)|(bits))
#define REG_CLR_BIT(reg,bits) REG_WRITE(reg,REG_READ(reg)&~(bits))
static void ipi_clear(unsigned x){ipi_pending[x]=false;}
static void ipi_send(unsigned x){ipi_pending[x]=true;}
static bool configure_local_route(unsigned x,bool clear){assert(x==h&&!clear&&!mie[h]);return route_ok[h];}
static void idle_hw_capture(unsigned x,myy_timer_diag*q){assert(x==h&&!mie[h]);q->map=TIMER_IRQ;q->clic=REG_READ(CLIC_INT_CTRL_REG(TIMER_IRQ));}
static bool snapshot(unsigned x,uint64_t *ticks){advance(1,true);*ticks=now_us*16u;return clock_ok[x];}
static void esp_rom_delay_us(uint32_t us){advance(us,true);}
#define esp_rom_printf printf
static void mock_wfi(void){
    assert(line[h][TIMER_IRQ]);wfi_count[h]++;
    if(noop[h])return;
    if(inject_ipi&&line[h][IPI_IRQ]){inject_ipi=false;ipi_pending[h]=true;}
    if(ipi_pending[h]&&line[h][IPI_IRQ]){deliver();return;}
    if(timer_pending[h]){deliver();return;}
    if(regs[SYSTIMER_TARGET0_CONF_REG+h]&SYSTIMER_TARGET0_PERIOD_MODE){assert(mie[h]);advance(1000u-(unsigned)(now_us%1000u),false);}
    else {assert(!mie[h]);assert(alarm_us[h]>now_us);advance((unsigned)(alarm_us[h]-now_us),false);}
}
C
sed -n '/^\/\* Reuse the already qualified periodic SYSTIMER/,/^static IRAM void local_stop/{ /^static IRAM void local_stop/d; p; }' ports/s31/bringup.c | sed '/^#include "tickless_runtime.inc"/r ports/s31/tickless_runtime.inc' | sed '/^#include "tickless_runtime.inc"/d;s/__asm__ volatile("wfi":::"memory");/mock_wfi();/' >> "$T/check.c"
cat >> "$T/check.c" <<'C'
static void reset(void){
    memset(idle_hart,0,sizeof(idle_hart));memset(line,0,sizeof(line));memset(mie,0,sizeof(mie));memset(timer_pending,0,sizeof(timer_pending));memset(ipi_pending,0,sizeof(ipi_pending));memset(noop,0,sizeof(noop));memset(wfi_count,0,sizeof(wfi_count));memset(storm,0,sizeof(storm));memset(regs,0,sizeof(regs));memset(one_fail,0,sizeof(one_fail));memset(fired,0,sizeof(fired));
    for(unsigned k=0;k<2;k++){route[k]=clock_ok[k]=raw_ok[k]=status_ok[k]=pending_ok[k]=route_ok[k]=ipi_ok[k]=true;mc[k]=0;regs[SYSTIMER_TARGET0_CONF_REG+k]=SYSTIMER_TARGET0_PERIOD_MODE|(k?SYSTIMER_TARGET1_TIMER_UNIT_SEL:0);}
    regs[SYSTIMER_CONF_REG]=work(0)|work(1);regs[SYSTIMER_INT_ENA_REG]=3;h=0;now_us=0;inject_ipi=false;fail_reperiod=false;memset(alarm_us,0,sizeof(alarm_us));atomic_flag_clear(&tickless_reg_lock);atomic_store(&idle_ready,1);
}
int main(void){
    assert(myy_tickless_target(MYY_TICKLESS_MASK52-15,1)==0);
    assert(myy_tickless_wait_us(10000,false,true)==10000&&myy_tickless_wait_us(100,true,true)==100000&&myy_tickless_wait_us(100,true,false)==0);
    reset();mie[0]=true;myy_s31_idle_wait(500,false,false);assert(!wfi_count[0]&&mie[0]);
    myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==1&&idle_hart[0].tick_state==1&&idle_hart[0].tick_masked_ok&&mie[0]);
    assert(!(regs[SYSTIMER_CONF_REG]&work(0))&&(regs[SYSTIMER_CONF_REG]&work(1)));
    uint64_t start=now_us;myy_s31_idle_wait(10000,true,false);assert(now_us-start>=10000&&now_us-start<10200);assert(atomic_load(&idle_hart[0].tick_timer)==2);
    h=1;myy_s31_idle_wait(100,true,true);assert(idle_hart[1].tick_state==1&&!mie[1]);
    myy_s31_idle_wait(100,true,true);assert(idle_hart[1].tick_masked_ok);
    start=now_us;myy_s31_idle_wait(100,true,true);assert(now_us-start>=100000&&now_us-start<100200);
    start=now_us;myy_s31_idle_wait_limit(100,true,true,1000);assert(now_us-start>=1000&&now_us-start<1200);
    /* Doorbell arrives between timer arm and sleep; MIE stays masked until WFI returns. */
    inject_ipi=true;start=now_us;myy_s31_idle_wait(100,true,true);assert(now_us-start<200&&atomic_load(&idle_hart[1].tick_ipi)==1);
    h=0;myy_s31_idle_kick_render();h=1;start=now_us;myy_s31_idle_wait(100,true,true);assert(now_us-start<200&&atomic_load(&idle_hart[1].tick_ipi)==2);
    assert(!(regs[SYSTIMER_CONF_REG]&work(1))&&!mie[1]);
    /* One-shot alarm failure while awake must restore the proven 1ms path. */
    reset();one_fail[0]=true;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].tick_state==2&&idle_hart[0].qual==1);myy_s31_idle_wait(10000,true,false);assert(wfi_count[0]);assert(regs[SYSTIMER_TARGET0_CONF_REG]&SYSTIMER_TARGET0_PERIOD_MODE);assert(regs[SYSTIMER_CONF_REG]&work(1));
    reset();one_fail[0]=true;fail_reperiod=true;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].tick_state==2&&idle_hart[0].qual==2&&!wfi_count[0]);
    reset();h=1;ipi_ok[1]=false;myy_s31_idle_wait(100,true,true);myy_s31_idle_wait(100,true,true);assert(idle_hart[1].tick_state==2&&idle_hart[1].qual==1);
    reset();noop[0]=true;for(unsigned n=0;n<10;n++)myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].tick_state==2);
    reset();myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].tick_masked_ok);clock_ok[0]=false;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==2);
    puts("PASS actual tickless C mock: one-shot qualification, masked WFI, IPI before/during sleep, 10/100ms alarms, other-hart preservation, periodic fallback, no-op/clock failure, active bypass, 52bit wrap");return 0;
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_RESIDENT_TICKLESS=1 -I kernel -I ports/s31 "$T/check.c" -o "$T/check"
"$T/check"
