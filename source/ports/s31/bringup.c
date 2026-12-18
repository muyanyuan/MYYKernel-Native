/* S31 dual-core PSRAM and hardware IPI probe. The ROM/IDF early boot
 * starts both HP harts. Both strong startup hooks bypass RTOS startup.
 * Only core 0 prints. Shared timer configuration has a single writer.
 * Each hart owns one timer unit, comparator, scheduler and IRQ stack.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include "native.h"
#include "s31_context.h"
#include "ipc.h"
#include "resources.h"
#include "memory_runtime.h"
#include "arena_stress.h"
#include "service_probe.h"
#include "service_watch.h"
#include "wireless_abi.h"
#include "idle_policy.h"
#include "idle_runtime.h"
#include "profile.h"
extern void esp_rom_delay_us(uint32_t);
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "esp_psram.h"
#if !CONFIG_SPIRAM_BOOT_INIT || !CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY || !CONFIG_SPIRAM_USE_MEMMAP
#error "Enable boot PSRAM init, external BSS and unmanaged mapped PSRAM"
#endif
#if !CONFIG_IDF_TARGET_ESP32S31 || CONFIG_ESP_SYSTEM_SINGLE_CORE_MODE || CONFIG_FREERTOS_UNICORE
#error "Select ESP32-S31 dual-core mode (clean sdkconfig)"
#endif
#if CONFIG_SECURE_ENABLE_TEE
#error "Probe does not support TEE"
#endif
#endif
#include "soc/soc.h"
#include "soc/clic_reg.h"
#include "watchdog_probe.h"
#include "soc/systimer_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/hp_system_reg.h"
#include "soc/interrupt_core0_reg.h"
#include "soc/interrupt_core1_reg.h"
extern int esp_rom_printf(const char *, ...);
extern void startup_resume_other_cores(void);
extern bool myy_s31_gdma_probe(void);
extern void myy_s31_vector(void),myy_s31_mtvt(void);
#include "audio_irq.h"
#define TIMER_IRQ 18u
#define IPI_IRQ 19u
#define IPI_COUNT 64u
#define POOL_BYTES (1024u*1024u)
#define BLOCK_BYTES (64u*1024u)
#define TICKS_PER_MS 16000u
#define END_MS 500u
#define MSG_COUNT 128u
#define MASK52 ((UINT64_C(1)<<52)-1)
#define CSR_READ(csr) ({uint32_t v; __asm__ volatile("csrr %0," #csr:"=r"(v));v;})
#define CSR_WRITE(csr,v) __asm__ volatile("csrw " #csr ",%0"::"r"((uint32_t)(v)):"memory")
#define BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#define IRQ_OFF() __asm__ volatile("csrci mstatus,8":::"memory")
#define IRQ_ON() __asm__ volatile("csrsi mstatus,8":::"memory")
#define IRAM __attribute__((section(".iram1.myy_s31_c")))
_Alignas(16) uint8_t myy_irq_stack[2][4096];
/* Core0 audio trap assembly owns updates. Reset/read with EOF disabled. */
volatile uint32_t myy_audio_trap_stats[4];
static _Alignas(16) uint8_t stacks[2][2][NK_STACK];
typedef struct {
    nk_sched sched;
    nk_frame *idle;
    uint64_t epoch;
    bool launched;
    volatile uint32_t loops[2], sent, received, errors;
    volatile uint32_t irq, cause, pc, mtval;
    volatile uint32_t reg_error, low_high;
    _Atomic uint32_t stage, done;
} core_state;
static _Alignas(64) core_state cores[2];
static nk_mailbox mail[2];
static _Atomic uint32_t go, memory_ready, boot_retired;
static _Atomic uint32_t ipi_rx[2];
static uint32_t ipi_tx[2];
/* Linker reserves these arrays in mapped PSRAM, not the SDK heap.
 * Standalone compile uses the same section prefix, but does not prove mapping. */
#ifdef ESP_PLATFORM
#define EXT_BSS EXT_RAM_BSS_ATTR
#else
#define EXT_BSS __attribute__((section(".ext_ram.bss.myy")))
#endif
static EXT_BSS _Alignas(64) uint32_t psram[2][POOL_BYTES/4];
static nk_pool pools[2];
static nk_handle leases[2][POOL_BYTES/BLOCK_BYTES];
/* Explicit linker-owned SRAM; no use of nominal RAM tail or SDK heap. */
#define RUNTIME_SRAM_BYTES (64u*1024u)
static _Alignas(64) unsigned char runtime_sram[RUNTIME_SRAM_BYTES];
static mya_arena runtime_arena[2];
static bool runtime_memory_ready;
static ns_lock service_gates[2];
static _Alignas(64) ns_probe service_probe;
static _Atomic uint32_t service_go,service_qualified;
#ifndef MYY_SERVICE_PROBE
#define MYY_SERVICE_PROBE 1
#endif
static unsigned boot_task_used[2][2], boot_irq_used[2], boot_guard_ok[2];
#define STACK_MARK 0xa5u
static void boot_stack_fill(void){
    for(unsigned h=0;h<2;h++){
        for(unsigned i=0;i<sizeof(myy_irq_stack[h]);i++)myy_irq_stack[h][i]=STACK_MARK;
        for(unsigned t=0;t<2;t++)for(unsigned i=0;i<NK_STACK;i++)stacks[h][t][i]=STACK_MARK;
    }
}
static unsigned stack_used(const volatile uint8_t *p,unsigned n){
    unsigned i=0;while(i<n&&p[i]==STACK_MARK)i++;return n-i;
}
static void boot_stack_sample(unsigned h){
    for(unsigned t=0;t<2;t++)boot_task_used[h][t]=stack_used(stacks[h][t],NK_STACK);
    boot_irq_used[h]=stack_used(myy_irq_stack[h],sizeof(myy_irq_stack[h]));
    unsigned ok=1;
    for(unsigned i=0;i<64u;i++){if(myy_irq_stack[h][i]!=STACK_MARK)ok=0;for(unsigned t=0;t<2;t++)if(stacks[h][t][i]!=STACK_MARK)ok=0;}
    boot_guard_ok[h]=ok;
}
/* Retired boot task stacks become an 8 KiB service stack per hart.
 * Timer scheduling is disabled before reuse. Services remain cooperative. */
#ifndef MYY_RESIDENT_REUSE_STACKS
#define MYY_RESIDENT_REUSE_STACKS 1
#endif
static _Atomic unsigned resident_stack_peak[2],resident_stack_guard[2],resident_stack_live[2];
extern void myy_s31_stack_enter(uintptr_t,void (*)(void)) __attribute__((noreturn));
static __attribute__((noreturn)) void enter_service_stack(unsigned h,void(*entry)(void)){
    if(MYY_RESIDENT_REUSE_STACKS){
        for(unsigned t=0;t<2;t++)for(unsigned i=0;i<NK_STACK;i++)stacks[h][t][i]=STACK_MARK;
        atomic_store_explicit(&resident_stack_guard[h],1,memory_order_relaxed);
        atomic_store_explicit(&resident_stack_live[h],1,memory_order_release);
        myy_s31_stack_enter((uintptr_t)&stacks[h][1][NK_STACK],entry);
    }
    entry();for(;;)__asm__ volatile("wfi");
}
bool myy_s31_resident_stack_sample(void){
    unsigned h=CSR_READ(mhartid);
    if(h>1u||!atomic_load_explicit(&resident_stack_live[h],memory_order_acquire))return true;
    const volatile uint8_t *base=(const volatile uint8_t *)(const void *)&stacks[h];
    unsigned used=stack_used(base,sizeof(stacks[h]));
    unsigned old=atomic_load_explicit(&resident_stack_peak[h],memory_order_relaxed);
    if(used>old)atomic_store_explicit(&resident_stack_peak[h],used,memory_order_relaxed);
    bool ok=true;for(unsigned i=0;i<64u;i++)if(base[i]!=STACK_MARK)ok=false;
    if(!ok)atomic_store_explicit(&resident_stack_guard[h],0,memory_order_release);
    return ok;
}
void myy_s31_resident_stack_report(void){
    esp_rom_printf("MYYK STACK RESIDENT C0_PEAK=%u C1_PEAK=%u C0_GUARD=%u C1_GUARD=%u C0_LIVE=%u C1_LIVE=%u LIMIT=%u METHOD=PATTERN_ESTIMATE\n",
        atomic_load_explicit(&resident_stack_peak[0],memory_order_relaxed),atomic_load_explicit(&resident_stack_peak[1],memory_order_relaxed),
        atomic_load_explicit(&resident_stack_guard[0],memory_order_acquire),atomic_load_explicit(&resident_stack_guard[1],memory_order_acquire),
        atomic_load_explicit(&resident_stack_live[0],memory_order_acquire),atomic_load_explicit(&resident_stack_live[1],memory_order_acquire),2u*NK_STACK);
}
bool myy_mem_take(myy_ram_region r,mya_owner o,uint32_t n,uint32_t align,mya_handle *h,void **p){
    if(CSR_READ(mhartid)!=0||!runtime_memory_ready||(unsigned)r>1u)return false;
    return ns_arena_take(&service_gates[r],&runtime_arena[r],o,n,align,h,p)==NS_OK;
}
bool myy_mem_put(myy_ram_region r,mya_handle h){
    if(CSR_READ(mhartid)!=0||!runtime_memory_ready||(unsigned)r>1u)return false;
    return ns_arena_put(&service_gates[r],&runtime_arena[r],h)==NS_OK;
}
ns_result myy_mem_shared_take(myy_ram_region r,mya_owner o,uint32_t n,uint32_t align,mya_handle *h,void **p){
    if(h)*h=(mya_handle){UINT32_MAX,0};
    if(p)*p=0;
    if((unsigned)r>1u||!atomic_load_explicit(&service_qualified,memory_order_acquire))return NS_INVALID;
    return ns_arena_take(&service_gates[r],&runtime_arena[r],o,n,align,h,p);
}
ns_result myy_mem_shared_put(myy_ram_region r,mya_handle h){
    if((unsigned)r>1u||!atomic_load_explicit(&service_qualified,memory_order_acquire))return NS_INVALID;
    return ns_arena_put(&service_gates[r],&runtime_arena[r],h);
}
void myy_mem_report(void){
    if(CSR_READ(mhartid)!=0||!runtime_memory_ready)return;
    for(unsigned r=0;r<2;r++){
        if(!ns_lock_try(&service_gates[r]))continue;
        mya_stats s=mya_get_stats(&runtime_arena[r]);
        ns_lock_release(&service_gates[r]);
        esp_rom_printf("MYYK ARENA %s TOTAL=%u USED=%u FREE=%u LARGEST=%u PEAK=%u LIVE=%u FAIL=%u BAD_FREE=%u DMA=UNQUALIFIED OWNER=CORE0\n",
            r?"PSRAM":"SRAM",s.capacity,s.used,s.free,s.largest,s.peak,s.live,s.failures,s.bad_free);
    }
}
/* Both startup tasks retired, their leases invalidated. No probe DMA points
 * into psram[] (used only by memory_fill/check). Reuse exactly that object.
 * No allocation beyond linker-owned arrays. */
