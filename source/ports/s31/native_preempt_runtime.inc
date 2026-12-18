/* Stackful nt_sched backend. Timer grants one bounded slice and returns to the
 * resident root before the next nt_run_one decision. Never preempts drivers or
 * root locks. Restored qualified periodic timer launch and park. No ISR calls
 * the generic foreground scheduler. Separate Core1 audio-window workload. */
#if MYY_NATIVE_PREEMPT_PROBE && MYY_RESIDENT_PREEMPT_PROBE && MYY_RESIDENT_TICKLESS
#include "thread.h"
#include "memory_runtime.h"
#ifndef MYY_NATIVE_MANAGED_STACK
#define MYY_NATIVE_MANAGED_STACK 1
#endif
#ifndef MYY_NATIVE_AUDIO_LONG
#define MYY_NATIVE_AUDIO_LONG 1
#endif
#define NP_AUDIO_TARGET_BLOCK 88500u
#define NP_AUDIO_MIN_DELTA 87000u
#define NP_LIMIT_US 8000000u
#define NP_WAIT_US 2000000u
#define NP_QUANTUM_US 1000u
typedef struct {
    nt_sched sched;
    nk_frame *root,*frames[NT_MAX];
    unsigned h,selected,phase,error,launches,parks,blocks,sleeps,exits,guard,peak[2];
    volatile unsigned forced;
    unsigned high,low,tx,rx,timeout,sleep_ok,regs,compute[2],pie_ok,restore,irq_ok,launch_max;
    uint32_t start,last_launch,min_slice,max_slice,launch_request;
    volatile unsigned armed,finished,audio_stop;
    unsigned created,reaped,irq_count_ok,irq_queue_ok;
    nt_irq_count irq_count;nt_irq_queue irq_queue;
    _Atomic unsigned irq_resource_errors;
#if MYY_PIE_PROBE
    myy_pie_image root_pie,pie[NT_MAX];
    unsigned root_state,pie_state[NT_MAX];
#endif
} np_core;
static _Alignas(64) np_core np[2];
#ifndef MYY_NATIVE_AUDIO_CONCURRENT
#define MYY_NATIVE_AUDIO_CONCURRENT 1
#endif
#if MYY_NATIVE_AUDIO_CONCURRENT
static _Alignas(64) np_core np_audio;
static _Atomic unsigned np_audio_window,np_audio_done;
static unsigned np_audio_reported,np_audio_first,np_audio_last;
/* Single qualification per boot. One atomic word publishes both terminal reason
 * and final completed count, so Core1 cannot see a torn EOF/cancel event. */
