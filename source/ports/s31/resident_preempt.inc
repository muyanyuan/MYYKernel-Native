/* Included in bringup.c after the idle runtime. Foreground owns the shared
 * timer config lock. ISR only acks its own comparator and switches frames.
 * No arbitrary service/lock holder can be preempted by this qualification. */
#if MYY_RESIDENT_PREEMPT_PROBE && MYY_RESIDENT_TICKLESS
#include "resident_preempt.h"
#ifndef MYY_PIE_PROBE
#define MYY_PIE_PROBE 0
#endif
#if MYY_PIE_PROBE
#include "pie_context.h"
static struct {
    myy_pie_image root,expected[2],ctx[2],seed,root_readback;
    unsigned root_state,ctx_state[2],checks,distinct,root_ok;
} rp_pie;
#endif
extern void myy_rp_worker0(void),myy_rp_worker1(void),myy_rp_ecall0(void),myy_rp_ecall1(void);
typedef struct {
    myy_rp_schedule s;
    myy_rp_worker w[2];
    unsigned char *stack[2];size_t bytes;
    volatile unsigned armed,finished;
    unsigned phase,error,guard,peak[2],elapsed,restore_ok,last_tick,min_span,max_span;
} rp_core;
static _Alignas(16) rp_core rp[2];
static _Atomic unsigned rp_done[2];
static bool rp_reported;
#if MYY_PIE_PROBE
static bool rp_sram(const void *a,size_t n){uintptr_t v=(uintptr_t)a;return !(v&15u)&&v>=SOC_DIRAM_DRAM_LOW&&v<SOC_DIRAM_DRAM_HIGH&&n<=SOC_DIRAM_DRAM_HIGH-v;}
static bool rp_equal(const myy_pie_image *a,const myy_pie_image *b){for(unsigned i=0;i<215;i++)if(a->bytes[i]!=b->bytes[i])return false;return true;}
static void rp_pie_root_save(void){rp_pie.root_state=myy_pie_state();if(rp_pie.root_state)myy_pie_save(&rp_pie.root);}
static void rp_pie_root_restore(void){if(rp_pie.root_state){myy_pie_enable(1);myy_pie_load(&rp_pie.root);}myy_pie_enable(rp_pie.root_state);}
static bool rp_pie_init(void){
    if(!rp_sram(&rp_pie,sizeof rp_pie))return false;
    rp_pie_root_save();myy_pie_enable(1);bool ok=myy_pie_state()!=0;
    if(ok)for(unsigned s=0;s<2;s++){
        for(unsigned i=0;i<224;i++)rp_pie.seed.bytes[i]=0;
        for(unsigned i=0;i<208;i++)rp_pie.seed.bytes[i]=(uint8_t)(i*13u+s*71u+11u);
        for(unsigned i=208;i<213;i++)rp_pie.seed.bytes[i]=(uint8_t)(i+s*19u);
        rp_pie.seed.bytes[213]=(uint8_t)(s?0x23:0x12);rp_pie.seed.bytes[214]=(uint8_t)(s?17:5);
        myy_pie_load(&rp_pie.seed);myy_pie_save(&rp_pie.expected[s]);rp_pie.ctx[s]=rp_pie.expected[s];rp_pie.ctx_state[s]=myy_pie_state();
        for(unsigned i=0;i<128;i++)if(rp_pie.expected[s].bytes[i]!=rp_pie.seed.bytes[i])ok=false;
        for(unsigned i=213;i<215;i++)if(rp_pie.expected[s].bytes[i]!=rp_pie.seed.bytes[i])ok=false;
    }
    const unsigned cuts[]={0,128,160,192,208,213,215};
    for(unsigned g=0;g<6;g++)for(unsigned i=cuts[g];i<cuts[g+1];i++)if(rp_pie.expected[0].bytes[i]!=rp_pie.expected[1].bytes[i]){rp_pie.distinct|=1u<<g;break;}
    rp_pie_root_restore();return ok&&rp_pie.distinct==63u;
}
#endif
static nk_frame *rp_frame(rp_core *r,unsigned id,const nk_frame *root){
    uintptr_t top=(uintptr_t)(r->stack[id]+r->bytes);
    myy_s31_frame *full=(myy_s31_frame*)(top-sizeof(*full));
    for(unsigned i=0;i<sizeof(*full)/sizeof(uint32_t);i++)((uint32_t*)full)[i]=0;
    nk_frame *f=&full->integer;
    f->x[2]=(uint32_t)top;f->x[3]=root->x[3];f->x[4]=root->x[4];
    f->x[10]=(uint32_t)(uintptr_t)&r->w[id];f->x[11]=(uint32_t)(uintptr_t)&r->w[id].error;
    f->pc=(uint32_t)(uintptr_t)(id?myy_rp_worker1:myy_rp_worker0);
    f->status=root->status|MYY_S31_FS_MASK;f->pad[0]=root->pad[0];return f;
}
/* NULL means not ours. Caller already handled audio EOF. */
static IRAM nk_frame *rp_dispatch(unsigned h,nk_frame *f){
    rp_core *r=&rp[h];if(!r->armed)return 0;
    uint32_t cause=f->pad[0];bool timer=(cause&0x80000000u)&&(cause&0xfffu)==TIMER_IRQ;
    bool escape=!(cause&0x80000000u)&&(cause&0xfffu)==11u&&r->s.root&&r->s.current<2&&
        f->pc==(uint32_t)(uintptr_t)(r->s.current?myy_rp_ecall1:myy_rp_ecall0);
    if(!timer&&!escape)return 0;
    if(timer){
        bool pending=(REG_READ(SYSTIMER_INT_ST_REG)&mask(h))!=0;
        REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
        if(!pending)return f; /* stale line cannot count as a slice */
    }
#if MYY_PIE_PROBE
    unsigned old=r->s.current;
    if(h==1){
        if(!r->s.root)rp_pie_root_save();
        else if(old<2){
            rp_pie.ctx_state[old]=myy_pie_state();
            if(!rp_pie.ctx_state[old])r->s.error=3;
            else {myy_pie_save(&rp_pie.ctx[old]);if(!rp_equal(&rp_pie.ctx[old],&rp_pie.expected[old]))r->s.error=3;else rp_pie.checks++;}
        }
    }
#endif
    if(timer){
        uint32_t now=CSR_READ(mcycle);
        if(r->s.root){uint32_t dt=now-r->last_tick;if(!r->min_span||dt<r->min_span)r->min_span=dt;if(dt>r->max_span)r->max_span=dt;
            if(dt<800u*MYY_IDLE_CPU_PER_US||dt>2000u*MYY_IDLE_CPU_PER_US)r->s.error=5;}
        r->last_tick=now;
    }
    if(!r->s.root){r->s.task[0]=rp_frame(r,0,f);r->s.task[1]=rp_frame(r,1,f);}
    unsigned next;
    if(escape){r->s.error=4;r->s.current=MYY_RP_ROOT;next=MYY_RP_ROOT;}
    else next=myy_rp_tick(&r->s,f,r->w);
    if(r->s.error&&r->s.root)next=MYY_RP_ROOT;
    if(next==MYY_RP_ROOT){
        idle_line(TIMER_IRQ,0);
#if MYY_PIE_PROBE
        if(h==1)rp_pie_root_restore();
#endif
        r->armed=0;r->finished=1;return r->s.root;
    }
#if MYY_PIE_PROBE
    if(h==1){myy_pie_enable(1);myy_pie_load(&rp_pie.ctx[next]);myy_pie_enable(rp_pie.ctx_state[next]);}
#endif
    return r->s.task[next];
}
/* Run once per hart, only from the post-suite resident safe point. */
void myy_resident_preempt_probe(unsigned h,void *a,void *b,size_t bytes){
    if(h>1||hart()!=h)return;
    rp_core *r=&rp[h];if(r->phase)return;r->phase=1;
    myy_idle_hart *d=&idle_hart[h];
    uint32_t saved=CSR_READ(mstatus);IRQ_OFF();
    if(!atomic_load_explicit(&idle_ready,memory_order_acquire)||d->qual!=1||d->tick_state!=1||!d->tick_masked_ok||d->clock.failed||bytes<4096||((uintptr_t)a&15u)||((uintptr_t)b&15u)||!a||!b||a==b){r->error=1;goto out;}
#if MYY_PIE_PROBE
    if(h==1&&(!rp_sram(a,bytes)||!rp_sram(b,bytes)||!rp_pie_init())){r->error=2;goto out;}
#endif
    r->stack[0]=a;r->stack[1]=b;r->bytes=bytes;
    for(unsigned i=0;i<2;i++)for(size_t j=0;j<bytes;j++)r->stack[i][j]=STACK_MARK;
    myy_rp_init(&r->s);
    idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);
    atomic_store_explicit(&d->tick_armed,0,memory_order_relaxed);
    if(!tickless_program(h,0,true)){r->error=3;goto restore;}
    uint32_t start=CSR_READ(mcycle);r->w[0].start=start;r->w[1].start=start;
    r->armed=1;BARRIER();idle_line(TIMER_IRQ,1);IRQ_ON();
    /* Root is interrupted once; workers run until hardware switches them back.
     * If the initial IRQ never arrives, this awake timeout remains reachable. */
    while(!r->finished&&(uint32_t)(CSR_READ(mcycle)-start)<MYY_RP_TIMEOUT_CYCLES){}
    IRQ_OFF();idle_line(TIMER_IRQ,0);r->armed=0;BARRIER();
    r->elapsed=(uint32_t)(CSR_READ(mcycle)-start)/MYY_IDLE_CPU_PER_US;
    if(!r->finished||r->s.error||r->s.slices!=MYY_RP_SLICES||r->s.switches!=MYY_RP_SLICES-1||r->elapsed<7000u||r->elapsed>=20000u||r->s.visits[0]!=4||r->s.visits[1]!=4||r->w[0].error||r->w[1].error)r->error=4;
    r->guard=1;for(unsigned i=0;i<2;i++){r->peak[i]=stack_used(r->stack[i],bytes);for(unsigned j=0;j<64;j++)if(r->stack[i][j]!=STACK_MARK)r->guard=0;}
    if(!r->guard)r->error=5;