static bool runtime_memory_init(void){
    if(!mya_init(&runtime_arena[0],runtime_sram,sizeof(runtime_sram))||
       !mya_init(&runtime_arena[1],&psram,sizeof(psram)))return false;
    if(!mya_set_quota(&runtime_arena[0],MYA_APP,16u*1024u)||
       !mya_set_quota(&runtime_arena[0],MYA_NETWORK,32u*1024u)||
       !mya_set_quota(&runtime_arena[1],MYA_APP,512u*1024u)||
       !mya_set_quota(&runtime_arena[1],MYA_NETWORK,768u*1024u))return false;
    /* Allocate the full arena, write/read page markers, free, then verify
     * implicit coalescing. Boot PSRAM already passed full cross-hart check. */
    for(unsigned r=0;r<2;r++){
        mya_arena *a=&runtime_arena[r];mya_handle h;void *p;
        if(!mya_take(a,MYA_SYSTEM,a->capacity,64,&h,&p))return false;
        volatile unsigned char *v=p;
        for(unsigned i=0;i<a->capacity;i+=64u){
            uint32_t mark=(i>>6)^0x5ac719b3u;
            for(unsigned b=0;b<4;b++)v[i+b]=(unsigned char)(mark>>(8u*b));
        }
        BARRIER();
        for(unsigned i=0;i<a->capacity;i+=64u){
            uint32_t mark=(i>>6)^0x5ac719b3u;
            for(unsigned b=0;b<4;b++)if(v[i+b]!=(unsigned char)(mark>>(8u*b)))return false;
        }
        if(!mya_put(a,h)||mya_ptr(a,h))return false;
        mya_stats st=mya_get_stats(a);
        if(st.free!=a->capacity||st.largest!=st.free||st.live)return false;
        mya_handle x,y,z;void *xp,*yp,*zp;
        if(!mya_take(a,MYA_APP,64,64,&x,&xp)||!mya_take(a,MYA_SYSTEM,128,128,&y,&yp)||
           !mya_put(a,x)||!mya_take(a,MYA_SYSTEM,64,64,&z,&zp)||xp!=zp||mya_ptr(a,x)||
           !mya_put(a,y)||!mya_put(a,z))return false;
        st=mya_get_stats(a);if(st.free!=a->capacity||st.largest!=st.free||st.live)return false;
        mya_stress_result stress;bool ok=mya_stress(a,2048u,myy_rwdt_feed,&stress);
        esp_rom_printf("MYYK ARENA STRESS %s RESULT=%s OPS=%u CHECK_BYTES=%u PEAK=%u CODE=%u\n",r?"PSRAM":"SRAM",ok?"PASS":"FAIL",stress.ops,stress.checks,stress.peak,stress.code);
        if(!ok)return false;
        /* Boot diagnostics do not inflate application runtime peak. */
        a->peak=0;myy_rwdt_feed();
    }
    for(unsigned r=0;r<2;r++)ns_lock_init(&service_gates[r]);
    runtime_memory_ready=true;
    esp_rom_printf("MYYK MEMORY RECLAIM RESULT=PASS PSRAM_BYTES=%u SRAM_ARENA=%u BOOT_STACKS=RETAINED PCM_DMA=UNCHANGED\n",(unsigned)sizeof(psram),(unsigned)sizeof(runtime_sram));
    esp_rom_printf("MYYK STACK BOOT C0_T0=%u C0_T1=%u C1_T0=%u C1_T1=%u IRQ0=%u IRQ1=%u TASK_LIMIT=%u IRQ_LIMIT=%u METHOD=PATTERN_ESTIMATE\n",
        boot_task_used[0][0],boot_task_used[0][1],boot_task_used[1][0],boot_task_used[1][1],boot_irq_used[0],boot_irq_used[1],(unsigned)NK_STACK,(unsigned)sizeof(myy_irq_stack[0]));
    myy_mem_report();return true;
}
static uint32_t mem_errors[2];
static uint32_t mem_words[2];
static uint32_t pattern(unsigned h,uint32_t i){
    return (i*0x9e3779b9u) ^ (h?0x569ad3b7u:0xa56d2c19u);
}
static bool memory_fill(unsigned h){
    if(!nk_pool_init(&pools[h],psram[h],POOL_BYTES,BLOCK_BYTES,64,NK_MEM_PSRAM,
                     h?NK_GRAPHICS_POOL:NK_AUDIO_POOL))return false;
    for(unsigned b=0;b<POOL_BYTES/BLOCK_BYTES;b++){
        void *ptr;
        if(!nk_pool_take(&pools[h],&leases[h][b],&ptr) ||
           ptr!=(void*)&psram[h][b*(BLOCK_BYTES/4)])return false;
        volatile uint32_t *v=ptr;
        for(unsigned i=0;i<BLOCK_BYTES/4;i++)v[i]=pattern(h,b*(BLOCK_BYTES/4)+i);
    }
    nk_handle spare;void *ptr;
    if(nk_pool_take(&pools[h],&spare,&ptr))return false;
    BARRIER();return true;
}
static bool memory_check(unsigned h){
    unsigned other=h^1;
    const volatile uint32_t *v=psram[other];
    for(unsigned i=0;i<POOL_BYTES/4;i++){
        if(v[i]!=pattern(other,i))mem_errors[h]++;
        mem_words[h]++;
    }
    return mem_errors[h]==0;
}
static inline uint32_t ipi_reg(unsigned h){
    return h?HP_SYSTEM_CPU_INT_FROM_CPU_1_REG:HP_SYSTEM_CPU_INT_FROM_CPU_0_REG;
}
static inline void ipi_clear(unsigned h){REG_WRITE(ipi_reg(h),0);BARRIER();}
static inline void ipi_send(unsigned h){
    BARRIER();
    REG_WRITE(ipi_reg(h),h?HP_SYSTEM_CPU_INT_FROM_CPU_1:HP_SYSTEM_CPU_INT_FROM_CPU_0);
    BARRIER();
}

enum { ENTERED=1, RAW_OK, ST_OK, PENDING_OK, RUNNING, FINISHED, FAILED };
static inline unsigned hart(void){return CSR_READ(mhartid);}
static inline uint32_t mask(unsigned h){return 1u<<h;}
static IRAM bool snapshot(unsigned h,uint64_t*v){
    uint32_t op=h?SYSTIMER_UNIT1_OP_REG:SYSTIMER_UNIT0_OP_REG;
    REG_WRITE(op,h?SYSTIMER_TIMER_UNIT1_UPDATE:SYSTIMER_TIMER_UNIT0_UPDATE);
    for(unsigned i=0;i<100000;i++){
        if(REG_READ(op)&(h?SYSTIMER_TIMER_UNIT1_VALUE_VALID:SYSTIMER_TIMER_UNIT0_VALUE_VALID)){
            uint32_t hi=REG_READ(h?SYSTIMER_UNIT1_VALUE_HI_REG:SYSTIMER_UNIT0_VALUE_HI_REG);
            uint32_t lo=REG_READ(h?SYSTIMER_UNIT1_VALUE_LO_REG:SYSTIMER_UNIT0_VALUE_LO_REG);
            *v=((uint64_t)(hi&0xfffffu)<<32)|lo;return true;
        }
    }return false;
}
/* Current hart only. Re-establish the boot-qualified CLIC route without
 * altering boot scheduler state, audio IRQ 20, or the other hart. */
static bool configure_local_route(unsigned h,bool clear_ipi){
    if(REG_GET_FIELD(CLIC_INT_INFO_REG,CLIC_INT_INFO_NUM_INT)!=48u)return false;
    /* SDK interrupt_reg.h: CLIC base addresses address the CURRENT core. */
    REG_SET_FIELD(CLIC_INT_CONFIG_REG,CLIC_INT_CONFIG_MNLBITS,NLBITS);
    if(h)REG_SET_FIELD(INTERRUPT_CORE1_SYSTIMER_TARGET1_INTR_MAP_REG,INTERRUPT_CORE1_SYSTIMER_TARGET1_INTR_MAP,TIMER_IRQ);
    else REG_SET_FIELD(INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP_REG,INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP,TIMER_IRQ);
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(TIMER_IRQ)=0;
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_ATTR_REG(TIMER_IRQ)=0;
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_CTL_REG(TIMER_IRQ)=0x3fu;
    /* Route destination-specific level interrupt from HP_SYSTEM. */
    if(h)REG_SET_FIELD(INTERRUPT_CORE1_CPU_INTR_FROM_CPU_1_MAP_REG,INTERRUPT_CORE1_CPU_INTR_FROM_CPU_1_MAP,IPI_IRQ);
    else REG_SET_FIELD(INTERRUPT_CORE0_CPU_INTR_FROM_CPU_0_MAP_REG,INTERRUPT_CORE0_CPU_INTR_FROM_CPU_0_MAP,IPI_IRQ);
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(IPI_IRQ)=0;
    if(clear_ipi)ipi_clear(h);
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_ATTR_REG(IPI_IRQ)=0;
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_CTL_REG(IPI_IRQ)=0x3fu;
    CSR_WRITE(mtvec,((uintptr_t)myy_s31_vector)|3u);
    CSR_WRITE(0x307,(uintptr_t)myy_s31_mtvt);CSR_WRITE(0x347,0x1fu);
    BARRIER();
    return true;
}
#include "idle_rearm.h"
static void idle_hw_capture(unsigned h,myy_timer_diag *q){
    q->conf=REG_READ(SYSTIMER_CONF_REG);
    q->target_conf=REG_READ(h?SYSTIMER_TARGET1_CONF_REG:SYSTIMER_TARGET0_CONF_REG);
    q->ena=REG_READ(SYSTIMER_INT_ENA_REG);
    q->raw_reg=REG_READ(SYSTIMER_INT_RAW_REG);
    q->status_reg=REG_READ(SYSTIMER_INT_ST_REG);
    q->clic=REG_READ(CLIC_INT_CTRL_REG(TIMER_IRQ));
    q->map=h?REG_GET_FIELD(INTERRUPT_CORE1_SYSTIMER_TARGET1_INTR_MAP_REG,INTERRUPT_CORE1_SYSTIMER_TARGET1_INTR_MAP):REG_GET_FIELD(INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP_REG,INTERRUPT_CORE0_SYSTIMER_TARGET0_INTR_MAP);
    q->mstatus=CSR_READ(mstatus);q->mintthresh=CSR_READ(0x347);q->mintstatus=CSR_READ(0xfb1);
    q->mtvec=CSR_READ(mtvec);q->mtvt=CSR_READ(0x307);
}
/* Reuse the already qualified periodic SYSTIMER routing after both boot
 * schedulers retire. Core0 owns shared configuration; foreground harts only
 * manipulate their own CLIC enable byte and W1C bit. No resident preemption. */