#define NP_AUDIO_COUNT_MASK 0x3fffffffu
#define NP_AUDIO_END_SHIFT 30u
enum { NP_AUDIO_OPEN, NP_AUDIO_EOF, NP_AUDIO_CANCEL, NP_AUDIO_FAULT };
static unsigned np_audio_end_reason,np_audio_deferred,np_audio_skip,np_audio_stop_slices;
static uint32_t np_audio_stamp,np_audio_changed;
static uint64_t np_audio_elapsed;
static _Atomic unsigned np_audio_stage,np_audio_launches,np_audio_forced;
#endif
static np_core *np_active[2]; /* owner only, MIE off when changed */
/* Published on Core1; Core0 can inspect even if the render worker stops. */
static void np_trace(np_core *r,unsigned stage){
#if MYY_NATIVE_AUDIO_CONCURRENT
    if(r==&np_audio){atomic_store_explicit(&np_audio_launches,r->launches,memory_order_relaxed);atomic_store_explicit(&np_audio_forced,r->forced,memory_order_relaxed);atomic_store_explicit(&np_audio_stage,stage,memory_order_release);}
#else
    (void)r;(void)stage;
#endif
}
static void np_audio_diag(void){
#if MYY_NATIVE_AUDIO_CONCURRENT
    unsigned stage=atomic_load_explicit(&np_audio_stage,memory_order_acquire);
    esp_rom_printf("MYYK NATIVE AUDIO DIAG STAGE=%u LAUNCH=%u FORCED=%u WINDOW=%u DONE=%u\n",stage,atomic_load_explicit(&np_audio_launches,memory_order_relaxed),atomic_load_explicit(&np_audio_forced,memory_order_relaxed),atomic_load_explicit(&np_audio_window,memory_order_acquire),atomic_load_explicit(&np_audio_done,memory_order_acquire));
#endif
}
static void np_irq_notify(unsigned h){if(atomic_load_explicit(&np_ipi_active[h],memory_order_acquire)){
    np_core *r=&np[h];nt_irq_post(&r->sched,1u);
    if(nt_irq_count_post(&r->sched,&r->irq_count)!=NS_OK)atomic_fetch_add_explicit(&r->irq_resource_errors,1,memory_order_relaxed);
    if(nt_irq_queue_post(&r->sched,&r->irq_queue,0x1a710000u|h)!=NS_OK)atomic_fetch_add_explicit(&r->irq_resource_errors,1,memory_order_relaxed);
}}
static ns_queue np_queue[2];static uint32_t np_data[2];static ns_sem np_empty[2];
static _Atomic unsigned np_go,np_started[2],np_done[2];static bool np_reported,np_storage_ready;
bool myy_native_preempt_storage_ready(void){return np_storage_ready;}
#if MYY_PIE_PROBE
static _Alignas(16) uint32_t np_x[2][4],np_y[2][4],np_z[2][4];
#endif
static uint64_t np_clock(void *arg){np_core *r=arg;return (uint32_t)(CSR_READ(mcycle)-r->start)/MYY_IDLE_CPU_PER_US;}
static uintptr_t np_enter(void *arg){(void)arg;uint32_t key=CSR_READ(mstatus);IRQ_OFF();return key;}
static void np_leave(void *arg,uintptr_t key){(void)arg;if(key&8u)IRQ_ON();}
static void np_notify(void *arg){np_core *r=arg;unsigned h=r->h;if(h!=hart()&&atomic_load_explicit(&np_ipi_active[h],memory_order_acquire)){
    atomic_store_explicit(&np_ipi_pending[h],1,memory_order_release);
    atomic_fetch_add_explicit(&np_ipi_tx[hart()],1,memory_order_relaxed);ipi_send(h);
}}
static bool np_frame_ok(const nt_thread *t,const nk_frame *f){
    uintptr_t p=(uintptr_t)f,lo=(uintptr_t)t->stack,hi=lo+t->bytes;
    return f&&!(p&15u)&&p>=lo+NT_GUARD&&p<=hi&&hi-p>=sizeof(myy_s31_frame);
}
static nk_frame *np_initial(np_core *r,unsigned id,const nk_frame *root){
    nt_thread *t=&r->sched.t[id];uintptr_t top=(uintptr_t)(t->stack+t->bytes);
    myy_s31_frame *full=(myy_s31_frame*)(top-sizeof(*full));
    for(unsigned i=0;i<sizeof(*full)/sizeof(uint32_t);i++)((uint32_t*)full)[i]=0;
    nk_frame *f=&full->integer;
    f->x[2]=(uint32_t)top;f->x[3]=root->x[3];f->x[4]=root->x[4];
    f->x[8]=(uint32_t)(uintptr_t)&r->sched;f->pc=(uint32_t)(uintptr_t)nt_bootstrap;
    f->status=root->status|MYY_S31_FS_MASK;f->pad[0]=root->pad[0];return f;
}
static IRAM nk_frame *np_dispatch(unsigned h,nk_frame *f){
    np_core *r=np_active[h];if(!r||!r->armed)return 0;
    uint32_t cause=f->pad[0];if(!(cause&0x80000000u)||(cause&0xfffu)!=TIMER_IRQ)return 0;
    bool pending=(REG_READ(SYSTIMER_INT_ST_REG)&mask(h))!=0;
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();if(!pending)return f;
    unsigned id=r->selected;nt_thread *t=&r->sched.t[id];
    if(!r->root){
        r->root=f;np_trace(r,3);
        if(!r->frames[id])r->frames[id]=np_initial(r,id,f);
        if(!np_frame_ok(t,r->frames[id])){r->error=4;goto finish;}
#if MYY_PIE_PROBE
        if(h==1){r->root_state=myy_pie_state();if(r->root_state)myy_pie_save(&r->root_pie);
            if(r->pie_state[id]){myy_pie_enable(1);myy_pie_load(&r->pie[id]);}myy_pie_enable(r->pie_state[id]);}
#endif
        r->last_launch=CSR_READ(mcycle);uint32_t latency=r->last_launch-r->launch_request;
        if(latency>r->launch_max)r->launch_max=latency;
        r->launches++;np_trace(r,4);return r->frames[id];
    }
    np_trace(r,6);uint32_t span=CSR_READ(mcycle)-r->last_launch;
    if(!r->min_slice||span<r->min_slice)r->min_slice=span;
    if(span>r->max_slice)r->max_slice=span;
    if(span<800u*MYY_IDLE_CPU_PER_US||span>2000u*MYY_IDLE_CPU_PER_US)r->error=3;
    if(!np_frame_ok(t,f)){r->error=4;t->state=NT_FAULT;}else{
        r->frames[id]=f;
        if(t->state==NT_RUNNING){r->forced++;t->state=NT_READY;}
        else if(t->state==NT_READY||t->state==NT_BLOCKED||t->state==NT_SLEEP||t->state==NT_DONE){
            r->parks++;if(t->state==NT_BLOCKED)r->blocks++;if(t->state==NT_SLEEP)r->sleeps++;if(t->state==NT_DONE)r->exits++;
        }else r->error=4;
    }
#if MYY_PIE_PROBE
    if(h==1){r->pie_state[id]=myy_pie_state();if(r->pie_state[id])myy_pie_save(&r->pie[id]);
        if(r->root_state){myy_pie_enable(1);myy_pie_load(&r->root_pie);}myy_pie_enable(r->root_state);}
#endif
finish:
    idle_line(TIMER_IRQ,0);r->armed=0;r->finished=1;np_trace(r,7);BARRIER();return r->root;
}
static int np_run(nt_sched *s,unsigned id,void *arg){
    np_core *r=arg;unsigned h=r->h;myy_idle_hart *d=&idle_hart[h];
    if(hart()!=h||s!=&r->sched||id>=NT_MAX||d->qual!=1||d->tick_state!=1||!d->tick_masked_ok||d->clock.failed)return -1;
    uint32_t saved=CSR_READ(mstatus);IRQ_OFF();idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);
    atomic_store_explicit(&d->tick_armed,0,memory_order_relaxed);
    r->selected=id;r->root=0;r->finished=0;r->armed=0;np_active[h]=r;np_trace(r,2);
    bool programmed=tickless_program(h,0,true);
    if(programmed){
        uint32_t start=CSR_READ(mcycle);r->launch_request=start;r->armed=1;BARRIER();idle_line(TIMER_IRQ,1);idle_line(IPI_IRQ,1);IRQ_ON();
        /* First IRQ launches the task. Second IRQ returns to root. Awake
         * timeout handles a missing first IRQ, not a wedged running task. */
        while(!r->finished&&(uint32_t)(CSR_READ(mcycle)-start)<4u*NP_QUANTUM_US*MYY_IDLE_CPU_PER_US){}
    }
    IRQ_OFF();idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);r->armed=0;np_active[h]=0;np_trace(r,8);BARRIER();
    bool stopped=tickless_stop(h);
    if(!stopped){(void)tickless_restore(h,d);r->error=3;}
    if(saved&8u)IRQ_ON();
    if(!programmed||!r->finished||!stopped||r->error){np_trace(r,10);return -1;}
    np_trace(r,9);
    return 0;
}
/* Publish a voluntary state change with local IRQs off, then let the next
 * timer boundary save the full stack. No ABI swap is used. No mutex/gate
 * may be held here. Resume returns at the same point only when RUNNING. */