#if MYY_PIE_PROBE
    if(h==1&&r->finished){
        rp_pie.root_ok=myy_pie_state()==rp_pie.root_state;
        if(rp_pie.root_ok&&rp_pie.root_state){myy_pie_save(&rp_pie.root_readback);rp_pie.root_ok=rp_equal(&rp_pie.root_readback,&rp_pie.root);myy_pie_enable(rp_pie.root_state);}
        if(rp_pie.checks!=MYY_RP_SLICES||!rp_pie.root_ok)r->error=6;
    }
#endif
restore:
    idle_line(TIMER_IRQ,0);
    /* Restore the previous idle state only after requalifying a fresh one-shot.
     * tickless_qualify leaves the alarm stopped. On failure it restores period
     * or marks the idle path unqualified, using the existing safe fallback. */
    if(tickless_stop(h)&&tickless_qualify(h,d))r->restore_ok=1;
    else {if(d->tick_state!=2)tickless_restore(h,d);if(!r->error)r->error=7;}
out:
    if(saved&8u)IRQ_ON();
    r->phase=2;atomic_store_explicit(&rp_done[h],1,memory_order_release);
}
void myy_resident_preempt_report(void){
    if(rp_reported||!atomic_load_explicit(&rp_done[0],memory_order_acquire)||!atomic_load_explicit(&rp_done[1],memory_order_acquire))return;
    rp_reported=true;
    for(unsigned h=0;h<2;h++){
        rp_core *r=&rp[h];unsigned pie_checks=0,distinct=0,root_ok=0;
#if MYY_PIE_PROBE
        if(h==1){pie_checks=rp_pie.checks;distinct=rp_pie.distinct;root_ok=rp_pie.root_ok;}
#endif
        esp_rom_printf("MYYK RESIDENT PREEMPT CORE=%u RESULT=%s ERR=%u SCHED_ERR=%u SLICES=%u SWITCHES=%u VISIT0=%u VISIT1=%u LOOP0=%u LOOP1=%u REGERR0=%u REGERR1=%u PIE_CHECKS=%u DISTINCT=%02x ROOT_PIE_OK=%u GUARD=%u STACK0=%u STACK1=%u US=%u MIN_SLICE_US=%u MAX_SLICE_US=%u TIMER_RESTORE=%u SCOPE=BOUNDED_POST_SUITE\n",h,r->error?"FAIL":"PASS",r->error,r->s.error,r->s.slices,r->s.switches,r->s.visits[0],r->s.visits[1],r->w[0].loops,r->w[1].loops,r->w[0].error,r->w[1].error,pie_checks,distinct,root_ok,r->guard,r->peak[0],r->peak[1],r->elapsed,r->min_span/MYY_IDLE_CPU_PER_US,r->max_span/MYY_IDLE_CPU_PER_US,r->restore_ok);
    }
    esp_rom_printf("MYYK RESIDENT PREEMPT SUITE RESULT=%s THREAD_PREEMPT=UNQUALIFIED THREAD_IPI=OFF WIFI=OFF\n",rp[0].error||rp[1].error?"FAIL":"PASS");
}
#else
void myy_resident_preempt_probe(unsigned h,void *a,void *b,size_t bytes){(void)h;(void)a;(void)b;(void)bytes;}
void myy_resident_preempt_report(void){}
#endif
