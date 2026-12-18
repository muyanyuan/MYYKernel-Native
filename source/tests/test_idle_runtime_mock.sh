#!/bin/sh
# Exercise the actual runtime C against a deterministic fake CLIC/SYSTIMER.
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
    if(now_us/1000u!=old/1000u)timer_pending[0]=timer_pending[1]=true;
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
    assert(reg==SYSTIMER_INT_ST_REG||reg==SYSTIMER_INT_RAW_REG);
    return (timer_pending[0]&&raw_ok[0]&&(reg==SYSTIMER_INT_RAW_REG||status_ok[0]))+2u*(timer_pending[1]&&raw_ok[1]&&(reg==SYSTIMER_INT_RAW_REG||status_ok[1]));
}
static void REG_WRITE(uint32_t reg,uint32_t v){assert(reg==2);for(unsigned k=0;k<2;k++)if(v&mask(k))timer_pending[k]=false;}
static uint32_t ipi_reg(unsigned x){return x+100;}
/* REG_READ must also support the doorbell; use a wrapper for extracted code. */
static uint32_t mock_reg_read(uint32_t reg){return reg>=100&&reg<102?ipi_pending[reg-100]:REG_READ(reg);}
#define REG_READ mock_reg_read
static void ipi_clear(unsigned x){ipi_pending[x]=false;}
static void ipi_send(unsigned x){ipi_pending[x]=true;}
static bool configure_local_route(unsigned x,bool clear){assert(x==h&&!clear&&!mie[h]);return route_ok[h];}
static void idle_hw_capture(unsigned x,myy_timer_diag*q){assert(x==h&&!mie[h]);q->map=TIMER_IRQ;q->clic=REG_READ(CLIC_INT_CTRL_REG(TIMER_IRQ));}
static bool snapshot(unsigned x,uint64_t *ticks){advance(1,true);*ticks=now_us*16u;return clock_ok[x];}
static void esp_rom_delay_us(uint32_t us){advance(us,true);}
#define esp_rom_printf printf
static void mock_wfi(void){
    assert(mie[h]&&line[h][TIMER_IRQ]);wfi_count[h]++;
    if(noop[h])return;
    /* If an IRQ was consumed immediately before WFI, next periodic tick
     * still wakes. Simulate mcycle stopping while waiting. */
    if(ipi_pending[h]&&line[h][IPI_IRQ])deliver();
    else advance(1000u-(unsigned)(now_us%1000u),false);
}
C
sed -n '/^\/\* Reuse the already qualified periodic SYSTIMER/,/^static IRAM void local_stop/{ /^static IRAM void local_stop/d; p; }' ports/s31/bringup.c | sed 's/__asm__ volatile("wfi":::"memory");/mock_wfi();/' >> "$T/check.c"
cat >> "$T/check.c" <<'C'
static void reset(void){
    memset(idle_hart,0,sizeof(idle_hart));memset(line,0,sizeof(line));memset(mie,0,sizeof(mie));memset(timer_pending,0,sizeof(timer_pending));memset(ipi_pending,0,sizeof(ipi_pending));memset(noop,0,sizeof(noop));memset(wfi_count,0,sizeof(wfi_count));memset(storm,0,sizeof(storm));
    for(unsigned k=0;k<2;k++){route[k]=clock_ok[k]=raw_ok[k]=status_ok[k]=pending_ok[k]=route_ok[k]=ipi_ok[k]=true;mc[k]=0;}
    h=0;now_us=0;atomic_store(&idle_ready,1);
}
int main(void){
    reset();
    /* Core0 active audio delay is never WFI, MIE untouched. */
    mie[0]=true;myy_s31_idle_wait(500,false,false);
    assert(wfi_count[0]==0&&mie[0]&&line[0][TIMER_IRQ]==0);
    mie[0]=false;uint64_t start=now_us;myy_s31_idle_wait(10000,true,false);
    assert(now_us-start>=10000&&now_us-start<11500);
    assert(idle_hart[0].qual==1&&wfi_count[0]>0&&!mie[0]&&!line[0][TIMER_IRQ]);
    assert(idle_hart[0].wfi_wall>idle_hart[0].wfi_cpu*10u);
    myy_s31_idle_sample(myy_s31_wall_cycles());
    for(unsigned n=0;n<110;n++)myy_s31_idle_wait(10000,true,false);
    myy_s31_idle_sample(myy_s31_wall_cycles());
    uint32_t s=atomic_load(&idle_hart[0].packed_sample);assert(myy_idle_sample_valid(s)&&myy_idle_unpack(s,0)>900);
    /* Publish mailbox doorbell while consumer has its IRQ disabled. If it
     * is consumed before WFI, periodic timer still returns within ~1ms. */
    myy_s31_idle_kick_render();h=1;start=now_us;myy_s31_idle_wait(100,true,true);
    assert(idle_hart[1].qual==1&&atomic_load(&idle_hart[1].ipi)==1&&!mie[1]);
    assert(now_us-start<4500&&wfi_count[1]==1);
    h=0;myy_s31_idle_kick_render();h=1;start=now_us;myy_s31_idle_wait(100,true,true);
    assert(now_us-start<1500&&atomic_load(&idle_hart[1].ipi)==2&&!mie[1]);
    /* Qualification timeout, clock failure, and no-op WFI all fall back. */
    reset();route[0]=false;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==2&&wfi_count[0]==0&&!mie[0]);
    assert(myy_rearm_stage(&idle_hart[0].diag)==5&&idle_hart[0].diag.ipi_count==1);
    for(unsigned stage=1;stage<=4;stage++){
        reset();if(stage==1)route_ok[0]=false;if(stage==2)raw_ok[0]=false;if(stage==3)status_ok[0]=false;if(stage==4)pending_ok[0]=false;
        myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==2&&wfi_count[0]==0&&!mie[0]&&myy_rearm_stage(&idle_hart[0].diag)==stage);
    }
    reset();storm[0]=true;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==2&&myy_rearm_stage(&idle_hart[0].diag)==6&&wfi_count[0]==0);
    reset();ipi_ok[0]=false;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==1&&idle_hart[0].diag.ipi_count==0&&wfi_count[0]>0);
    reset();h=1;ipi_ok[1]=false;myy_s31_idle_wait(100,true,true);assert(idle_hart[1].qual==1&&idle_hart[1].diag.ipi_count==0&&wfi_count[1]>0&&!line[1][IPI_IRQ]);
    reset();clock_ok[0]=false;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==2&&wfi_count[0]==0&&atomic_load(&idle_hart[0].clock_fail));
    reset();noop[0]=true;myy_s31_idle_wait(10000,true,false);assert(idle_hart[0].qual==2&&wfi_count[0]>=8&&wfi_count[0]<=64&&atomic_load(&idle_hart[0].fast_fail));
    unsigned n=wfi_count[0];myy_s31_idle_wait(10000,true,false);assert(wfi_count[0]==n);
    puts("PASS actual idle C mock: active audio bypass, timer wait, stopped mcycle, packed profile, IPI race, RAW/status/pending/ISR failure stages, interrupt storm rejection, independent IPI, clock/no-op fallback");return 0;
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_RESIDENT_TICKLESS=0 -I kernel -I ports/s31 "$T/check.c" -o "$T/check"
"$T/check"