#ifndef MYY_RESIDENT_WFI
#define MYY_RESIDENT_WFI 1
#endif
#ifndef MYY_RESIDENT_TICKLESS
#define MYY_RESIDENT_TICKLESS 1
#endif
#ifndef MYY_TICKLESS_CORE_MASK
#define MYY_TICKLESS_CORE_MASK 3u
#endif
#ifndef MYY_WFI_CORE_MASK
#define MYY_WFI_CORE_MASK 3u
#endif
static _Atomic unsigned idle_ready;
typedef struct {
    myy_idle_clock clock;
    unsigned qual,fast_streak; /* 0 untested, 1 qualified, 2 sticky fallback */
    uint64_t wfi_wall,wfi_cpu,busy_wall,prev_wfi,prev_cpu,prev_busy;
    uint32_t sample_at;bool sample_init;
    _Atomic unsigned timer,ipi,spurious,calls,fallback,fast_fail,clock_fail,qualified,max_wall;
    _Atomic uint32_t packed_sample;
    myy_timer_diag diag;
    _Atomic unsigned diag_ready;
    bool diag_reported,diag_rearm_reported; /* only core0 reporter writes */
#if MYY_RESIDENT_TICKLESS
    unsigned tick_state,tick_empty_streak;bool tick_masked_ok;
    _Atomic unsigned tick_armed,tick_published,tick_arms,tick_timer,tick_ipi,tick_other,tick_fallback,tick_masked_published;
#endif
} myy_idle_hart;
static myy_idle_hart idle_hart[2];
uint32_t myy_s31_wall_cycles(void){
    unsigned h=hart();uint32_t cpu=CSR_READ(mcycle);
    if(!MYY_RESIDENT_WFI||!atomic_load_explicit(&idle_ready,memory_order_acquire))return cpu;
    myy_idle_hart *d=&idle_hart[h];uint64_t ticks=0;
    bool ok=!d->clock.failed&&snapshot(h,&ticks);
    cpu=CSR_READ(mcycle);
    uint32_t wall=myy_idle_clock_step(&d->clock,ok,ticks,cpu);
    if(d->clock.failed){d->qual=2;atomic_store_explicit(&d->clock_fail,1,memory_order_relaxed);atomic_store_explicit(&d->qualified,2,memory_order_relaxed);}
    return wall;
}
static inline void idle_line(unsigned irq,unsigned on){
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(irq)=(uint8_t)on;
    BARRIER();
}
#ifndef MYY_NATIVE_PREEMPT_PROBE
#define MYY_NATIVE_PREEMPT_PROBE 0
#endif
#if MYY_NATIVE_PREEMPT_PROBE
/* Shared physical doorbell, durable thread sequence in nt_sched. A hint can
 * coalesce with render; these counters are not one-to-one messages. */
