/* Compile actual resident_preempt.inc with a fake timer/PIE bank. No S31
 * instruction is executed and interrupt timing/context restoration is mocked. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "idle_policy.h"
#include "resident_preempt.h"
#include "pie_context.h"
#define MYY_RESIDENT_PREEMPT_PROBE 1
#define MYY_RESIDENT_TICKLESS 1
#define MYY_PIE_PROBE 1
#define IRAM
#define TIMER_IRQ 18u
#define IPI_IRQ 19u
#define STACK_MARK 0xa5u
#define SYSTIMER_INT_ST_REG 1u
#define SYSTIMER_INT_CLR_REG 2u
#define SOC_DIRAM_DRAM_LOW ((uintptr_t)1)
#define SOC_DIRAM_DRAM_HIGH UINTPTR_MAX
static unsigned h,mie,mc,raw,line[48],pie_state;
static myy_pie_image bank;
static _Atomic unsigned idle_ready=1;
typedef struct {myy_idle_clock clock;unsigned qual,tick_state;bool tick_masked_ok;_Atomic unsigned tick_armed;} myy_idle_hart;
static myy_idle_hart idle_hart[2];
static unsigned hart(void){return h;}
static unsigned mask(unsigned n){return 1u<<n;}
static unsigned reg_read(unsigned r){assert(r==SYSTIMER_INT_ST_REG);return raw;}
static void reg_write(unsigned r,unsigned v){assert(r==SYSTIMER_INT_CLR_REG);raw&=~v;}
#define REG_READ(x) reg_read(x)
#define REG_WRITE(x,v) reg_write(x,v)
#define BARRIER() atomic_signal_fence(memory_order_seq_cst)
#define CSR_READ(x) CSR_READ_##x()
#define CSR_READ_mstatus() (mie?8u:0u)
#define CSR_READ_mcycle() (mc+=320u)
#define IRQ_OFF() do{mie=0;}while(0)
static void mock_irq_on(void);
#define IRQ_ON() mock_irq_on()
static void idle_line(unsigned irq,unsigned on){line[irq]=on;}
static bool tickless_program(unsigned n,unsigned us,bool periodic){assert(n==h&&((us==0&&periodic)||(us==1000&&!periodic)));return true;}
static bool tickless_stop(unsigned n){assert(n==h);return true;}
static bool tickless_qualify(unsigned n,myy_idle_hart *d){assert(n==h);d->tick_state=1;return true;}
static bool tickless_restore(unsigned n,myy_idle_hart *d){assert(n==h);d->tick_state=2;return false;}
static unsigned stack_used(const volatile uint8_t *p,unsigned n){unsigned i=0;while(i<n&&p[i]==STACK_MARK)i++;return n-i;}
#define esp_rom_printf printf
void myy_rp_worker0(void){}void myy_rp_worker1(void){}void myy_rp_ecall0(void){}void myy_rp_ecall1(void){}
unsigned myy_pie_state(void){assert(h==1);return pie_state;}
void myy_pie_enable(unsigned s){assert(h==1);pie_state=s;}
void myy_pie_save(myy_pie_image *p){assert(h==1&&pie_state);*p=bank;}
void myy_pie_load(const myy_pie_image *p){assert(h==1&&pie_state);bank=*p;}
#include "resident_preempt.inc"
#ifdef MYY_TEST_NATIVE_BACKEND
#define MYY_NATIVE_PREEMPT_PROBE 1
static _Atomic unsigned np_ipi_active[2],np_ipi_pending[2],np_ipi_tx[2],np_ipi_rx[2];
static unsigned doorbells;
static void ipi_send(unsigned n){assert(n<2);doorbells++;}
void nt_bootstrap(void){}
static void np_irq_notify(unsigned h);
static bool idle_dispatch(unsigned h,uint32_t cause){assert((cause&0xfffu)==IPI_IRQ);if(atomic_exchange(&np_ipi_pending[h],0)){atomic_fetch_add(&np_ipi_rx[h],1);np_irq_notify(h);}return true;}
#include "thread.h"
#include "memory_runtime.h"
static _Alignas(64) unsigned char mock_mem[65536];
static mya_arena mock_arena;static ns_lock mock_gate;
ns_result myy_mem_shared_take(myy_ram_region r,mya_owner o,uint32_t n,uint32_t align,mya_handle *handle,void **ptr){assert(r==MYY_RAM_INTERNAL);return ns_arena_take(&mock_gate,&mock_arena,o,n,align,handle,ptr);}
ns_result myy_mem_shared_put(myy_ram_region r,mya_handle handle){assert(r==MYY_RAM_INTERNAL);return ns_arena_put(&mock_gate,&mock_arena,handle);}
void myy_mem_report(void){}
unsigned nt_register_probe(nt_sched *s,unsigned n){(void)s;(void)n;return 1;}
void myy_pie_add4(const uint32_t *a,const uint32_t *b,uint32_t *c){for(unsigned i=0;i<4;i++)c[i]=a[i]+b[i];}
#include "native_preempt_runtime.inc"
/* Fake the two periodic IRQs at the same boundary as the hardware path.
 * Does not execute actual mret or worker instructions. */