static bool np_park(nt_sched *s,nt_state state,uint64_t due,uint64_t retry,uint32_t seen,void *arg){
    np_core *r=arg;uintptr_t key=np_enter(r);
    int id=s->current;if(!(key&8u)||!r->armed||id<0||id>=(int)NT_MAX||r->selected!=(unsigned)id){np_leave(r,key);return false;}
    nt_thread *t=&s->t[id];t->due=due;t->retry=retry;t->seen=seen;t->state=state;BARRIER();np_leave(r,key);
    while(t->state!=NT_RUNNING){__asm__ volatile("":::"memory");}
    return s->current==id;
}
static void np_reset(void *arg,unsigned id){np_core *r=arg;r->frames[id]=0;
#if MYY_PIE_PROBE
    r->pie_state[id]=0;
#endif
}
static const nt_async_ops np_ops={.run=np_run,.park=np_park,.notify=np_notify,.enter=np_enter,.leave=np_leave,.reset=np_reset,.retry_us=10000};
static void np_fail(np_core *r,unsigned e){if(!r->error)r->error=e;}
static void np_compute(nt_sched *s,np_core *r,unsigned id,unsigned us){
    uint32_t begin=CSR_READ(mcycle);volatile uint32_t v=0x12345678u+id;
#if MYY_PIE_PROBE
    if(r->h==1){myy_pie_enable(1);for(unsigned i=0;i<4;i++){np_x[id][i]=i+100u*id;np_y[id][i]=i*7u+13u;}}
#endif
    do{
        v=(v<<5)^(v>>3)^0x31415927u;r->compute[id]++;
#if MYY_PIE_PROBE
        if(r->h==1){myy_pie_add4(np_x[id],np_y[id],np_z[id]);for(unsigned i=0;i<4;i++)if(np_z[id][i]!=np_x[id][i]+np_y[id][i]){np_fail(r,8);return;}r->pie_ok++;}
#endif
    }while((uint32_t)(CSR_READ(mcycle)-begin)<us*MYY_IDLE_CPU_PER_US);
    (void)v;(void)s;
}
static void np_high(nt_sched *s,void *arg){np_core *r=arg;unsigned h=r->h;
    r->high=1;uint32_t v=0;
    if(nt_queue_recv(s,&np_queue[h],&v,NP_WAIT_US)!=NT_OK||v!=(0xcaf00000u|(h^1u))){np_fail(r,5);return;}r->rx++;
    uint32_t irq_bits=0;if(nt_irq_wait(s,&irq_bits,NP_WAIT_US)!=NT_OK||irq_bits!=1u){np_fail(r,10);return;}r->irq_ok=1;
    uint32_t irq_msg=0;
    if(nt_irq_count_wait(s,&r->irq_count,NP_WAIT_US)!=NT_OK){np_fail(r,10);return;}r->irq_count_ok=1;
    if(nt_irq_queue_wait(s,&r->irq_queue,&irq_msg,NP_WAIT_US)!=NT_OK||irq_msg!=(0x1a710000u|h)){np_fail(r,10);return;}r->irq_queue_ok=1;
    if(!nt_register_probe(s,301u+h)){np_fail(r,6);return;}r->regs++;
    np_compute(s,r,0,6000);if(r->error)return;
    uint64_t before=np_clock(r);if(!nt_sleep(s,2000)||np_clock(r)-before<2000){np_fail(r,7);return;}r->sleep_ok=1;
    before=np_clock(r);if(nt_sem_wait(s,&np_empty[h],3000)!=NT_TIMEOUT||np_clock(r)-before<3000){np_fail(r,7);return;}r->timeout=1;
}
static void np_low(nt_sched *s,void *arg){np_core *r=arg;unsigned h=r->h,peer=h^1u;
    if(!r->high){np_fail(r,9);return;}r->low=1;
    np_compute(s,r,1,10000);if(r->error)return;
    uint32_t v=0xcaf00000u|h;if(nt_queue_send(s,&np_queue[peer],&v,false,NP_WAIT_US)!=NT_OK){np_fail(r,5);return;}
    r->tx++;nt_notify(&np[peer].sched);
    np_compute(s,r,1,10000);if(r->error)return;
    if(!nt_register_probe(s,401u+h)){np_fail(r,6);return;}r->regs++;
}
#if MYY_NATIVE_MANAGED_STACK
static ns_result np_stack_take(void *arg,mya_owner o,uint32_t n,uint32_t align,mya_handle *h,void **p){(void)arg;return myy_mem_shared_take(MYY_RAM_INTERNAL,o,n,align,h,p);}
static ns_result np_stack_put(void *arg,mya_handle h){(void)arg;return myy_mem_shared_put(MYY_RAM_INTERNAL,h);}
static const nt_stack_allocator np_allocator={np_stack_take,np_stack_put};
#endif
/* Earlier probes keep their fixed stacks. The general backend uses arena
 * leases, root-only lifecycle. Contention returns to the normal service loop. */
