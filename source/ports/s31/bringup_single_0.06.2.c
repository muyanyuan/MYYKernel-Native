/* S31 single-core hardware bring-up. No FreeRTOS scheduling calls.
 * SDK bootloader and call_start_cpu0() initialize clocks/cache before the
 * strong start_cpu0() hook. No high-level IDF API is used after takeover.
 * Only integer M-mode tasks: no FPU/PIE/TLS/flash writes.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "native.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#if !CONFIG_IDF_TARGET_ESP32S31 || !CONFIG_ESP_SYSTEM_SINGLE_CORE_MODE
#error "S31 probe requires esp32s31 and single-core startup"
#endif
#if CONFIG_SECURE_ENABLE_TEE
#error "S31 probe does not support TEE"
#endif
#endif
#include "soc/soc.h"
#include "soc/clic_reg.h"
#include "soc/systimer_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/interrupt_core0_reg.h"

extern int esp_rom_printf(const char *, ...);
extern void esp_rom_delay_us(uint32_t);
extern void myy_s31_vector(void),myy_s31_mtvt(void);
#define TIMER_IRQ 18u
#define TICKS_PER_MS 16000u
#define MASK52 ((UINT64_C(1)<<52)-1)
#define END_MS 250u
#define CSR_READ(csr) ({uint32_t v; __asm__ volatile("csrr %0," #csr:"=r"(v));v;})
#define CSR_WRITE(csr,v) __asm__ volatile("csrw " #csr ",%0"::"r"((uint32_t)(v)):"memory")
#define BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#define IRQ_OFF() __asm__ volatile("csrci mstatus,8":::"memory")
#define IRQ_ON() __asm__ volatile("csrsi mstatus,8":::"memory")
#define IRAM __attribute__((section(".iram1.myy_s31_c")))
_Alignas(16) uint8_t myy_irq_stack[4096];
static _Alignas(16) uint8_t stacks[2][NK_STACK];
static nk_sched sched;
static nk_frame *idle_frame;
static volatile uint32_t counters[2],irq_count,done,result;
static volatile uint32_t fault_cause,fault_pc,fault_val;
static uint64_t epoch;
static bool launched;
static volatile uint32_t fault_reporting, task_reported, first_trap_reported;
/* Short independent records: a USB reset cannot hide all state. */
static void dump_irq(const char *stage) {
    esp_rom_printf("MYYK %s irq=%u\n",stage,irq_count);
    esp_rom_printf("MYYK RAW=%08x ST=%08x\n",
        REG_READ(SYSTIMER_INT_RAW_REG),REG_READ(SYSTIMER_INT_ST_REG));
    esp_rom_printf("MYYK CONF=%08x ENA=%08x\n",
        REG_READ(SYSTIMER_CONF_REG),REG_READ(SYSTIMER_INT_ENA_REG));
    esp_rom_printf("MYYK CLIC=%08x ROUTE=%u\n",
        REG_READ(CLIC_INT_CTRL_REG(TIMER_IRQ)),
        REG_GET_FIELD(INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP_REG,INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP));
    esp_rom_printf("MYYK MSTATUS=%08x THRESH=%08x\n",CSR_READ(mstatus),CSR_READ(0x347));
    esp_rom_printf("MYYK MTVEC=%08x MTVT=%08x\n",CSR_READ(mtvec),CSR_READ(0x307));
    esp_rom_printf("MYYK TASKS=%u/%u\n",counters[0],counters[1]);
}
static IRAM bool snapshot(uint64_t *v) {
    REG_WRITE(SYSTIMER_UNIT0_OP_REG,SYSTIMER_TIMER_UNIT0_UPDATE);
    for (unsigned i=0;i<100000u;i++) {
        if(REG_READ(SYSTIMER_UNIT0_OP_REG)&SYSTIMER_TIMER_UNIT0_VALUE_VALID) {
            uint32_t hi=REG_READ(SYSTIMER_UNIT0_VALUE_HI_REG);
            uint32_t lo=REG_READ(SYSTIMER_UNIT0_VALUE_LO_REG);
            *v=((uint64_t)(hi&0xfffffu)<<32)|lo;
            return true;
        }
    }
    return false;
}
static IRAM void timer_stop(void) {
    REG_CLR_BIT(SYSTIMER_INT_ENA_REG,SYSTIMER_TARGET0_INT_ENA);
    REG_CLR_BIT(SYSTIMER_CONF_REG,SYSTIMER_TARGET0_WORK_EN);
    REG_WRITE(SYSTIMER_INT_CLR_REG,SYSTIMER_TARGET0_INT_CLR);
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(TIMER_IRQ)=0;
    BARRIER();
}
static IRAM void fatal(nk_frame *f) {
    fault_cause=f->pad[0];fault_pc=f->pc;fault_val=CSR_READ(mtval);
    timer_stop();IRQ_OFF();
    /* Print once; if the console itself faults, avoid recursive logging. */
    if (!fault_reporting) {
        fault_reporting=1;
        esp_rom_printf("MYYK FATAL: cause=%08x pc=%08x mtval=%08x status=%08x irq=%u task0=%u task1=%u\\n",
            fault_cause,fault_pc,fault_val,f->status,irq_count,counters[0],counters[1]);
    }
    for(;;)__asm__ volatile("wfi");
}
static void worker0(void) {for(;;)counters[0]++;}
static void worker1(void) {for(;;)counters[1]++;}
static void unexpected_return(void){IRQ_OFF();for(;;){}}
static nk_frame *make_frame(unsigned id,void(*fn)(void),const nk_frame *initial){
    uintptr_t top=(uintptr_t)&stacks[id][NK_STACK];
    nk_frame*f=(nk_frame*)(top-sizeof(*f));
    *f=(nk_frame){0};
    f->x[1]=(uint32_t)(uintptr_t)unexpected_return;
    f->x[2]=(uint32_t)top;
    f->x[3]=initial->x[3];f->x[4]=initial->x[4];
    f->pc=(uint32_t)(uintptr_t)fn;
    /* Take CLIC previous priority and mstatus from the first actual trap,
       not a guessed standard-RISC-V reset frame. */
    f->status=initial->status;f->pad[0]=initial->pad[0];
    return f;
}
IRAM nk_frame *myy_s31_dispatch(nk_frame *f){
    uint32_t cause=f->pad[0];
    if(!first_trap_reported) { first_trap_reported=1; esp_rom_printf("MYYK FIRST TRAP: cause=%08x pc=%08x status=%08x raw=%08x st=%08x\\n",
        cause,f->pc,f->status,REG_READ(SYSTIMER_INT_RAW_REG),REG_READ(SYSTIMER_INT_ST_REG)); }
    if(!(cause&0x80000000u)||(cause&0xfffu)!=TIMER_IRQ||
       !(REG_READ(SYSTIMER_INT_ST_REG)&SYSTIMER_TARGET0_INT_ST))fatal(f);
    REG_WRITE(SYSTIMER_INT_CLR_REG,SYSTIMER_TARGET0_INT_CLR);
    BARRIER();
    irq_count++;
    if(!launched){
        idle_frame=f;
        nk_init(&sched,0);
        if(nk_add(&sched,NK_AUDIO,5,2,5,make_frame(0,worker0,f))!=0||
           nk_add(&sched,NK_GRAPHICS,10,3,10,make_frame(1,worker1,f))!=1)fatal(f);
        launched=true;
        /* Epoch is the first timer interrupt, not boot. */
        if(!snapshot(&epoch))fatal(f);
    }else if(sched.current>=0)sched.t[sched.current].frame=f;
    else idle_frame=f;
    uint64_t now;
    if(!snapshot(&now))fatal(f);
    uint64_t ms=((now-epoch)&MASK52)/TICKS_PER_MS;
    int next=nk_dispatch(&sched,ms,NK_TICK);
    if(irq_count==1) esp_rom_printf("MYYK FIRST DISPATCH: next=%d pc=%08x sp=%08x\\n",
        next,(next<0?idle_frame:sched.t[next].frame)->pc,
        (next<0?idle_frame:sched.t[next].frame)->x[2]);
    if(counters[0] && counters[1] && !task_reported) {
        task_reported=1;
        esp_rom_printf("MYYK BOTH TASKS RAN: irq=%u task0=%u task1=%u\\n",irq_count,counters[0],counters[1]);
    }
    if(ms>=END_MS){
        timer_stop();
        result=(counters[0]>0&&counters[1]>0&&sched.t[0].throttles>0&&
                sched.t[1].throttles>0&&sched.switches>10&&irq_count>100)?1u:2u;
        done=1;
        return idle_frame;
    }
    return next<0?idle_frame:sched.t[next].frame;
}
static bool timer_init(void){
    /* SDK systimer_ll: XTAL source, 40 MHz / 2.5 = 16 MHz. */
    REG_CLR_BIT(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG,HP_SYS_CLKRST_REG_SYSTIMER_CLK_SRC_SEL);
    REG_SET_BIT(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG,
        HP_SYS_CLKRST_REG_SYSTIMER_APB_CLK_EN|HP_SYS_CLKRST_REG_SYSTIMER_CLK_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG,HP_SYS_CLKRST_REG_SYSTIMER_RST_EN);
    REG_CLR_BIT(SYSTIMER_CONF_REG,SYSTIMER_TIMER_UNIT0_CORE0_STALL_EN|
        SYSTIMER_TIMER_UNIT0_CORE1_STALL_EN|SYSTIMER_TARGET0_WORK_EN);
    REG_SET_BIT(SYSTIMER_CONF_REG,SYSTIMER_CLK_EN|SYSTIMER_TIMER_UNIT0_WORK_EN);
    uint64_t a,b;
    if(!snapshot(&a))return false;
    esp_rom_delay_us(100);
    if(!snapshot(&b)||((b-a)&MASK52)==0)return false;
    /* Alarm 0 uses counter 0, 1 ms periodic alarm. */
    REG_WRITE(SYSTIMER_TARGET0_CONF_REG,SYSTIMER_TARGET0_PERIOD_MODE|TICKS_PER_MS);
    REG_WRITE(SYSTIMER_COMP0_LOAD_REG,SYSTIMER_TIMER_COMP0_LOAD);
    REG_WRITE(SYSTIMER_INT_CLR_REG,SYSTIMER_TARGET0_INT_CLR);
    return true;
}
/* Keep the CPU masked during preflight, independently verify alarm
   generation, peripheral status and interrupt-matrix pending. */