static void np_irq_notify(unsigned h);
static _Atomic unsigned np_ipi_active[2],np_ipi_pending[2],np_ipi_tx[2],np_ipi_rx[2];
#endif
static IRAM bool idle_dispatch(unsigned h,uint32_t cause){
    if(!(cause&0x80000000u)||!atomic_load_explicit(&idle_ready,memory_order_acquire))return false;
    myy_idle_hart *d=&idle_hart[h];unsigned irq=cause&0xfffu;
    if(irq==TIMER_IRQ){
        bool pending=(REG_READ(SYSTIMER_INT_ST_REG)&mask(h))!=0;
#if MYY_RESIDENT_TICKLESS
        /* One-shot IRQ cannot retrigger until foreground explicitly rearms. */
        if(atomic_load_explicit(&d->tick_armed,memory_order_relaxed))idle_line(TIMER_IRQ,0);
#endif
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        atomic_fetch_add_explicit(pending?&d->timer:&d->spurious,1,memory_order_relaxed);return true;
    }
    if(irq==IPI_IRQ){
        bool pending=(REG_READ(ipi_reg(h))&1u)!=0;ipi_clear(h);
#if MYY_NATIVE_PREEMPT_PROBE
        if(pending&&atomic_exchange_explicit(&np_ipi_pending[h],0,memory_order_acq_rel)){atomic_fetch_add_explicit(&np_ipi_rx[h],1,memory_order_relaxed);np_irq_notify(h);}
#endif
        atomic_fetch_add_explicit(pending?&d->ipi:&d->spurious,1,memory_order_relaxed);return true;
    }
    return false;
}
/* Local, delivered resident timer/doorbell IRQs only. No PIE in ISR. */
unsigned myy_pie_irq_count(void){unsigned h=hart();if(h!=1)return 0;myy_idle_hart *d=&idle_hart[h];return atomic_load_explicit(&d->timer,memory_order_relaxed)+atomic_load_explicit(&d->ipi,memory_order_relaxed);}
void myy_s31_idle_kick_render(void){
    if((MYY_RESIDENT_WFI?MYY_WFI_CORE_MASK:0u)&2u)
        if(hart()==0&&atomic_load_explicit(&idle_ready,memory_order_acquire))ipi_send(1);
}
static void idle_busy(myy_idle_hart *d,uint32_t us){
    uint32_t a=myy_s31_wall_cycles();esp_rom_delay_us(us);
    d->busy_wall+=(uint32_t)(myy_s31_wall_cycles()-a);
}
/* Runs only once per hart, awake with the old caller's MIE saved. */
static bool idle_wait_bit(uint32_t reg,uint32_t bits){
    uint32_t a=CSR_READ(mcycle);
    for(unsigned n=0;n<2000000u;n++){
        if(REG_READ(reg)&bits)return true;
        if((uint32_t)(CSR_READ(mcycle)-a)>=MYY_IDLE_QUAL_CYCLES)break;
    }
    return false;
}
static unsigned idle_wait_count(_Atomic unsigned *v,unsigned before,unsigned want){
    uint32_t a=CSR_READ(mcycle);
    for(unsigned n=0;n<2000000u;n++){
        unsigned delta=atomic_load_explicit(v,memory_order_relaxed)-before;
        if(delta>=want)return delta;
        if((uint32_t)(CSR_READ(mcycle)-a)>=MYY_IDLE_QUAL_CYCLES)break;
    }
    return atomic_load_explicit(v,memory_order_relaxed)-before;
}
static bool idle_qualify(unsigned h,myy_idle_hart *d){
    myy_timer_diag *q=&d->diag;
    IRQ_OFF();
    uint32_t wa=myy_s31_wall_cycles();
    q->route=configure_local_route(h,false);
    /* IPI self-doorbell test independent of timer path. A pending genuine
     * render notification may coalesce; mailbox is durable. No boot counts. */
    if(q->route){
        unsigned ipi_before=atomic_load_explicit(&d->ipi,memory_order_relaxed);
        idle_line(IPI_IRQ,1);ipi_send(h);
        IRQ_ON();q->ipi_count=idle_wait_count(&d->ipi,ipi_before,1);IRQ_OFF();
        idle_line(IPI_IRQ,0);
        /* RAW -> STATUS -> local pending, with CPU interrupt delivery masked. */
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        idle_line(TIMER_IRQ,1);
        q->raw=idle_wait_bit(SYSTIMER_INT_RAW_REG,mask(h));
        q->status=idle_wait_bit(SYSTIMER_INT_ST_REG,mask(h));
        q->pending=idle_wait_bit(CLIC_INT_CTRL_REG(TIMER_IRQ),CLIC_INT_IP);
    }
    idle_hw_capture(h,q);
    /* Do not clear the verified pending alarm before enabling MIE. Require
     * at least three actual acknowledged interrupts, not one stale pending. */
    if(q->route&&q->raw&&q->status&&q->pending){
        unsigned before=atomic_load_explicit(&d->timer,memory_order_relaxed);
        uint32_t start=CSR_READ(mcycle);
        IRQ_ON();q->mie_on=CSR_READ(mstatus);q->isr_count=idle_wait_count(&d->timer,before,MYY_REARM_MIN_ISR);IRQ_OFF();
        q->isr_span_cycles=(uint32_t)(CSR_READ(mcycle)-start);
    }
    d->busy_wall+=(uint32_t)(myy_s31_wall_cycles()-wa);
    q->clock_failed=d->clock.failed;
    bool ok=myy_rearm_pass(q);
    d->qual=ok?1u:2u;
    atomic_store_explicit(&d->qualified,d->qual,memory_order_relaxed);
    atomic_store_explicit(&d->diag_ready,1,memory_order_release);
    return ok;
}
#include "tickless_runtime.inc"
void myy_s31_idle_wait_limit(uint32_t us,bool allow_wfi,bool early,uint32_t cap){
    unsigned h=hart();myy_idle_hart *d=&idle_hart[h];
    (void)cap; /* only one-shot early wait uses this extra bound */
    if(!us)return;
    if(!MYY_RESIDENT_WFI||!(MYY_WFI_CORE_MASK&mask(h))||!allow_wfi||d->qual==2||!atomic_load_explicit(&idle_ready,memory_order_acquire)){
        if(allow_wfi)atomic_fetch_add_explicit(&d->fallback,1,memory_order_relaxed);
        idle_busy(d,us);return;
    }
    uint32_t start=myy_s31_wall_cycles();
    if(d->qual==2){idle_busy(d,us);return;}
    /* The timer/doorbell CLIC lines are exclusively ours, disabled outside
     * this function. Do not change audio EOF routing or its saved MIE state. */
    uint32_t saved=CSR_READ(mstatus);IRQ_OFF();
    if(!d->qual)idle_qualify(h,d);
#if MYY_RESIDENT_TICKLESS
    if(d->qual==1&&(MYY_TICKLESS_CORE_MASK&mask(h))&&tickless_wait(h,d,us,early,cap)){if(saved&8u)IRQ_ON();return;}
#endif
    if(d->qual==1){
        /* Discard old pending after qualification; later periodic alarms
         * guarantee progress even if an IPI arrives just before WFI. */
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        idle_line(TIMER_IRQ,1);if(h==1u&&d->diag.ipi_count)idle_line(IPI_IRQ,1);
        IRQ_ON();
    }
    /* MIE on: an IRQ just before WFI can consume the notification, but the
     * periodic independent timer bounds the wait. Mailbox state is durable;
     * the consumer rechecks it after every wake. No interrupt-mask deadlock. */
    for(unsigned n=0;d->qual==1&&n<64u;n++){
        uint32_t a=myy_s31_wall_cycles();if(d->qual!=1)break;
        if(!early&&myy_idle_elapsed(start,a,us))break;
        unsigned t=atomic_load_explicit(&d->timer,memory_order_relaxed),i=atomic_load_explicit(&d->ipi,memory_order_relaxed);
        uint32_t mc=CSR_READ(mcycle);
        __asm__ volatile("wfi":::"memory");
        uint32_t raw=CSR_READ(mcycle)-mc;
        uint32_t dt=myy_s31_wall_cycles()-a;
        d->wfi_wall+=dt;d->wfi_cpu+=raw;
        atomic_fetch_add_explicit(&d->calls,1,memory_order_relaxed);
        unsigned old=atomic_load_explicit(&d->max_wall,memory_order_relaxed);
        if(dt>old)atomic_store_explicit(&d->max_wall,dt,memory_order_relaxed);
        bool irq=atomic_load_explicit(&d->timer,memory_order_relaxed)!=t||atomic_load_explicit(&d->ipi,memory_order_relaxed)!=i;
        if(myy_idle_fast_failure(&d->fast_streak,dt,irq)){
            d->qual=2;atomic_store_explicit(&d->fast_fail,1,memory_order_relaxed);atomic_store_explicit(&d->qualified,2,memory_order_relaxed);break;
        }
        if(early)break;
    }
    if(!early&&d->qual==1&&!myy_idle_elapsed(start,myy_s31_wall_cycles(),us)){
        d->qual=2;atomic_store_explicit(&d->fast_fail,1,memory_order_relaxed);atomic_store_explicit(&d->qualified,2,memory_order_relaxed);
    }
    IRQ_OFF();idle_line(TIMER_IRQ,0);if(h==1u)idle_line(IPI_IRQ,0);
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
    /* Leave an arriving render IPI pending; it will be acknowledged at the
     * next wait. Do not clear another hart's event on exit. */
    if(saved&8u)IRQ_ON();
    if(d->qual!=1){atomic_fetch_add_explicit(&d->fallback,1,memory_order_relaxed);idle_busy(d,us);}
}
void myy_s31_idle_wait(uint32_t us,bool allow_wfi,bool early){
#if MYY_NATIVE_PREEMPT_PROBE
    if(hart()==0&&allow_wfi&&atomic_load_explicit(&np_ipi_active[0],memory_order_acquire)&&idle_hart[0].diag.ipi_count){myy_s31_idle_wait_limit(us,true,true,us);return;}
#endif
    myy_s31_idle_wait_limit(us,allow_wfi,early,0);
}
void myy_s31_idle_sample(uint32_t now){
    myy_idle_hart *d=&idle_hart[hart()];
    if(!d->sample_init){d->sample_at=now;d->sample_init=true;d->prev_wfi=d->wfi_wall;d->prev_cpu=d->wfi_cpu;d->prev_busy=d->busy_wall;return;}
    uint32_t span=now-d->sample_at;if(span<320000000u)return;
    uint64_t w=d->wfi_wall-d->prev_wfi,c=d->wfi_cpu-d->prev_cpu,b=d->busy_wall-d->prev_busy;
    d->sample_at=now;d->prev_wfi=d->wfi_wall;d->prev_cpu=d->wfi_cpu;d->prev_busy=d->busy_wall;
    bool ok=w+b<=span&&c<=span;
    uint32_t packed=myy_idle_pack(myy_profile_permille(w,span),myy_profile_permille(c,span),myy_profile_permille(b,span),ok);
    atomic_store_explicit(&d->packed_sample,packed,memory_order_release);
}
void myy_s31_idle_report_step(unsigned step){
    if(step>=8u)return;
    unsigned h=step/4u,part=step%4u;
    {
        myy_idle_hart *d=&idle_hart[h];
        if(part<2u&&!d->diag_reported&&atomic_load_explicit(&d->diag_ready,memory_order_acquire)){
            const myy_timer_diag *q=&d->diag;
            if(part==0u&&!d->diag_rearm_reported){esp_rom_printf("MYYK TIMER REARM CORE=%u ROUTE=%u RAW=%u STATUS=%u CLIC_PENDING=%u ISR_COUNT=%u ISR_SPAN_US=%u IPI_ISR=%u RESULT=%s FAIL_STAGE=%u\n",
                h,q->route,q->raw,q->status,q->pending,q->isr_count,q->isr_span_cycles/MYY_IDLE_CPU_PER_US,q->ipi_count,myy_rearm_pass(q)?"PASS":"FAIL",myy_rearm_stage(q));d->diag_rearm_reported=true;}
            if(part==1u&&d->diag_rearm_reported)esp_rom_printf("MYYK TIMER REGS CORE=%u CONF=%08x TARGET_CONF=%08x INT_ENABLE=%08x RAW_REG=%08x STATUS_REG=%08x CLIC=%08x MAP=%u MSTATUS=%08x MIE_ON=%08x MINTTHRESH=%08x MINTSTATUS=%08x MTVEC=%08x MTVT=%08x\n",
                h,q->conf,q->target_conf,q->ena,q->raw_reg,q->status_reg,q->clic,q->map,q->mstatus,q->mie_on,q->mintthresh,q->mintstatus,q->mtvec,q->mtvt);
            if(part==1u&&d->diag_rearm_reported)d->diag_reported=true;
        }
#define IS(f) atomic_load_explicit(&d->f,memory_order_relaxed)
        uint32_t sample=atomic_load_explicit(&d->packed_sample,memory_order_acquire);
        if(part==2u)esp_rom_printf("MYYK IDLE CORE=%u QUAL=%u WFI_PATH_PM=%u WFI_MCYCLE_PM=%u BUSY_DELAY_PM=%u VALID=%u CALLS=%u TIMER=%u IPI=%u SPURIOUS=%u MAX_PATH_US=%u FALLBACK=%u FAST_FAIL=%u CLOCK_FAIL=%u SCOPE=WFI_BRACKET_INCLUDES_IRQ_NOT_POWER_RESIDENCY\n",
            h,IS(qualified),myy_idle_unpack(sample,0),myy_idle_unpack(sample,1),myy_idle_unpack(sample,2),myy_idle_sample_valid(sample),IS(calls),IS(timer),IS(ipi),IS(spurious),IS(max_wall)/MYY_IDLE_CPU_PER_US,IS(fallback),IS(fast_fail),IS(clock_fail));
#if MYY_RESIDENT_TICKLESS
        if(part==3u)esp_rom_printf("MYYK TICKLESS CORE=%u STATE=%u MASKED_OK=%u ARMS=%u TIMER_WAKE=%u IPI_WAKE=%u OTHER_WAKE=%u FALLBACK=%u RENDER_CAP_US=%u SCOPE=ONE_SHOT_MASKED_MIE\n",h,IS(tick_published),IS(tick_masked_published),IS(tick_arms),IS(tick_timer),IS(tick_ipi),IS(tick_other),IS(tick_fallback),MYY_TICKLESS_RENDER_US);
#endif
#undef IS
    }
}
void myy_s31_idle_report(void){for(unsigned step=0;step<8u;step++)myy_s31_idle_report_step(step);}
static IRAM void local_stop(unsigned h){
    /* Do not read-modify-write shared SYSTIMER registers on two harts.
       Disable the local CLIC line only; core0 stops both comparators later. */
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(TIMER_IRQ)=0;
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(IPI_IRQ)=0;
    ipi_clear(h);
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
}
#ifndef MYY_RESIDENT_PREEMPT_PROBE
#define MYY_RESIDENT_PREEMPT_PROBE 0
#endif
#include "resident_preempt.inc"
#include "native_preempt_runtime.inc"
static IRAM void fatal(unsigned h,nk_frame*f){
    core_state*c=&cores[h];
    c->cause=f->pad[0];c->pc=f->pc;c->mtval=CSR_READ(mtval);
    local_stop(h);IRQ_OFF();
    atomic_store_explicit(&c->stage,FAILED,memory_order_release);
    atomic_store_explicit(&c->done,2,memory_order_release);
    if(h==0)esp_rom_printf("MYYK CORE0 FATAL cause=%08x pc=%08x val=%08x\n",c->cause,c->pc,c->mtval);
    for(;;)__asm__ volatile("wfi");
}
/* Core0 only: report Core1 trap information without using UART in its ISR. */
void myy_s31_scheduler_fault_report(void){
    core_state *c=&cores[1];unsigned stage=atomic_load_explicit(&c->stage,memory_order_acquire);
    if(stage==FAILED)esp_rom_printf("MYYK CORE1 FATAL cause=%08x pc=%08x val=%08x\n",c->cause,c->pc,c->mtval);
    else esp_rom_printf("MYYK CORE1 DIAG STAGE=%u NO_PUBLISHED_FATAL=1\n",stage);
#if MYY_NATIVE_PREEMPT_PROBE && MYY_RESIDENT_PREEMPT_PROBE && MYY_RESIDENT_TICKLESS
    np_audio_diag();
#endif
}
__attribute__((noreturn,used)) void myy_s31_worker_ipc(void){
    unsigned h=hart();core_state*c=&cores[h];
    for(;;){
        c->loops[0]++;
        /* One outstanding interrupt per direction. Receiver clears the level
           before publishing acknowledgement; no lost/coalesced doorbells. */
        if(ipi_tx[h]<IPI_COUNT &&
           atomic_load_explicit(&ipi_rx[h^1],memory_order_acquire)==ipi_tx[h]){
            ipi_tx[h]++;
            ipi_send(h^1);
        }
        if(c->sent<MSG_COUNT){
            uint32_t n=c->sent+1;
            nk_msg m={h+1,n^0x5a5aa5a5u,7,n};
            if(nk_mail_push(&mail[h],m))c->sent=n;
        }
        nk_msg m;
        if(nk_mail_pop(&mail[h^1],&m)){
            uint32_t n=c->received+1;
            if(m.kind!=(h^1)+1||m.sequence!=n||m.generation!=7||m.resource!=(n^0x5a5aa5a5u))c->errors++;
            c->received=n;
        }
    }
}
extern void myy_s31_reg_worker(void),myy_s31_fp_high_worker(void);
static void unexpected_return(void){IRQ_OFF();for(;;){}}
static nk_frame*make_frame(unsigned h,unsigned id,void(*fn)(void),const nk_frame*initial){
    uintptr_t top=(uintptr_t)&stacks[h][id][NK_STACK];
    myy_s31_frame *full=(myy_s31_frame*)(top-sizeof(*full));*full=(myy_s31_frame){0};
    nk_frame*f=&full->integer;
    f->x[1]=(uint32_t)(uintptr_t)unexpected_return;f->x[2]=(uint32_t)top;
    f->x[3]=initial->x[3];f->x[4]=initial->x[4];f->pc=(uint32_t)(uintptr_t)fn;
    f->status=initial->status|MYY_S31_FS_MASK;f->pad[0]=initial->pad[0];
    if(id==1u){f->x[10]=(uint32_t)(uintptr_t)&cores[h].loops[1];f->x[11]=(uint32_t)(uintptr_t)&cores[h].reg_error;}
    return f;
}
IRAM nk_frame*myy_s31_dispatch(nk_frame*f){
    unsigned h=hart();core_state*c=&cores[h];
    uint32_t cause=f->pad[0];
    if(h==0&&(cause&0x80000000u)&&(cause&0xfffu)==MYY_AUDIO_IRQ){
        extern void myy_s31_audio_irq(void);myy_s31_audio_irq();return f;
    }
#if MYY_RESIDENT_PREEMPT_PROBE && MYY_RESIDENT_TICKLESS
    nk_frame *rp_next=rp_dispatch(h,f);if(rp_next)return rp_next;
#endif
#if MYY_NATIVE_PREEMPT_PROBE && MYY_RESIDENT_PREEMPT_PROBE && MYY_RESIDENT_TICKLESS
    nk_frame *np_next=np_dispatch(h,f);if(np_next)return np_next;
#endif
    if(idle_dispatch(h,cause))return f;
    if((cause&0x80000000u)&&(cause&0xfffu)==IPI_IRQ){
        if(!(REG_READ(ipi_reg(h))&1u))fatal(h,f);
        ipi_clear(h);
        atomic_fetch_add_explicit(&ipi_rx[h],1,memory_order_release);
        return f; /* doorbell only; do not alter the timer scheduler budget */
    }
    if(!(cause&0x80000000u)||(cause&0xfffu)!=TIMER_IRQ||
       !(REG_READ(SYSTIMER_INT_ST_REG)&mask(h)))fatal(h,f);
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();c->irq++;
    if(!c->launched){
        c->cause=cause;c->pc=f->pc;c->idle=f;nk_init(&c->sched,0);
        if(nk_add(&c->sched,NK_AUDIO,5,2,5,make_frame(h,0,myy_s31_fp_high_worker,f))!=0||
           nk_add(&c->sched,NK_GRAPHICS,10,3,10,make_frame(h,1,myy_s31_reg_worker,f))!=1)fatal(h,f);
        c->launched=true;if(!snapshot(h,&c->epoch))fatal(h,f);
        atomic_store_explicit(&c->stage,RUNNING,memory_order_release);
    }else if(c->sched.current>=0)c->sched.t[c->sched.current].frame=f;
    else c->idle=f;
    uint64_t now;if(!snapshot(h,&now))fatal(h,f);
    uint64_t ms=((now-c->epoch)&MASK52)/TICKS_PER_MS;
    int old=c->sched.current;
    int next=nk_dispatch(&c->sched,ms,NK_TICK);
    if(old==1&&next==0)c->low_high++;
    if(ms>=END_MS){
        local_stop(h);
        unsigned pass=c->loops[0]&&c->loops[1]&&c->sent==MSG_COUNT&&c->received==MSG_COUNT&&
            !c->errors&&ipi_tx[h]==IPI_COUNT&&atomic_load_explicit(&ipi_rx[h],memory_order_acquire)==IPI_COUNT&&
            atomic_load_explicit(&ipi_rx[h^1],memory_order_acquire)==IPI_COUNT&&c->sched.t[0].throttles&&c->sched.t[1].throttles&&c->sched.switches>10&&c->irq>100&&!c->reg_error&&c->low_high;
        atomic_store_explicit(&c->stage,FINISHED,memory_order_release);
        atomic_store_explicit(&c->done,pass?1:2,memory_order_release);
        return c->idle;
    }
    return next<0?c->idle:c->sched.t[next].frame;
}
static bool wait_bit(uint32_t reg,uint32_t bit){
    uint32_t start=CSR_READ(mcycle);
    for(unsigned i=0;i<2000000u;i++){
        if(REG_READ(reg)&bit)return true;
        if((uint32_t)(CSR_READ(mcycle)-start)>6000000u)break;
    }return false;
}
static void configure_timer_clock(void){
    REG_CLR_BIT(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG,HP_SYS_CLKRST_REG_SYSTIMER_CLK_SRC_SEL);
    REG_SET_BIT(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG,HP_SYS_CLKRST_REG_SYSTIMER_APB_CLK_EN|HP_SYS_CLKRST_REG_SYSTIMER_CLK_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG,HP_SYS_CLKRST_REG_SYSTIMER_RST_EN);
    REG_CLR_BIT(SYSTIMER_CONF_REG,SYSTIMER_TIMER_UNIT0_CORE0_STALL_EN|SYSTIMER_TIMER_UNIT0_CORE1_STALL_EN|
       SYSTIMER_TIMER_UNIT1_CORE0_STALL_EN|SYSTIMER_TIMER_UNIT1_CORE1_STALL_EN|
       SYSTIMER_TARGET0_WORK_EN|SYSTIMER_TARGET1_WORK_EN);
    REG_CLR_BIT(SYSTIMER_INT_ENA_REG,3u);
    REG_SET_BIT(SYSTIMER_CONF_REG,SYSTIMER_CLK_EN|SYSTIMER_TIMER_UNIT0_WORK_EN|SYSTIMER_TIMER_UNIT1_WORK_EN);
}
static void configure_timers(void){
    configure_timer_clock();
    REG_WRITE(SYSTIMER_TARGET0_CONF_REG,SYSTIMER_TARGET0_PERIOD_MODE|TICKS_PER_MS);
    REG_WRITE(SYSTIMER_TARGET1_CONF_REG,SYSTIMER_TARGET1_TIMER_UNIT_SEL|SYSTIMER_TARGET1_PERIOD_MODE|TICKS_PER_MS);
    REG_WRITE(SYSTIMER_COMP0_LOAD_REG,SYSTIMER_TIMER_COMP0_LOAD);
    REG_WRITE(SYSTIMER_COMP1_LOAD_REG,SYSTIMER_TIMER_COMP1_LOAD);
    REG_WRITE(SYSTIMER_INT_CLR_REG,3u);
    REG_SET_BIT(SYSTIMER_INT_ENA_REG,3u);
    REG_SET_BIT(SYSTIMER_CONF_REG,SYSTIMER_TARGET0_WORK_EN|SYSTIMER_TARGET1_WORK_EN);
    BARRIER();
}
/* Core0 only, before idle_ready is published: both local timer lines are
 * disabled, no other hart accesses the SYSTIMER snapshots yet. Never reset
 * UNIT0/1 or alter the independent audio/UI timebase. */