uint32_t myy_native_preempt_poll(unsigned h,void *a,void *b,size_t bytes){
    if(h>1||hart()!=h||!atomic_load_explicit(&rp_done[0],memory_order_acquire)||!atomic_load_explicit(&rp_done[1],memory_order_acquire)||rp[0].error||rp[1].error)return 0;
    if(h==0&&!atomic_load_explicit(&np_go,memory_order_relaxed)){
        for(unsigned i=0;i<2;i++){np[i].h=i;nt_init(&np[i].sched,np_clock,&np[i]);(void)nt_bind_async(&np[i].sched,&np_ops,&np[i]);(void)ns_queue_init(&np_queue[i],&np_data[i],sizeof(uint32_t),1,sizeof(uint32_t));(void)ns_sem_init(&np_empty[i],1,0);(void)nt_irq_count_init(&np[i].irq_count,8);(void)nt_irq_queue_init(&np[i].irq_queue,8);atomic_init(&np[i].irq_resource_errors,0);
#if MYY_NATIVE_MANAGED_STACK
            (void)nt_bind_allocator(&np[i].sched,&np_allocator,0);
#endif
        }
        atomic_store_explicit(&np_go,1,memory_order_release);
    }
    if(!atomic_load_explicit(&np_go,memory_order_acquire))return 500;
    np_core *r=&np[h];
    if(!r->phase){r->start=CSR_READ(mcycle);r->phase=4;}
    if(r->phase==4){
#if MYY_NATIVE_MANAGED_STACK
        (void)a;(void)b;
        while(r->created<2&&!r->error){int id=-1;unsigned i=r->created;
            ns_result rc=nt_managed_create(&r->sched,i?np_low:np_high,r,MYA_SYSTEM,(uint32_t)bytes,i,&id);
            if(rc==NS_AGAIN&&np_clock(r)<NP_LIMIT_US)return 500;
            if(rc!=NS_OK||id!=(int)i){np_fail(r,1);break;}r->created++;
        }
        a=r->sched.t[0].stack;b=r->sched.t[1].stack;
#else
        if(nt_create(&r->sched,np_high,r,a,bytes,0)!=0||nt_create(&r->sched,np_low,r,b,bytes,1)!=1)np_fail(r,1);
        else r->created=2;
#endif
#if MYY_PIE_PROBE
        if(h==1&&(!rp_sram(r,sizeof *r)||!a||!b||!rp_sram(a,bytes)||!rp_sram(b,bytes)||!rp_sram(np_x,sizeof np_x)||!rp_sram(np_y,sizeof np_y)||!rp_sram(np_z,sizeof np_z)))np_fail(r,1);
#endif
        (void)a;(void)b;
        r->phase=1;
        atomic_store_explicit(&np_ipi_active[h],1,memory_order_release);
        atomic_store_explicit(&np_started[h],1,memory_order_release);
    }
    if(r->phase==1&&!atomic_load_explicit(&np_started[h^1u],memory_order_acquire)&&np_clock(r)<NP_LIMIT_US)return 500;
    if(r->phase==1){
        if(!r->error&&nt_run_one(&r->sched)<0)np_fail(r,2);
        if(np_clock(r)>NP_LIMIT_US)np_fail(r,3);
        bool complete=r->sched.t[0].state==NT_DONE&&r->sched.t[1].state==NT_DONE;
        if(complete||r->error){
            atomic_store_explicit(&np_ipi_active[h],0,memory_order_release);
            r->guard=1;for(unsigned i=0;i<2;i++){nt_thread *t=&r->sched.t[i];r->peak[i]=(unsigned)nt_stack_peak(t);if(!nt_stack_ok(t))r->guard=0;}
            if(!r->guard)np_fail(r,4);
            if(!r->error&&(!r->high||!r->low||r->tx!=1||r->rx!=1||r->regs!=2||!r->sleep_ok||!r->timeout||r->forced<2||!r->blocks||!r->sleeps||r->exits!=2||!r->compute[0]||!r->compute[1]||!r->irq_ok||!r->irq_count_ok||!r->irq_queue_ok||atomic_load_explicit(&r->irq_resource_errors,memory_order_relaxed)))np_fail(r,9);
#if MYY_PIE_PROBE
            if(h==1&&!r->pie_ok)np_fail(r,8);
#endif
            uint32_t key=CSR_READ(mstatus);IRQ_OFF();idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);
            if(tickless_stop(h)&&tickless_qualify(h,&idle_hart[h]))r->restore=1;
            else {if(idle_hart[h].tick_state!=2)(void)tickless_restore(h,&idle_hart[h]);np_fail(r,3);}
            if(key&8u)IRQ_ON();
            r->phase=complete&&r->guard?3:2;
            if(r->phase==2)atomic_store_explicit(&np_done[h],1,memory_order_release);
        }
    }
    if(r->phase==3){
        while(r->reaped<2){
#if MYY_NATIVE_MANAGED_STACK
            ns_result rc=nt_managed_reap(&r->sched,r->reaped);
            if(rc==NS_AGAIN&&np_clock(r)<NP_LIMIT_US)return 500;
            if(rc!=NS_OK){np_fail(r,12);break;}
#else
            if(!nt_reap(&r->sched,r->reaped)){np_fail(r,12);break;}
#endif
            r->reaped++;
        }
        r->phase=2;atomic_store_explicit(&np_done[h],1,memory_order_release);
    }
    if(h==0&&!np_reported&&atomic_load_explicit(&np_done[0],memory_order_acquire)&&atomic_load_explicit(&np_done[1],memory_order_acquire)){
        np_reported=true;unsigned bad=0;
        for(unsigned i=0;i<2;i++){np_core *x=&np[i];unsigned tx=atomic_load_explicit(&np_ipi_tx[i],memory_order_relaxed),rx=atomic_load_explicit(&np_ipi_rx[i],memory_order_relaxed);
            unsigned ipi_ok=tx&&rx;bad|=x->error|!ipi_ok;
            esp_rom_printf("MYYK NATIVE PREEMPT CORE=%u RESULT=%s ERR=%u LAUNCH=%u FORCED=%u PARK=%u BLOCK=%u SLEEP_PARK=%u EXIT=%u TX=%u RX=%u REG=%u TIMEOUT=%u SLEEP=%u COMPUTE0=%u COMPUTE1=%u PIE_OK=%u IPI_TX=%u IPI_RX=%u GUARD=%u STACK0=%u STACK1=%u MIN_SLICE_US=%u MAX_SLICE_US=%u TIMER_RESTORE=%u IRQ_EVENT=%u LAUNCH_MAX_CYCLES=%u\n",i,x->error||!ipi_ok?"FAIL":"PASS",x->error,x->launches,x->forced,x->parks,x->blocks,x->sleeps,x->exits,x->tx,x->rx,x->regs,x->timeout,x->sleep_ok,x->compute[0],x->compute[1],x->pie_ok,tx,rx,x->guard,x->peak[0],x->peak[1],x->min_slice/MYY_IDLE_CPU_PER_US,x->max_slice/MYY_IDLE_CPU_PER_US,x->restore,x->irq_ok,x->launch_max);
            esp_rom_printf("MYYK NATIVE RESOURCE CORE=%u RESULT=%s MANAGED=%u CREATED=%u REAPED=%u IRQ_COUNT=%u IRQ_QUEUE=%u IRQ_FAIL=%u STACK_BYTES=%u\n",i,x->error?"FAIL":"PASS",(unsigned)MYY_NATIVE_MANAGED_STACK,x->created,x->reaped,x->irq_count_ok,x->irq_queue_ok,atomic_load_explicit(&x->irq_resource_errors,memory_order_relaxed), (unsigned)bytes);
        }
        esp_rom_printf("MYYK NATIVE PREEMPT SUITE RESULT=%s SCOPE=PINNED_POST_SUITE ROOT_BETWEEN_SLICES=1 PARK=TIMER_BOUNDARY IPI=DOORBELL ISR_API=LATCHED_EVENT_SPSC_COUNT_QUEUE WIFI=OFF\n",bad?"FAIL":"PASS");
        np_storage_ready=!bad;
        myy_mem_report(); /* core0, both roots have completed resource cleanup */
    }
    return r->phase==1||r->phase==3||r->phase==4?500u:0u;
}
/* Core0 publishes only the current 384k test window. Core1 runs a bounded
 * workload on its normal safe point, before the post-suite stack probes. */