static unsigned np_missing_first,np_close_during_slice;
static void mock_np_irq(void){
    static myy_s31_frame rf;
    np_core *r=np_active[h];assert(r&&r->armed&&mie);
    if(np_missing_first)return;
    rf.integer=(nk_frame){.status=0x80,.pad={0x80000000u|TIMER_IRQ,0}};
    mc+=320000;raw=mask(h);nk_frame *f=np_dispatch(h,&rf.integer);assert(f==r->frames[r->selected]);
    nt_thread *t=&r->sched.t[r->selected];
    if(r->audio_stop||(!MYY_NATIVE_AUDIO_LONG&&r->forced>=64))t->state=NT_DONE;
    else {r->compute[0]++;r->pie_ok++;myy_pie_enable(1);}
    if(np_close_during_slice){myy_native_audio_end(2u,7500u);np_close_during_slice=0;}
    mc+=320000;raw=mask(h);f->pad[0]=0x80000000u|TIMER_IRQ;
    assert(np_dispatch(h,f)==&rf.integer&&r->finished);
}
static void dummy(nt_sched *s,void *a){(void)s;(void)a;}
static void native_test(void){
    #if !MYY_NATIVE_MANAGED_STACK
    static _Alignas(16) unsigned char stk[2][4096];
#endif
    static myy_s31_frame root_frame;
    h=1;np_core *r=&np[1];r->h=1;nt_init(&r->sched,np_clock,r);
    assert(mya_init(&mock_arena,mock_mem,sizeof mock_mem));ns_lock_init(&mock_gate);assert(nt_irq_count_init(&r->irq_count,8)&&nt_irq_queue_init(&r->irq_queue,8));
    assert(nt_bind_async(&r->sched,&np_ops,r));
#if MYY_NATIVE_MANAGED_STACK
    int id=-1;assert(nt_bind_allocator(&r->sched,&np_allocator,0));
    assert(nt_managed_create(&r->sched,dummy,0,MYA_SYSTEM,4096,1,&id)==NS_OK&&id==0);
    assert(nt_managed_create(&r->sched,dummy,0,MYA_SYSTEM,4096,0,&id)==NS_OK&&id==1);
    assert(mock_arena.used==8192&&mock_arena.live==2);
#else
    assert(nt_create(&r->sched,dummy,0,stk[0],sizeof stk[0],1)==0);
    assert(nt_create(&r->sched,dummy,0,stk[1],sizeof stk[1],0)==1);
#endif
    pie_state=2;memset(&bank,0x11,sizeof bank);myy_pie_image original=bank;
    np_active[h]=r;
    for(unsigned i=0;i<2;i++){
        nt_thread *t=&r->sched.t[i];r->selected=i;r->root=0;r->armed=1;r->finished=0;r->sched.current=(int)i;t->state=NT_RUNNING;
        root_frame.integer.pad[0]=0x80000000u|TIMER_IRQ;root_frame.integer.status=0x80;
        nk_frame wrong=root_frame.integer;wrong.pad[0]=11;assert(!np_dispatch(h,&wrong)&&!r->root);
        raw=0;assert(np_dispatch(h,&root_frame.integer)==&root_frame.integer&&!r->root);
        raw=mask(h);nk_frame *f=np_dispatch(h,&root_frame.integer);assert(f==r->frames[i]&&np_frame_ok(t,f));
        assert(f->status&0x80);assert(pie_state==0);myy_pie_enable(1);memset(&bank,(int)(0x40+i),sizeof bank);
        f->pad[0]=0x80000000u|IPI_IRQ;assert(!np_dispatch(h,f)&&r->armed);
        f->pad[0]=0x80000000u|TIMER_IRQ;raw=0;assert(np_dispatch(h,f)==f&&r->armed);
        if(i)t->state=NT_BLOCKED;
        mc+=320000;raw=mask(h);assert(np_dispatch(h,f)==&root_frame.integer&&r->finished&&!r->armed);
        assert(t->state==(i?NT_BLOCKED:NT_READY)&&pie_state==2&&!memcmp(&bank,&original,sizeof bank));
    }
    assert(r->forced==1&&r->blocks==1&&r->parks==1);
    r->selected=0;r->root=0;r->armed=1;r->finished=0;r->sched.current=0;r->sched.t[0].state=NT_RUNNING;
    raw=mask(h);nk_frame *f=np_dispatch(h,&root_frame.integer);assert(pie_state==1&&bank.bytes[0]==0x40&&f==r->frames[0]);
    atomic_store(&np_ipi_active[h],1);atomic_store(&np_ipi_pending[h],1);
    f->pad[0]=0x80000000u|IPI_IRQ;assert(!np_dispatch(h,f)&&idle_dispatch(h,f->pad[0]));
    assert(r->armed&&atomic_load(&r->sched.irq_bits)==1&&atomic_load(&np_ipi_rx[h])==1);
    r->sched.t[0].state=NT_DONE;f->pad[0]=0x80000000u|TIMER_IRQ;mc+=320000;raw=mask(h);
    assert(np_dispatch(h,f)==&root_frame.integer&&r->exits==1);
    r->sched.current=-1;
#if MYY_NATIVE_MANAGED_STACK
    assert(nt_managed_reap(&r->sched,0)==NS_OK&&mock_arena.used==4096);
    r->sched.t[1].state=NT_DONE;assert(nt_managed_reap(&r->sched,1)==NS_OK&&mock_arena.used==0&&mock_arena.live==0);
#else
    assert(nt_reap(&r->sched,0));
#endif
    assert(!r->frames[0]&&!r->pie_state[0]);
    atomic_store(&np_ipi_active[0],1);np[0].h=0;np_notify(&np[0]);assert(doorbells==1&&atomic_load(&np_ipi_pending[0])&&atomic_load(&np_ipi_tx[1])==1);
    np_active[h]=0;assert(!r->error);puts("PASS timer-only full-frame dispatch: rejects ECALL, stale timer, preserves PIE, forced/blocked/done, IPI doorbell/IRQ event, slot reset");
}
static void reset_audio_test(void){
    memset(&np_audio,0,sizeof np_audio);atomic_store(&np_audio_done,0);atomic_store(&np_audio_window,0);
    np_audio_end_reason=np_audio_deferred=np_audio_skip=np_audio_stop_slices=np_audio_reported=0;
}
static void audio_test(void){
    static _Alignas(16) unsigned char astack[4096];
    h=1;mie=1;mc=0;raw=0;idle_hart[1].qual=1;idle_hart[1].tick_state=1;idle_hart[1].tick_masked_ok=true;
    atomic_store(&np_ipi_active[1],0);pie_state=2;
    assert(!myy_native_audio_poll(astack,sizeof astack)&&!np_audio.phase);
    unsigned count=0;
#if MYY_NATIVE_AUDIO_LONG
    mc=UINT32_MAX-1000000u; /* wrap repeatedly during extended qualification */
    for(unsigned progress=101;progress<=NP_AUDIO_TARGET_BLOCK+7;progress+=6){
        mc+=640000u;myy_native_audio_window(progress);count++;
        unsigned cap=myy_native_audio_poll(astack,sizeof astack);
        if(progress-1<NP_AUDIO_TARGET_BLOCK)assert(cap==2000);else {assert(!cap);break;}
    }
    assert(np_audio_last>=NP_AUDIO_TARGET_BLOCK&&np_audio_last-np_audio_first>=NP_AUDIO_MIN_DELTA&&np_audio_elapsed>UINT32_MAX);
#else
    for(unsigned n=0;n<65;n++){myy_native_audio_window(101+2*n);count++;unsigned cap=myy_native_audio_poll(astack,sizeof astack);if(n<64)assert(cap==2000);else assert(!cap);}
#endif
    assert(atomic_load(&np_audio_done)&&!np_audio.error&&np_audio.forced==count-1&&np_audio.exits==1&&np_audio.guard&&np_audio_last>np_audio_first&&np_audio.launches==count);
    assert(!np_active[1]&&!np_audio.armed&&mie==1&&pie_state==2&&atomic_load(&np_audio_stage)==11&&atomic_load(&np_audio_forced)==count-1);
    myy_native_audio_report(true);
    reset_audio_test();myy_native_audio_window(200);assert(myy_native_audio_poll(astack,sizeof astack)==2000);
    myy_native_audio_window(0);assert(!myy_native_audio_poll(astack,sizeof astack)&&np_audio.error&&atomic_load(&np_audio_done));
    assert(atomic_load(&np_audio_stage)==10);
    reset_audio_test();np_missing_first=1;myy_native_audio_window(300);
    assert(!myy_native_audio_poll(astack,sizeof astack)&&np_audio.error&&atomic_load(&np_audio_done)&&!np_active[1]&&!np_audio.armed&&mie==1&&atomic_load(&np_audio_stage)==10);
    np_missing_first=0;
#if MYY_NATIVE_AUDIO_LONG
    reset_audio_test();myy_native_audio_window(400);
    assert(myy_native_audio_poll(astack,sizeof astack)==2000);mc+=640000001u;
    assert(!myy_native_audio_poll(astack,sizeof astack)&&np_audio.error==3&&atomic_load(&np_audio_done));
#endif
    /* Explicit EOF vs cancel vs fault. Retain terminal event across subsequent
     * zero/next-stream publication; never fake the 59 s qualification. */
    for(unsigned mode=0;mode<3;mode++){
        reset_audio_test();myy_native_audio_window(51);assert(myy_native_audio_poll(astack,sizeof astack)==2000);
        assert(!myy_native_audio_stack_available());
        myy_native_audio_window(7499);assert(myy_native_audio_poll(astack,sizeof astack)==2000);
        unsigned reason=mode==0?2u:mode==1?4u:3u;
        myy_native_audio_end(reason,7500);myy_native_audio_window(0);myy_native_audio_window(5);
        assert(!myy_native_audio_poll(astack,sizeof astack)&&atomic_load(&np_audio_done));
        assert(np_audio_last==7500&&np_audio_first==50&&np_audio.exits==1&&np_audio.reaped==1&&np_audio.guard);
        assert(np_audio.sched.t[0].state==NT_FREE&&!np_audio.frames[0]&&myy_native_audio_stack_available());
        assert(!np_active[1]&&!np_audio.armed&&mie==1&&pie_state==2);
        assert(mode==2?np_audio.error==3:(!np_audio.error&&np_audio_skip));
        myy_native_audio_report(false);
    }
    reset_audio_test();myy_native_audio_end(2,1);assert(!myy_native_audio_poll(astack,sizeof astack)&&np_audio_skip&&!np_audio.error&&!np_audio.launches&&myy_native_audio_stack_available());
    reset_audio_test();myy_native_audio_window(51);np_close_during_slice=1;
    assert(myy_native_audio_poll(astack,sizeof astack)==2000);assert(!myy_native_audio_stack_available());
    assert(!myy_native_audio_poll(astack,sizeof astack)&&np_audio_skip&&!np_audio.error&&np_audio.reaped==1);
    puts("PASS explicit short EOF/cancel/fault, no observed window, close during IRQ slice, terminal latch and worker reap");
    puts("PASS Core1 audio-window actual poll/run mock: short/extended simulated timer slices, advancing DMA publication, root restore, unknown-window rejection and missing first IRQ timeout");
}