static void configure_resident_timers(void){
    configure_timer_clock();
    for(unsigned h=0;h<2;h++){
        if(!(MYY_WFI_CORE_MASK&mask(h)))continue;
        uint32_t work=h?SYSTIMER_TARGET1_WORK_EN:SYSTIMER_TARGET0_WORK_EN;
        uint32_t reg=h?SYSTIMER_TARGET1_CONF_REG:SYSTIMER_TARGET0_CONF_REG;
        uint32_t mode=h?SYSTIMER_TARGET1_PERIOD_MODE:SYSTIMER_TARGET0_PERIOD_MODE;
        uint32_t unit=h?SYSTIMER_TARGET1_TIMER_UNIT_SEL:0u;
        uint32_t load=h?SYSTIMER_COMP1_LOAD_REG:SYSTIMER_COMP0_LOAD_REG;
        uint32_t load_bit=h?SYSTIMER_TIMER_COMP1_LOAD:SYSTIMER_TIMER_COMP0_LOAD;
        uint64_t a=0,b=0;unsigned raw=0,st=0,cleared=0;
        REG_CLR_BIT(SYSTIMER_CONF_REG,work);REG_CLR_BIT(SYSTIMER_INT_ENA_REG,mask(h));
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        bool read0=snapshot(h,&a);
        if(read0){
            /* Absolute target proves the comparator can generate a new alarm
             * without relying on the retired periodic phase. */
            uint64_t target=(a+2u*TICKS_PER_MS)&MASK52;
            REG_WRITE(reg,unit);
            REG_WRITE(h?SYSTIMER_TARGET1_HI_REG:SYSTIMER_TARGET0_HI_REG,(uint32_t)(target>>32));
            REG_WRITE(h?SYSTIMER_TARGET1_LO_REG:SYSTIMER_TARGET0_LO_REG,(uint32_t)target);
            REG_WRITE(load,load_bit);BARRIER();
            REG_SET_BIT(SYSTIMER_INT_ENA_REG,mask(h));REG_SET_BIT(SYSTIMER_CONF_REG,work);BARRIER();
            raw=idle_wait_bit(SYSTIMER_INT_RAW_REG,mask(h));
            st=idle_wait_bit(SYSTIMER_INT_ST_REG,mask(h));
        }
        REG_CLR_BIT(SYSTIMER_CONF_REG,work);REG_CLR_BIT(SYSTIMER_INT_ENA_REG,mask(h));
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        cleared=(REG_READ(SYSTIMER_INT_RAW_REG)&mask(h))==0;
        bool read1=snapshot(h,&b);
        esp_rom_printf("MYYK TIMER ONE_SHOT CORE=%u COUNTER_ADVANCE=%u RAW=%u STATUS=%u CLEARED=%u RESULT=%s SCOPE=PERIPHERAL_ONLY\n",
            h,(unsigned)(read0&&read1&&((b-a)&MASK52)>0),raw,st,cleared,
            read0&&read1&&((b-a)&MASK52)>0&&raw&&st&&cleared?"PASS":"FAIL");
        /* Period reload: explicitly drive mode 0 -> 1, following the S31
         * HAL reload sequence. Program period while disabled, load, toggle,
         * load again, clear stale status then enable source and comparator. */
        REG_WRITE(reg,unit|TICKS_PER_MS);REG_WRITE(load,load_bit);BARRIER();
        REG_WRITE(reg,unit|mode|TICKS_PER_MS);REG_WRITE(load,load_bit);BARRIER();
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        REG_SET_BIT(SYSTIMER_INT_ENA_REG,mask(h));REG_SET_BIT(SYSTIMER_CONF_REG,work);BARRIER();
        raw=idle_wait_bit(SYSTIMER_INT_RAW_REG,mask(h));
        st=idle_wait_bit(SYSTIMER_INT_ST_REG,mask(h));
        esp_rom_printf("MYYK TIMER PERIOD CORE=%u TARGET_WORK=%u INT_ENABLE=%u RAW=%u STATUS=%u TARGET_CONF=%08x RESULT=%s\n",
            h,(unsigned)!!(REG_READ(SYSTIMER_CONF_REG)&work),(unsigned)!!(REG_READ(SYSTIMER_INT_ENA_REG)&mask(h)),raw,st,REG_READ(reg),raw&&st?"PASS":"FAIL");
    }
}
static bool local_preflight(unsigned h){
    core_state*c=&cores[h];
    atomic_store_explicit(&c->stage,ENTERED,memory_order_release);
    if(!configure_local_route(h,true))return false;
    if(!wait_bit(SYSTIMER_INT_RAW_REG,mask(h)))return false;
    atomic_store_explicit(&c->stage,RAW_OK,memory_order_release);
    if(!wait_bit(SYSTIMER_INT_ST_REG,mask(h)))return false;
    atomic_store_explicit(&c->stage,ST_OK,memory_order_release);
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(TIMER_IRQ)=1;BARRIER();
    if(!wait_bit(CLIC_INT_CTRL_REG(TIMER_IRQ),CLIC_INT_IP))return false;
    atomic_store_explicit(&c->stage,PENDING_OK,memory_order_release);return true;
}
static bool wait_atomic(_Atomic uint32_t*p,uint32_t value,uint32_t cycles){
    uint32_t start=CSR_READ(mcycle);
    for(unsigned i=0;i<100000000u;i++){
        if(atomic_load_explicit(p,memory_order_acquire)>=value)return true;
        if((uint32_t)(CSR_READ(mcycle)-start)>cycles)break;
    }return false;
}
/* Per-operation stall watchdog plus a hard total bound. 8 s < mcycle
 * wrap at 320 MHz. Backoff only during this boot probe, not runtime audio. */