static bool wait_bit(uint32_t reg,uint32_t mask) {
    uint32_t begin=CSR_READ(mcycle);
    for(unsigned i=0;i<2000000u;i++){
        if(REG_READ(reg)&mask)return true;
        if((uint32_t)(CSR_READ(mcycle)-begin)>6000000u)break;
    }
    return false;
}
static bool timer_preflight(void) {
    REG_CLR_BIT(SYSTIMER_INT_ENA_REG,SYSTIMER_TARGET0_INT_ENA);
    REG_WRITE(SYSTIMER_INT_CLR_REG,SYSTIMER_TARGET0_INT_CLR);
    REG_SET_BIT(SYSTIMER_CONF_REG,SYSTIMER_TARGET0_WORK_EN);
    BARRIER();
    if(!wait_bit(SYSTIMER_INT_RAW_REG,SYSTIMER_TARGET0_INT_RAW)){
        dump_irq("TIMER RAW TIMEOUT");
        return false;
    }
    esp_rom_printf("MYYK TIMER RAW OK: %08x\n",REG_READ(SYSTIMER_INT_RAW_REG));
    REG_SET_BIT(SYSTIMER_INT_ENA_REG,SYSTIMER_TARGET0_INT_ENA);
    BARRIER();
    if(!wait_bit(SYSTIMER_INT_ST_REG,SYSTIMER_TARGET0_INT_ST)){
        dump_irq("TIMER ST TIMEOUT");
        return false;
    }
    esp_rom_printf("MYYK TIMER ST OK: %08x\n",REG_READ(SYSTIMER_INT_ST_REG));
    /* MIE is still masked; enable the CPU line before testing pending,
       so the diagnostic also works if pending observation is IE-gated. */
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(TIMER_IRQ)=1;
    BARRIER();
    if(!(REG_READ(CLIC_INT_CTRL_REG(TIMER_IRQ))&CLIC_INT_IE)){
        dump_irq("CLIC ENABLE FAILED");
        return false;
    }
    if(!wait_bit(CLIC_INT_CTRL_REG(TIMER_IRQ),CLIC_INT_IP)){
        dump_irq("CLIC PENDING TIMEOUT");
        return false;
    }
    esp_rom_printf("MYYK CLIC PENDING OK: %08x\n",REG_READ(CLIC_INT_CTRL_REG(TIMER_IRQ)));
    return true;
}
static bool clic_init(void){
    uint32_t count=REG_GET_FIELD(CLIC_INT_INFO_REG,CLIC_INT_INFO_NUM_INT);
    if(count!=48u||CSR_READ(mhartid)!=0u)return false;
    /* SDK clears routing before calling start_cpu0; test owns a single
       otherwise-unused interrupt, and installs its own complete vector table. */
    REG_SET_FIELD(CLIC_INT_CONFIG_REG,CLIC_INT_CONFIG_MNLBITS,NLBITS);
    REG_SET_FIELD(INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP_REG,
        INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP,TIMER_IRQ);
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(TIMER_IRQ)=0;
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_ATTR_REG(TIMER_IRQ)=0; /* diagnostic: level, non-vectored via mtvec */
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_CTL_REG(TIMER_IRQ)=0x3fu; /* level 1 */
    CSR_WRITE(mtvec,((uintptr_t)myy_s31_vector)|3u);
    CSR_WRITE(0x307,(uintptr_t)myy_s31_mtvt);
    CSR_WRITE(0x347,0x1fu);
    BARRIER();
    return (CSR_READ(mtvec)&3u)==3u&&
           REG_GET_FIELD(INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP_REG,
                INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP)==TIMER_IRQ;
}
/* A terminal result intentionally leaves the original watchdog enabled.
   It may reset the board after the result; do not disable safety timers. */