#if MYY_NATIVE_AUDIO_CONCURRENT
void myy_native_audio_end(unsigned result,uint32_t completed){
    if(atomic_load_explicit(&np_audio_done,memory_order_acquire))return;
    unsigned old=atomic_load_explicit(&np_audio_window,memory_order_relaxed);
    if(old>>NP_AUDIO_END_SHIFT)return; /* first closure wins, until reboot */
    unsigned reason=result==2u?NP_AUDIO_EOF:result==4u?NP_AUDIO_CANCEL:NP_AUDIO_FAULT;
    if(completed>NP_AUDIO_COUNT_MASK){reason=NP_AUDIO_FAULT;completed=NP_AUDIO_COUNT_MASK;}
    atomic_store_explicit(&np_audio_window,(reason<<NP_AUDIO_END_SHIFT)|completed,memory_order_release);
}
void myy_native_audio_window(uint32_t progress){
    /* Active word is completed+1; zero is idle, not a successful EOF. */
    if(atomic_load_explicit(&np_audio_done,memory_order_acquire))return;
    unsigned old=atomic_load_explicit(&np_audio_window,memory_order_relaxed);
    if(old>>NP_AUDIO_END_SHIFT)return;
    if(!progress){if(old)myy_native_audio_end(3u,old-1u);return;}
    if(progress>NP_AUDIO_COUNT_MASK){myy_native_audio_end(3u,NP_AUDIO_COUNT_MASK);return;}
    if(progress!=old)atomic_store_explicit(&np_audio_window,progress,memory_order_release);
}
static void np_audio_worker(nt_sched *s,void *arg){np_core *r=arg;np_trace(r,5);while(!r->audio_stop&&!r->error&&(MYY_NATIVE_AUDIO_LONG||r->forced<64u))np_compute(s,r,0,1000);}
static void np_audio_capture(np_core *r,unsigned event,uint32_t stamp){
    unsigned end=event>>NP_AUDIO_END_SHIFT;
    unsigned completed=end?(event&NP_AUDIO_COUNT_MASK):event?event-1u:np_audio_last;
    if(completed<np_audio_last){np_audio_deferred=3u;r->audio_stop=1;return;}
    if(completed!=np_audio_last)np_audio_changed=stamp;
    np_audio_last=completed;
    if(end){np_audio_end_reason=end;r->audio_stop=1;if(end==NP_AUDIO_FAULT)np_audio_deferred=3u;}
    if(MYY_NATIVE_AUDIO_LONG&&completed>=NP_AUDIO_TARGET_BLOCK)r->audio_stop=1;
}
/* Core1 only: never hand a live or unreaped qualification stack to the post-suite. */
bool myy_native_audio_stack_available(void){return np_audio.phase==0||np_audio.sched.t[0].state==NT_FREE;}
uint32_t myy_native_audio_poll(void *stack,size_t bytes){
    if(hart()!=1||atomic_load_explicit(&np_audio_done,memory_order_acquire))return 0;
    np_core *r=&np_audio;unsigned event=atomic_load_explicit(&np_audio_window,memory_order_acquire);
    if(!r->phase&&!event)return 0;
    if(!r->phase){
        unsigned end=event>>NP_AUDIO_END_SHIFT;
        if(end){ /* A very short stream ended before Core1 ever ran. */
            np_audio_end_reason=end;np_audio_first=np_audio_last=event&NP_AUDIO_COUNT_MASK;
            if(end==NP_AUDIO_FAULT)np_fail(r,3);else np_audio_skip=1;
            r->phase=2;np_trace(r,r->error?10:12);atomic_store_explicit(&np_audio_done,1,memory_order_release);return 0;
        }
        np_audio_first=event-1u;np_audio_last=np_audio_first;r->h=1;r->start=CSR_READ(mcycle);np_audio_stamp=np_audio_changed=r->start;np_audio_elapsed=0;r->phase=1;np_trace(r,1);nt_init(&r->sched,np_clock,r);
#if MYY_PIE_PROBE
        if(!rp_sram(r,sizeof *r)||!rp_sram(stack,bytes)||!rp_sram(np_x,sizeof np_x)||!rp_sram(np_y,sizeof np_y)||!rp_sram(np_z,sizeof np_z))np_fail(r,1);
#endif
        if(!r->error&&(!nt_bind_async(&r->sched,&np_ops,r)||nt_create(&r->sched,np_audio_worker,r,stack,bytes,0)!=0))np_fail(r,1);
    }
    uint32_t stamp=CSR_READ(mcycle);np_audio_elapsed+=(uint32_t)(stamp-np_audio_stamp);np_audio_stamp=stamp;
    np_audio_capture(r,event,stamp);
    /* Preserve timeout/stall failures; defer their publication until the
     * worker can voluntarily exit and its caller-owned stack can be reaped. */
    if(!np_audio_end_reason&&((!MYY_NATIVE_AUDIO_LONG&&np_clock(r)>NP_LIMIT_US)||
       (MYY_NATIVE_AUDIO_LONG&&(np_audio_elapsed>65000000ull*MYY_IDLE_CPU_PER_US||(uint32_t)(stamp-np_audio_changed)>2000000u*MYY_IDLE_CPU_PER_US)))){
        np_audio_deferred=3u;r->audio_stop=1;
    }
    if(r->audio_stop&&++np_audio_stop_slices>4u)np_fail(r,4);
    if(!r->error&&nt_run_one(&r->sched)<0)np_fail(r,2);
    event=atomic_load_explicit(&np_audio_window,memory_order_acquire);np_audio_capture(r,event,CSR_READ(mcycle));
    bool complete=r->sched.t[0].state==NT_DONE;
    if(complete||r->error){nt_thread *t=&r->sched.t[0];r->guard=nt_stack_ok(t);r->peak[0]=(unsigned)nt_stack_peak(t);
        if(np_audio_deferred)np_fail(r,np_audio_deferred);
        bool target=MYY_NATIVE_AUDIO_LONG?(np_audio_last>=NP_AUDIO_TARGET_BLOCK&&np_audio_last-np_audio_first>=NP_AUDIO_MIN_DELTA):r->forced>=64u;
        bool worker_ok=r->forced>=64u&&r->compute[0]&&np_audio_last>np_audio_first&&
            (MYY_NATIVE_AUDIO_LONG||r->forced<=65u);
#if MYY_PIE_PROBE
        worker_ok=worker_ok&&r->pie_ok;
#endif
        if(!r->guard||!complete||!r->exits)np_fail(r,4);
        if(!r->error){
            if(np_audio_end_reason==NP_AUDIO_CANCEL||(!target&&np_audio_end_reason==NP_AUDIO_EOF))np_audio_skip=1;
            else if(!target||!worker_ok)np_fail(r,4);
        }
        if(complete){if(nt_reap(&r->sched,0))r->reaped=1;else np_fail(r,12);}
        r->phase=2;np_trace(r,r->error?10:np_audio_skip?12:11);atomic_store_explicit(&np_audio_done,1,memory_order_release);return 0;
    }
    return 2000u;
}
void myy_native_audio_report(bool terminal){
    if(np_audio_reported)return;
    if(!atomic_load_explicit(&np_audio_done,memory_order_acquire)){
        if(terminal&&!atomic_load_explicit(&np_audio_window,memory_order_acquire)){np_audio_diag();np_audio_reported=1;esp_rom_printf("MYYK NATIVE AUDIO CONCURRENT CORE=1 RESULT=FAIL ERR=11 REASON=NO_COMPLETED_WINDOW\n");}return;
    }
    np_audio_reported=1;np_core *r=&np_audio;
    const char *reason=r->error?"FAULT":np_audio_skip?(np_audio_end_reason==NP_AUDIO_CANCEL?"CANCEL":"SHORT_EOF"):"TARGET";
    esp_rom_printf("MYYK NATIVE AUDIO CONCURRENT CORE=1 RESULT=%s ERR=%u FORCED=%u LAUNCH=%u PIE_OK=%u COMPUTE=%u GUARD=%u STACK=%u PARK=%u DMA_FIRST=%u DMA_LAST=%u DMA_DELTA=%u SCOPE=%s CORE0_THREAD=OFF REASON=%s END=%u REAPED=%u\n",r->error?"FAIL":np_audio_skip?"SKIP":"PASS",r->error,r->forced,r->launches,r->pie_ok,r->compute[0],r->guard,r->peak[0],r->parks,np_audio_first,np_audio_last,np_audio_last>=np_audio_first?np_audio_last-np_audio_first:0,MYY_NATIVE_AUDIO_LONG?"384K_WINDOW_59S_TARGET":"384K_WINDOW_64_SLICES",reason,np_audio_end_reason,r->reaped);
}

#else
void myy_native_audio_window(uint32_t progress){(void)progress;}
void myy_native_audio_end(unsigned result,uint32_t completed){(void)result;(void)completed;}
bool myy_native_audio_stack_available(void){return true;}
uint32_t myy_native_audio_poll(void *stack,size_t bytes){(void)stack;(void)bytes;return 0;}
void myy_native_audio_report(bool terminal){(void)terminal;}
#endif

#endif