typedef struct {ns_probe_watch w;const ns_probe_diag *diag;} service_deadline;
static bool service_expired(void *ctx){
    service_deadline *d=ctx;unsigned delay;bool feed;
    bool expired=ns_watch_poll(&d->w,CSR_READ(mcycle),d->diag->iteration,d->diag->step,&delay,&feed);
    if(feed)myy_rwdt_feed(); /* Core0 only, only on forward progress. */
    if(delay)esp_rom_delay_us(delay);
    return expired;
}
static void service_run(unsigned h){service_deadline d;ns_watch_init(&d.w,CSR_READ(mcycle),h);d.diag=&service_probe.diag[h];(void)ns_probe_run(&service_probe,h,service_gates,runtime_arena,service_expired,&d);}
static void run_local(unsigned h){
    core_state*c=&cores[h];
    *(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(IPI_IRQ)=1;BARRIER();IRQ_ON();
    wait_atomic(&c->done,1,450000000u);
    IRQ_OFF();
    if(!atomic_load_explicit(&c->done,memory_order_acquire)){
        local_stop(h);atomic_store_explicit(&c->done,2,memory_order_release);
    }
}
static __attribute__((noreturn)) void halt(void){IRQ_OFF();for(;;)__asm__ volatile("wfi");}
static void report(unsigned h){
    core_state*c=&cores[h];
    unsigned done=atomic_load_explicit(&c->done,memory_order_acquire);
    unsigned stage=atomic_load_explicit(&c->stage,memory_order_acquire);
    esp_rom_printf("MYYK CORE%u stage=%u result=%u\n",h,stage,done);
    /* No read of non-atomic core1 fields until core1 has published done. */
    if(!done)return;
    esp_rom_printf("MYYK CORE%u PSRAM WORDS=%u ERR=%u\n",h,mem_words[h],mem_errors[h]);
    esp_rom_printf("MYYK CORE%u IRQ=%u SWITCH=%u\n",h,c->irq,c->sched.switches);
    esp_rom_printf("MYYK CORE%u TASKS=%u/%u\n",h,c->loops[0],c->loops[1]);
    esp_rom_printf("MYYK PREEMPT CORE=%u LOW_HIGH=%u REG_CHECK_LOOPS=%u REG_ERR=%u STACK_GUARD=%u RESULT=%s SCOPE=BOOT_INTEGER_FPU32\n",h,c->low_high,c->loops[1],c->reg_error,boot_guard_ok[h],done==1&&boot_guard_ok[h]?"PASS":"FAIL");
    esp_rom_printf("MYYK FPU CORE=%u FREGS=32 FCSR=1 CHECK_LOOPS=%u ERR_CODE=%u RESULT=%s SCOPE=BOOT_ONLY FRAME_BYTES=%u SIMD=UNQUALIFIED\n",h,c->loops[1],c->reg_error,done==1&&boot_guard_ok[h]?"PASS":"FAIL",MYY_S31_FRAME_BYTES);
    esp_rom_printf("MYYK CORE%u IPC TX=%u RX=%u ERR=%u\n",h,c->sent,c->received,c->errors);
    esp_rom_printf("MYYK CORE%u IPI TX=%u RX=%u\n",h,ipi_tx[h],atomic_load_explicit(&ipi_rx[h],memory_order_acquire));
    esp_rom_printf("MYYK CORE%u CAUSE=%08x PC=%08x VAL=%08x\n",h,c->cause,c->pc,c->mtval);
}
__attribute__((noreturn,used)) void start_cpu_other_cores(void){
    IRQ_OFF();
    if(hart()!=1)halt();
    /* Core0 published PSRAM content before releasing this hart. */
    if(!atomic_load_explicit(&memory_ready,memory_order_acquire)||!memory_check(1)||!memory_fill(1)){
        atomic_store_explicit(&cores[1].done,2,memory_order_release);halt();
    }
    if(!local_preflight(1)){
        local_stop(1);atomic_store_explicit(&cores[1].done,2,memory_order_release);halt();
    }
    if(!wait_atomic(&go,1,450000000u)){
        local_stop(1);atomic_store_explicit(&cores[1].done,2,memory_order_release);halt();
    }
    run_local(1);
    boot_stack_sample(1);
    atomic_store_explicit(&boot_retired,1,memory_order_release);
    if(atomic_load_explicit(&cores[1].done,memory_order_acquire)==1){
        if(MYY_SERVICE_PROBE){if(!wait_atomic(&service_go,1,900000000u))halt();service_run(1);if(atomic_load_explicit(&service_probe.done[1],memory_order_acquire)!=1)halt();}
        extern void myy_s31_ui_render_worker(void);enter_service_stack(1,myy_s31_ui_render_worker);
    }
    halt();
}
#ifndef MYY_WIRELESS_RESOURCE_PROBE
#define MYY_WIRELESS_RESOURCE_PROBE 1
#endif
#if MYY_WIRELESS_RESOURCE_PROBE
static ns_result wireless_take(void *arg,mya_owner owner,uint32_t n,uint32_t align,mya_handle *h,void **p){
    (void)arg;return myy_mem_shared_take(MYY_RAM_INTERNAL,owner,n,align,h,p);
}
static ns_result wireless_put(void *arg,mya_handle h){(void)arg;return myy_mem_shared_put(MYY_RAM_INTERNAL,h);}
static uint64_t wireless_smoke_clock(void *arg){return *(uint64_t *)arg;} /* controlled root smoke clock only */
static __attribute__((noinline)) bool wireless_resource_smoke(void){
    nt_sched sched;wa_ctx ctx;const nt_stack_allocator alloc={wireless_take,wireless_put};
    uint64_t clock=0;nt_init(&sched,wireless_smoke_clock,&clock);wa_init(&ctx,&sched,&alloc,0);
    unsigned err=wa_selftest(&ctx),ext=err?99:wa_extended_selftest(&ctx,&clock),osi=0;
#if defined(MYY_WIFI_OSI_SUBSET) && MYY_WIFI_OSI_SUBSET
    unsigned bytes=0;
    extern unsigned myy_wifi_osi_subset_smoke(wa_ctx *,unsigned *);
    osi=(err||ext)?99:myy_wifi_osi_subset_smoke(&ctx,&bytes);
    esp_rom_printf("MYYK WIFI OSI SUBSET RESULT=%s ERR=%u ABI=9 TABLE_BYTES=%u CALLBACKS=25 MAGIC_VALID=0 RF=OFF VENDOR_LINK=OFF\n",osi?"FAIL":"PASS",osi,bytes);
#else
    esp_rom_printf("MYYK WIFI OSI SUBSET RESULT=SKIP REASON=CONTRACT_OFF RF=OFF\n");
#endif
    esp_rom_printf("MYYK WIRELESS EXTENDED RESULT=%s ERR=%u EVENT=ROOT TIMER=VIRTUAL_CLOCK HEAP=ROOT RF=OFF\n",ext?"FAIL":"PASS",ext);
    mya_stats st={0};bool read=ns_lock_try(&service_gates[0]);
    if(read){st=mya_get_stats(&runtime_arena[0]);ns_lock_release(&service_gates[0]);}
    bool ok=!err&&!ext&&!osi&&read&&!st.live&&!st.used;
    esp_rom_printf("MYYK WIRELESS RESOURCE RESULT=%s ERR=%u SRAM_USED=%u LIVE=%u SCOPE=ROOT_SMOKE RF=OFF VENDOR_LINK=OFF\n",ok?"PASS":"FAIL",err?err:ext?100u+ext:osi?200u+osi:!read||st.live||st.used?300u:0u,st.used,st.live);
    return ok;
}
#endif
static void resident_core0_entry(void){
#if MYY_WIRELESS_RESOURCE_PROBE
    if(atomic_load_explicit(&service_qualified,memory_order_acquire)){
        if(!wireless_resource_smoke()){esp_rom_printf("MYYK WIRELESS RESOURCE FAILED; halt to preserve arena\n");halt();}
    }else esp_rom_printf("MYYK WIRELESS RESOURCE RESULT=SKIP REASON=SERVICE_GATE_OFF RF=OFF\n");
#endif
#if defined(MYY_SD_PROBE) && MYY_SD_PROBE
    extern void myy_s31_sd_probe(void);
    myy_s31_sd_probe(); /* Optional read-only boot diagnostic, failure is nonfatal. */
#else
    esp_rom_printf("MYYK SD PROBE RESULT=SKIP REASON=BUILD_OFF\n");
#endif
    extern bool myy_s31_ui_probe(void);
    if(!myy_s31_ui_probe())esp_rom_printf("MYYK UI PROBE FAIL\n");
    halt();
}
#ifdef ESP_PLATFORM
static unsigned boot_reset_raw[2];
void myy_boot_reset_report(void){
    esp_rom_printf("MYYK BOOT RESET_RAW CPU0=%u CPU1=%u SCOPE=ROM_REASON\n",boot_reset_raw[0],boot_reset_raw[1]);
}
#endif
__attribute__((noreturn,used)) void start_cpu0(void){
    IRQ_OFF();
    myy_rwdt_feed();
    esp_rom_printf("\nMYYK 0.15.12.53 S31 unified PLAYER wide PCM fused copy and bounded UI cadence RF off\n");
#ifdef ESP_PLATFORM
    /* Raw ROM reason is available before the RTOS constructors. */
    boot_reset_raw[0]=(unsigned)esp_rom_get_reset_reason(0);
    boot_reset_raw[1]=(unsigned)esp_rom_get_reset_reason(1);
    myy_boot_reset_report();
#endif
#if MYY_PERSIST_FLASH
    esp_rom_printf("MYYK PERSIST CONFIG=EXPERIMENTAL FLASH_PARTITION_REQUIRED=1 SD_WRITE=0\n");
#else
    esp_rom_printf("MYYK PERSIST CONFIG=OFF REASON=FLASH_UNQUALIFIED SD_WRITE=0\n");
#endif
#if MYY_WAV_PLAYER
    esp_rom_printf("MYYK SOURCE CONFIG NORMAL=%u ANALOG=%u HIGH=%u LEGACY_WAV=%u START_LEVEL=1 MAX_LEVEL=10 WIRE=UNVERIFIED\n",
        (unsigned)MYY_NORMAL_PLAYER,(unsigned)MYY_SOURCE_ANALOG,(unsigned)MYY_SOURCE_ANALOG_HIGH,(unsigned)MYY_WAV_ANALOG);
#if MYY_WAV_CONTINUOUS
    esp_rom_printf("MYYK CROSS FORMAT BUILD=%s SPEC=EXACT TRIM_BUILD=%s WIRE=UNVERIFIED\n",MYY_CROSS_FORMAT?"ON":"OFF",
#if MYY_MP3_GAPLESS_TRIM
        "ON"
#else
        "OFF"
#endif
    );
    esp_rom_printf("MYYK WAV CONTINUOUS BUILD=ON MODE=ORDER_LOOP_SHUFFLE PENDING_BOUNDARIES=1 REPEAT=ON RATE=32_44_48 CACHE_ONLY=1 WIRE=UNVERIFIED\n");
#else
    esp_rom_printf("MYYK WAV CONTINUOUS BUILD=OFF\n");
#endif
#if MYY_FLAC_CONTINUOUS
    esp_rom_printf("MYYK FLAC CONTINUOUS BUILD=ON MODE=ORDER_LOOP_SHUFFLE PENDING_BOUNDARIES=1 REPEAT=ON MAX_BLOCK=4096 CACHE_ONLY=1 FRAME_CRC=REQUIRED STAGE_BYTES=40960 TARGETED=ON WIRE=UNVERIFIED\n");
#else
    esp_rom_printf("MYYK FLAC CONTINUOUS BUILD=OFF\n");
#endif
#endif
#if MYY_MP3_PLAYER
#if MYY_MP3_CONTINUOUS
    esp_rom_printf("MYYK MP3 CONTINUOUS BUILD=ON MODE=ORDER_LOOP_SHUFFLE PENDING_BOUNDARIES=1 REPEAT=ON CACHE_ONLY=1 TRIM_BUILD=%s TRIM_SHORT_CACHE=16384 LONG_SCAN=CONTIGUOUS_OR_CACHED_FAT SCAN_HEADERS=32 WIRE=UNVERIFIED\n",
#if MYY_MP3_GAPLESS_TRIM
        "ON"
#else
        "OFF"
#endif
    );
#else
    esp_rom_printf("MYYK MP3 CONTINUOUS BUILD=OFF\n");
#endif
#if MYY_MP3_GAPLESS_TRIM
    esp_rom_printf("MYYK MP3 BUILD=ON BACKEND=MINIMP3 PCM_BITS=24 GAPLESS=ON\n");
#else
    esp_rom_printf("MYYK MP3 BUILD=ON BACKEND=MINIMP3 PCM_BITS=24 GAPLESS=OFF\n");
#endif
#else
    esp_rom_printf("MYYK MP3 BUILD=OFF BACKEND=NOT_ENABLED\n");
#endif
#if defined(MYY_PIE_PROBE) && MYY_PIE_PROBE
    esp_rom_printf("MYYK PIE CONFIG ENABLE=1 CORE=1 FRAME_BYTES=224 MODE=COOPERATIVE_AFTER_THREAD_SUITE ISR_PIE=OFF\n");
#else
    esp_rom_printf("MYYK PIE CONFIG ENABLE=0 MODE=SCALAR\n");
#endif
    esp_rom_printf("MYYK RESIDENT PREEMPT CONFIG ENABLE=%u QUANTUM_US=1000 SLICES=8 SCOPE=POST_SUITE THREAD_IPI=OFF\n",(unsigned)MYY_RESIDENT_PREEMPT_PROBE);
    esp_rom_printf("MYYK NATIVE PREEMPT CONFIG ENABLE=%u QUANTUM_US=1000 SCOPE=POST_SUITE_AND_CORE1_AUDIO ROOT_BETWEEN_SLICES=1 PARK=TIMER_BOUNDARY\n",(unsigned)MYY_NATIVE_PREEMPT_PROBE);
    esp_rom_printf("MYYK RWDT CFG=%08x HOLD=%08x SWD=%08x\n",
        REG_READ(RTC_WDT_CONFIG0_REG),REG_READ(RTC_WDT_CONFIG1_REG),REG_READ(RTC_WDT_SWD_CONFIG_REG));
#ifdef ESP_PLATFORM
    if(!esp_psram_is_initialized()||esp_psram_get_size()<2u*POOL_BYTES){
        esp_rom_printf("MYYK PSRAM INIT FAIL\n");halt();
    }
    extern char _ext_ram_bss_start[],_ext_ram_bss_end[];
    if((uintptr_t)&psram[0][0]<(uintptr_t)_ext_ram_bss_start ||
       (uintptr_t)&psram[0][0]+sizeof(psram)>(uintptr_t)_ext_ram_bss_end){
        esp_rom_printf("MYYK PSRAM LINK RANGE FAIL\n");halt();
    }
    esp_rom_printf("MYYK PSRAM CHIP BYTES=%u\n",(unsigned)esp_psram_get_size());
    /* Native startup bypasses IDF heap init; MEMMAP is not a malloc heap.
     * Linker extent includes padding, probes and runtime external BSS. */
    unsigned ext_bytes=(unsigned)((uintptr_t)_ext_ram_bss_end-(uintptr_t)_ext_ram_bss_start);
    esp_rom_printf("MYYK MEM PHYS SRAM_NOMINAL=524288 PSRAM_CHIP=%u EXT_BSS=%u EXT_START=%08x EXT_END=%08x HEAP=UNINITIALIZED FREE=UNKNOWN LARGEST=UNKNOWN NATIVE_ARENA=BOOT_PENDING\n",
        (unsigned)esp_psram_get_size(),ext_bytes,(unsigned)(uintptr_t)_ext_ram_bss_start,(unsigned)(uintptr_t)_ext_ram_bss_end);
    extern char _bss_start[] __attribute__((weak)),_bss_end[] __attribute__((weak));
    extern char _data_start[] __attribute__((weak)),_data_end[] __attribute__((weak));
    uintptr_t bs=(uintptr_t)_bss_start,be=(uintptr_t)_bss_end,ds=(uintptr_t)_data_start,de=(uintptr_t)_data_end;
    esp_rom_printf("MYYK MEM LINK BSS_START=%08x BSS_END=%08x BSS_BYTES=%u DATA_START=%08x DATA_END=%08x DATA_BYTES=%u BSS_VALID=%u DATA_VALID=%u\n",
        (unsigned)bs,(unsigned)be,(unsigned)(bs&&be>=bs?be-bs:0),(unsigned)ds,(unsigned)de,(unsigned)(ds&&de>=ds?de-ds:0),(unsigned)(bs&&be>=bs),(unsigned)(ds&&de>=ds));
    esp_rom_printf("MYYK MEM BOOT PSRAM_TEST_POOLS=%u IRQ_STACK_RESERVED=%u TEST_TASK_STACK_RESERVED=%u STACK_HIGHWATER=UNMEASURED\n",
        (unsigned)sizeof(psram),(unsigned)sizeof(myy_irq_stack),(unsigned)sizeof(stacks));
#endif
    esp_rom_printf("MYYK PSRAM POOLS=%08x/%08x\n",(unsigned)(uintptr_t)psram[0],(unsigned)(uintptr_t)psram[1]);
    extern bool myy_s31_dma2d_cold_probe(void);
    if(!myy_s31_dma2d_cold_probe()){esp_rom_printf("MYYK DMA2D COLD FAIL\n");halt();}
    myy_rwdt_feed();
    if(!myy_s31_gdma_probe()){esp_rom_printf("MYYK GDMA PROBE FAIL\n");halt();}
    myy_rwdt_feed();
    extern bool myy_s31_ppa_probe(void);
    if(!myy_s31_ppa_probe()){esp_rom_printf("MYYK PPA PROBE FAIL\n");halt();}
    myy_rwdt_feed();
    extern bool myy_s31_amoled_probe(void);
    if(!myy_s31_amoled_probe()){esp_rom_printf("MYYK AMOLED PROBE FAIL\n");halt();}
    myy_rwdt_feed();
    boot_stack_fill();
    if(!memory_fill(0)){esp_rom_printf("MYYK CORE0 POOL FAIL\n");halt();}
    myy_rwdt_feed();
    BARRIER();atomic_store_explicit(&memory_ready,1,memory_order_release);
    nk_mail_init(&mail[0]);nk_mail_init(&mail[1]);configure_timers();
    if(!local_preflight(0)){esp_rom_printf("MYYK CORE0 PREFLIGHT FAIL\n");halt();}
    esp_rom_printf("MYYK CORE0 PENDING OK; releasing CORE1\n");
#if MYY_PERSIST_FLASH
    extern void myy_player_flash_init_early(void);
    myy_player_flash_init_early();
#else
    esp_rom_printf("MYYK PERSIST DISABLED BUILD_FLAG\n");
#endif
    startup_resume_other_cores();
    if(!wait_atomic(&cores[1].stage,PENDING_OK,450000000u)||
       atomic_load_explicit(&cores[1].done,memory_order_acquire)){
        report(1);esp_rom_printf("MYYK CORE1 PREFLIGHT FAIL\n");halt();
    }
    if(!memory_check(0)){
        esp_rom_printf("MYYK CORE0 PSRAM CHECK FAIL ERR=%u\n",mem_errors[0]);halt();
    }
    esp_rom_printf("MYYK PSRAM CROSS CHECK WORDS=%u/%u ERR=%u/%u\n",mem_words[0],mem_words[1],mem_errors[0],mem_errors[1]);
    esp_rom_printf("MYYK CORE1 PENDING OK; ARM BOTH\n");
    atomic_store_explicit(&go,1,memory_order_release);
    run_local(0);
    boot_stack_sample(0);
    wait_atomic(&cores[1].done,1,300000000u);
    if(atomic_load_explicit(&cores[1].done,memory_order_acquire)==1u&&
       !wait_atomic(&boot_retired,1,300000000u)){esp_rom_printf("MYYK MEMORY RETIRE TIMEOUT\n");halt();}
    report(0);report(1);
    unsigned a=atomic_load_explicit(&cores[0].done,memory_order_acquire);
    unsigned b=atomic_load_explicit(&cores[1].done,memory_order_acquire);
    if(a&&b){REG_CLR_BIT(SYSTIMER_INT_ENA_REG,3u);REG_CLR_BIT(SYSTIMER_CONF_REG,SYSTIMER_TARGET0_WORK_EN|SYSTIMER_TARGET1_WORK_EN);}
    bool release_ok=true;
    if(a==1&&b==1){
        if(!wait_atomic(&boot_retired,1,300000000u)){esp_rom_printf("MYYK MEMORY RETIRE TIMEOUT\n");halt();}
        for(unsigned h=0;h<2;h++)for(unsigned i=0;i<POOL_BYTES/BLOCK_BYTES;i++)
            if(!nk_pool_put(&pools[h],leases[h][i])||nk_pool_ptr(&pools[h],leases[h][i]))release_ok=false;
        if(pools[0].used||pools[1].used)release_ok=false;
        esp_rom_printf("MYYK POOL RELEASE %s\n",release_ok?"OK":"FAIL");
    }
    esp_rom_printf("MYYK S31 PSRAM+IPI %s\n",a==1&&b==1&&release_ok?"PASS":"FAIL");
    if(a==1&&b==1&&release_ok&&(!boot_guard_ok[0]||!boot_guard_ok[1])){esp_rom_printf("MYYK BOOT STACK GUARD FAIL\n");halt();}
    if(a==1&&b==1&&release_ok){if(!runtime_memory_init()){esp_rom_printf("MYYK MEMORY RECLAIM RESULT=FAIL\n");halt();}myy_rwdt_feed();
        if(MYY_SERVICE_PROBE){
            myy_rwdt_feed();ns_probe_init(&service_probe);
            #ifdef MYY_SERVICE_LEGACY_ATOMICS
            esp_rom_printf("MYYK SERVICE ATOMICS MODE=LEGACY\n");
#else
            esp_rom_printf("MYYK SERVICE ATOMICS MODE=AMO_PAIR_SEM_GATE\n");
#endif
            esp_rom_printf("MYYK SERVICE CONFIG ISOLATION=64 BACKOFF=1_5US STALL_MS=2000 TOTAL_MS=8000 Q0=%08x Q1=%08x SEM0=%08x SEM1=%08x\n",(unsigned)(uintptr_t)&service_probe.q[0].v,(unsigned)(uintptr_t)&service_probe.q[1].v,(unsigned)(uintptr_t)&service_probe.sem[0].v,(unsigned)(uintptr_t)&service_probe.sem[1].v);
            atomic_store_explicit(&service_go,1,memory_order_release);service_run(0);
            bool retired=wait_atomic(&service_probe.done[1],1,960000000u);
            unsigned d0=atomic_load_explicit(&service_probe.done[0],memory_order_acquire),d1=atomic_load_explicit(&service_probe.done[1],memory_order_acquire);
            if(!retired){esp_rom_printf("MYYK SERVICE PROBE TIMEOUT\n");halt();}
            bool ok=ns_probe_clean(&service_probe,service_gates,runtime_arena);
            if(ok)for(unsigned r=0;r<2;r++)runtime_arena[r].peak=0;
            atomic_store_explicit(&service_qualified,ok,memory_order_release);
            esp_rom_printf("MYYK SERVICE PROBE RESULT=%s C0=%u C1=%u ERR0=%u ERR1=%u OPS_PER_CORE=%u MUTEX_COUNT=%u SHARED_ARENA=%u TASK_MODEL=%u SCOPE=BOOT_FOREGROUND SIMD=UNQUALIFIED WIFI=OFF\n",ok?"PASS":"FAIL",d0,d1,atomic_load_explicit(&service_probe.errors[0],memory_order_relaxed),atomic_load_explicit(&service_probe.errors[1],memory_order_relaxed),NS_PROBE_OPS,service_probe.shared_count,(unsigned)ok,(unsigned)ok);
            for(unsigned h=0;h<2;h++){
                const ns_probe_diag *d=&service_probe.diag[h];
                esp_rom_printf("MYYK SERVICE DETAIL CORE=%u ITER=%u STEP=%u CAUSE=%u RETRIES=%u EXPECT=%08x OBSERVED=%08x\n",h,d->iteration,d->step,d->cause,d->retries,d->expected,d->observed);
                const ns_queue *q=&service_probe.q[h].v;const mya_arena *ar=&runtime_arena[h];
                esp_rom_printf("MYYK SERVICE PROGRESS CORE=%u TX=%u RX=%u GIVE=%u TAKE=%u ALLOC=%u FREE=%u\n",h,d->tx,d->rx,d->give,d->take,d->allocs,d->frees);
                esp_rom_printf("MYYK SERVICE STATE CORE=%u Q_GATE=%u Q_COUNT=%u Q_HEAD=%u SEM=%u SEM_GATE=%u ARENA_GATE=%u ARENA_USED=%u ARENA_LIVE=%u\n",h,atomic_load(&q->gate.held),q->count,q->head,atomic_load(&service_probe.sem[h].v.count),atomic_load(&service_probe.sem[h].v.gate.held),atomic_load(&service_gates[h].held),ar->used,ar->live);
            }
            esp_rom_printf("MYYK SERVICE SHARED MUTEX_GATE=%u OWNER=%u DEPTH=%u EVENT_GATE=%u EVENT_BITS=%08x CLEAN=%u\n",atomic_load(&service_probe.mutex.gate.held),service_probe.mutex.owner,service_probe.mutex.depth,atomic_load(&service_probe.event.gate.held),service_probe.event.bits,(unsigned)ok);
            if(!ok){esp_rom_printf("MYYK SERVICE PROBE FAILED; shared API disabled; halt to preserve arena integrity\n");halt();}
            myy_rwdt_feed();
        }
        if(MYY_RESIDENT_WFI?MYY_WFI_CORE_MASK:0u){configure_resident_timers();atomic_store_explicit(&idle_ready,1,memory_order_release);}
        esp_rom_printf("MYYK IDLE CONFIG WFI=%u CORE_MASK=%u TIMER_US=%u CORE0_ACTIVE=LEGACY CORE1_WAKE=IPI_TIMER_FALLBACK TICKLESS=%u TICK_MASK=%u\n",(unsigned)MYY_RESIDENT_WFI,(unsigned)MYY_WFI_CORE_MASK,MYY_IDLE_TICK_US,(unsigned)MYY_RESIDENT_TICKLESS,(unsigned)MYY_TICKLESS_CORE_MASK);
        enter_service_stack(0,resident_core0_entry);}
    halt();
}
void app_main(void){esp_rom_printf("MYYK ERROR unexpected app_main\n");halt();}