static __attribute__((noreturn)) void halt_probe(void){
    IRQ_OFF();
    timer_stop();
    for(;;)__asm__ volatile("wfi");
}
__attribute__((noreturn,used)) void start_cpu0(void){
    IRQ_OFF();
    esp_rom_printf("\nMYYK 0.06.2 S31 staged IRQ diagnostic\n");
    if(!timer_init()||!clic_init()){
        esp_rom_printf("MYYK S31 FAIL: timer/CLIC setup\n");
        halt_probe();
    }
    esp_rom_printf("MYYK TIMER COUNTER OK\n");
    if(!timer_preflight())halt_probe();
    /* Leave the verified pending level asserted for the first trap. */
    esp_rom_printf("MYYK ARM CPU IRQ\n");
    uint32_t begin=CSR_READ(mcycle);
    BARRIER();IRQ_ON();
    /* No ROM calls here: the first worker's trap logging cannot interrupt
       ROM delay or console output. A cycle budget is about 1s at 300MHz;
       if mcycle is stopped, the iteration bound still terminates idle. */
    for(unsigned i=0;!done&&i<50000000u;i++){
        if((uint32_t)(CSR_READ(mcycle)-begin)>300000000u)break;
        __asm__ volatile("nop");
    }
    IRQ_OFF();
    if(!done) {
        dump_irq("CPU IRQ/COMPLETION TIMEOUT");
        halt_probe();
    }
    esp_rom_printf("MYYK S31 %s: irq=%u switches=%u\n",
        result==1?"PASS":"FAIL",irq_count,sched.switches);
    esp_rom_printf("MYYK TASKS=%u/%u\n",counters[0],counters[1]);
    esp_rom_printf("MYYK THROTTLE=%u/%u\n",sched.t[0].throttles,sched.t[1].throttles);
    halt_probe();
}
/* IDF component linking may still require app_main. Never use it as
   the entry; if reached, report that the strong boot hook did not win. */
void app_main(void){esp_rom_printf("MYYK ERROR: unexpected app_main\n");for(;;){}}
