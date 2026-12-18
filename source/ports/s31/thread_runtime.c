#include "thread_runtime.h"
#include "thread.h"
#ifndef MYY_PIE_PROBE
#define MYY_PIE_PROBE 0
#endif
#if MYY_PIE_PROBE
#include "pie_runtime.h"
#endif
#ifndef MYY_THREAD_PROBE
#define MYY_THREAD_PROBE 1
#endif
#ifndef MYY_RESIDENT_PREEMPT_PROBE
#define MYY_RESIDENT_PREEMPT_PROBE 0
#endif
#if MYY_THREAD_PROBE
#if MYY_RESIDENT_PREEMPT_PROBE
extern void myy_resident_preempt_probe(unsigned,void *,void *,size_t);
extern void myy_resident_preempt_report(void);
#endif
#ifndef MYY_NATIVE_PREEMPT_PROBE
#define MYY_NATIVE_PREEMPT_PROBE 0
#endif
#if MYY_NATIVE_PREEMPT_PROBE
extern uint32_t myy_native_preempt_poll(unsigned,void *,void *,size_t);
extern void myy_native_audio_window(uint32_t),myy_native_audio_report(bool);
extern uint32_t myy_native_audio_poll(void *,size_t);
extern void myy_native_audio_end(unsigned,uint32_t);
extern bool myy_native_audio_stack_available(void);
#endif
#define ROUNDS 32u
#define WAIT_US 2000000u
#ifdef NT_HOST
/* Host libc ucontext needs more stack; target remains 4 KiB. */
#define PROBE_STACK 32768u
extern unsigned nt_register_probe(nt_sched *,unsigned);
#else
#define PROBE_STACK NT_MIN_STACK
#endif
extern uint32_t myy_s31_wall_cycles(void);
extern int esp_rom_printf(const char *,...);
typedef struct {nt_sched sched; uint32_t last; uint64_t elapsed; unsigned h,phase,error,tx,rx,regs,timeout,sleep,mutex,guard,peak[2],runs; uint64_t started;} probe_core;
static probe_core c[2];
static _Alignas(16) unsigned char stacks[2][2][PROBE_STACK];
void myy_thread_audio_window(uint32_t progress){
#if MYY_NATIVE_PREEMPT_PROBE
    myy_native_audio_window(progress);
    if(!progress)myy_native_audio_report(false); /* report even if audio suite later fails */
#else
    (void)progress;
#endif
}
void myy_thread_audio_end(unsigned result,uint32_t completed){
#if MYY_NATIVE_PREEMPT_PROBE
    myy_native_audio_end(result,completed);
#else
    (void)result;(void)completed;
#endif
}
uint32_t myy_thread_audio_poll(void){
#if MYY_NATIVE_PREEMPT_PROBE
    return myy_native_audio_poll(stacks[1][0],sizeof(stacks[1][0]));
#else
    return 0;
#endif
}
static ns_queue q[2];static uint32_t data[2][2];static ns_sem ack[2],empty[2];static ns_event event[2];static ns_mutex lock[2];
static _Atomic unsigned go,done[2];static bool reported;
static uint64_t clock_us(void *p){probe_core *a=p;uint32_t n=myy_s31_wall_cycles();a->elapsed+=(uint32_t)(n-a->last);a->last=n;return a->elapsed/320u;}
static void fail(probe_core *a,unsigned code){if(!a->error)a->error=code;}
static void sender(nt_sched *s,void *p){probe_core *a=p;unsigned h=a->h,peer=h^1u;
    if(ns_mutex_take(&lock[h],1)!=NS_OK){fail(a,13);return;}
    if(!nt_register_probe(s,100u+h)){fail(a,1);return;}a->regs++;
    if(ns_mutex_put(&lock[h],1)!=NS_OK){fail(a,13);return;}nt_notify(s);
    for(unsigned i=1;i<=ROUNDS;i++){uint32_t v=(h<<16)|i;if(nt_queue_send(s,&q[peer],&v,false,WAIT_US)!=NT_OK){fail(a,2);return;}nt_notify(&c[peer].sched);a->tx++;if(nt_sem_wait(s,&ack[h],WAIT_US)!=NT_OK){fail(a,3);return;}}
    while(ns_event_set(&event[peer],1)==NS_AGAIN){if(!nt_yield(s))return;}nt_notify(&c[peer].sched);
    uint64_t before=clock_us(a);if(!nt_sleep(s,2000)||clock_us(a)-before<2000){fail(a,4);return;}a->sleep++;
}
static void receiver(nt_sched *s,void *p){probe_core *a=p;unsigned h=a->h,peer=h^1u;
    if(nt_mutex_wait(s,&lock[h],2,WAIT_US)!=NT_OK||ns_mutex_put(&lock[h],2)!=NS_OK){fail(a,13);return;}a->mutex++;
    if(!nt_register_probe(s,201u+h)){fail(a,1);return;}a->regs++;
    for(unsigned i=1;i<=ROUNDS;i++){uint32_t v=0;if(nt_queue_recv(s,&q[h],&v,WAIT_US)!=NT_OK||v!=((peer<<16)|i)){fail(a,5);return;}a->rx++;while(ns_sem_give(&ack[peer])==NS_AGAIN){if(!nt_yield(s))return;}nt_notify(&c[peer].sched);}
    uint32_t observed=0;if(nt_event_wait(s,&event[h],1,true,true,&observed,WAIT_US)!=NT_OK||observed!=1){fail(a,6);return;}
    uint64_t before=clock_us(a);if(nt_sem_wait(s,&empty[h],3000)!=NT_TIMEOUT||clock_us(a)-before<3000){fail(a,7);return;}a->timeout++;
}
static void init_all(void){for(unsigned h=0;h<2;h++){c[h].h=h;nt_init(&c[h].sched,clock_us,&c[h]);(void)ns_queue_init(&q[h],data[h],sizeof(data[h]),2,sizeof(uint32_t));(void)ns_sem_init(&ack[h],1,0);(void)ns_sem_init(&empty[h],1,0);ns_event_init(&event[h]);ns_mutex_init(&lock[h],false);}atomic_store_explicit(&go,1,memory_order_release);}
static void report(void){if(reported||!atomic_load_explicit(&done[0],memory_order_acquire)||!atomic_load_explicit(&done[1],memory_order_acquire))return;reported=true;for(unsigned h=0;h<2;h++){probe_core *a=&c[h];esp_rom_printf("MYYK THREAD CORE=%u RESULT=%s ERR=%u TX=%u RX=%u REG=%u SLEEP=%u TIMEOUT=%u MUTEX=%u RUNS=%u GUARD=%u STACK0=%u STACK1=%u LIMIT=%u SCOPE=RESIDENT_COOPERATIVE\n",h,a->error?"FAIL":"PASS",a->error,a->tx,a->rx,a->regs,a->sleep,a->timeout,a->mutex,a->runs,a->guard,a->peak[0],a->peak[1],PROBE_STACK);}esp_rom_printf("MYYK THREAD SUITE RESULT=%s PREEMPT=OFF SIMD=UNQUALIFIED WAKE=NOTIFY_POLL WIFI=OFF\n",c[0].error||c[1].error?"FAIL":"PASS");}
uint32_t myy_thread_poll(unsigned h,bool start){if(h>1)return 0;if(h==0&&start&&!atomic_load_explicit(&go,memory_order_relaxed))init_all();if(!atomic_load_explicit(&go,memory_order_acquire))return 0;
#if MYY_NATIVE_PREEMPT_PROBE
    if(h==1&&!myy_native_audio_stack_available())return 0;
#endif
    probe_core *a=&c[h];
    if(!a->phase){a->last=myy_s31_wall_cycles();a->started=clock_us(a);int x=nt_create(&a->sched,sender,a,stacks[h][0],sizeof(stacks[h][0]),1),y=nt_create(&a->sched,receiver,a,stacks[h][1],sizeof(stacks[h][1]),1);if(x!=0||y!=1)fail(a,8);a->phase=1;}
    if(a->phase==1){int r=a->error?-1:nt_run_one(&a->sched);if(r<0)fail(a,9);if(clock_us(a)-a->started>8000000u)fail(a,10);bool complete=a->sched.t[0].state==NT_DONE&&a->sched.t[1].state==NT_DONE;if(complete||a->error){a->guard=1;for(unsigned i=0;i<2;i++){nt_thread *t=&a->sched.t[i];a->peak[i]=(unsigned)nt_stack_peak(t);a->runs+=t->runs;if(!nt_stack_ok(t)){a->guard=0;fail(a,11);}if(complete)(void)nt_reap(&a->sched,i);}if(complete&&(a->tx!=ROUNDS||a->rx!=ROUNDS||a->regs!=2||a->sleep!=1||a->timeout!=1||a->mutex!=1))fail(a,12);a->phase=2;atomic_store_explicit(&done[h],1,memory_order_release);}}
    if(h==0)report();
#if MYY_NATIVE_PREEMPT_PROBE
    if(h==0)myy_native_audio_report(atomic_load_explicit(&done[1],memory_order_acquire)!=0);
#endif
#if MYY_PIE_PROBE
    if(atomic_load_explicit(&done[0],memory_order_acquire)&&atomic_load_explicit(&done[1],memory_order_acquire)&&!c[0].error&&!c[1].error){
        if(h==1){uint32_t cap=myy_pie_poll(&a->sched,stacks[1][0],stacks[1][1],sizeof(stacks[1][0]));if(cap)return cap;}
        else myy_pie_report();
    }
#endif
#if MYY_RESIDENT_PREEMPT_PROBE
    if(atomic_load_explicit(&done[0],memory_order_acquire)&&atomic_load_explicit(&done[1],memory_order_acquire)&&!c[0].error&&!c[1].error
#if MYY_PIE_PROBE
        &&myy_pie_result()==1
#endif
    ){
        myy_resident_preempt_probe(h,stacks[h][0],stacks[h][1],sizeof(stacks[h][0]));
        if(h==0)myy_resident_preempt_report();
#if MYY_NATIVE_PREEMPT_PROBE
        uint32_t native_cap=myy_native_preempt_poll(h,stacks[h][0],stacks[h][1],sizeof(stacks[h][0]));if(native_cap)return native_cap;
#endif
    }
#endif
    if(a->phase!=1)return 0;
    uint64_t due=nt_next(&a->sched),n=clock_us(a);
    return due<=n?500u:due-n<1000u?(uint32_t)(due-n):1000u;
}
#else
void myy_thread_audio_window(uint32_t progress){(void)progress;}
void myy_thread_audio_end(unsigned result,uint32_t completed){(void)result;(void)completed;}
uint32_t myy_thread_audio_poll(void){return 0;}
uint32_t myy_thread_poll(unsigned h,bool start){(void)h;(void)start;return 0;}
#endif