#endif
static unsigned fault;
static nk_frame root;
static void mock_irq_on(void){
    mie=1;
#ifdef MYY_TEST_NATIVE_BACKEND
    if(np_active[h]&&np_active[h]->armed){mock_np_irq();return;}
#endif
    if(!rp[h].armed)return;
    rp_core *r=&rp[h];root=(nk_frame){.status=0x80,.pad={0x80000000u|TIMER_IRQ,0}};
    /* An IPI is not a thread switch; a stale timer cannot launch. */
    nk_frame other={.pad={0x80000000u|IPI_IRQ,0}};assert(!rp_dispatch(h,&other));
    assert(rp_dispatch(h,&root)==&root&&!r->s.root);
    if(fault==3)return; /* no initial timer -> foreground timeout */
    mc+=320000;raw=mask(h);nk_frame *f=rp_dispatch(h,&root);assert(f==r->s.task[0]);
    for(unsigned n=0;n<8;n++){
        unsigned id=r->s.current;assert(id==n%2);r->w[id].loops++;
        if(fault==1&&n==2){assert(h==1);bank.bytes[0]^=1;}
        if(fault==2&&n==1){r->w[id].error=3;f->pc=(uint32_t)(uintptr_t)(id?myy_rp_ecall1:myy_rp_ecall0);f->pad[0]=11;}
        else {f->pad[0]=0x80000000u|TIMER_IRQ;raw=mask(h);}
        mc+=320000;f=rp_dispatch(h,f);
        if(f==&root)break;
    }
    assert(f==&root&&r->finished&&!r->armed&&!line[TIMER_IRQ]);
}
static _Alignas(16) unsigned char stacks[2][4096];
int main(void){
    for(unsigned f=0;f<4;f++){
        fault=f;h=f==0?0:1;memset(&rp[h],0,sizeof(rp[h]));memset(&rp_pie,0,sizeof(rp_pie));
        memset(&idle_hart[h],0,sizeof(idle_hart[h]));idle_hart[h].qual=1;idle_hart[h].tick_state=1;idle_hart[h].tick_masked_ok=true;
        pie_state=2;memset(&bank,0x53,sizeof bank);myy_pie_image expected=bank;mc=0;mie=0;raw=0;
        myy_resident_preempt_probe(h,stacks[0],stacks[1],4096);
        assert(rp[h].phase==2&&rp[h].restore_ok&&mie==0);
        if(!f)assert(!rp[h].error&&rp[h].s.slices==8);
        else assert(rp[h].error);
        if(h==1)assert(pie_state==2&&!memcmp(&bank,&expected,sizeof bank));
    }
    /* Also prove successful Core1 PIE save/restore path. */
    h=1;fault=0;memset(&rp[h],0,sizeof(rp[h]));memset(&rp_pie,0,sizeof(rp_pie));mc=0;raw=0;mie=1;
    myy_pie_image expected=bank;myy_resident_preempt_probe(h,stacks[0],stacks[1],4096);
    assert(!rp[h].error&&rp_pie.checks==8&&rp_pie.distinct==63&&pie_state==2&&!memcmp(&bank,&expected,sizeof bank)&&mie==1);
#ifdef MYY_TEST_NATIVE_BACKEND
    native_test();audio_test();
#endif
    puts("PASS resident preempt actual dispatch mock: timer A/B/root, PIE bank, stale timer, corruption, escape and initial IRQ timeout");
}
