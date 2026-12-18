/* Actual generic nt API with a host stack-switch substitute for the port.
 * This verifies scheduler hooks and resource guards, not hardware preemption. */
#include "thread.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint64_t now;unsigned guards,depth,notifies,resets,runs,parks;ns_sem sem,empty;unsigned high,low,finished;} model;
static uint64_t clk(void *a){return ((model*)a)->now;}
static uintptr_t enter(void *a){model *m=a;unsigned old=m->depth++;m->guards++;return old;}
static void leave(void *a,uintptr_t key){model *m=a;assert(m->depth==key+1);m->depth=(unsigned)key;}
static void reset(void *a,unsigned id){(void)id;((model*)a)->resets++;}
static void notify(void *a){((model*)a)->notifies++;}
static int run(nt_sched *s,unsigned i,void *a){model *m=a;assert(!m->depth&&s->current==(int)i);m->runs++;return swapcontext(&s->root,&s->t[i].ctx);}
static bool park(nt_sched *s,nt_state state,uint64_t due,uint64_t retry,uint32_t seen,void *a){model *m=a;assert(!m->depth);m->parks++;nt_thread *t=&s->t[s->current];t->due=due;t->retry=retry;t->seen=seen;t->state=state;assert(!swapcontext(&t->ctx,&s->root));return t->state==NT_RUNNING;}
static const nt_async_ops ops={.run=run,.park=park,.notify=notify,.enter=enter,.leave=leave,.reset=reset,.retry_us=10000};
static void high(nt_sched *s,void *a){model *m=a;assert(!m->low);m->high++;assert(nt_sem_wait(s,&m->sem,50000)==NT_OK);assert(m->low==1);assert(nt_sleep(s,2000));assert(nt_sem_wait(s,&m->empty,3000)==NT_TIMEOUT);m->finished++;}
static void low(nt_sched *s,void *a){model *m=a;assert(m->high==1);m->low++;assert(ns_sem_give(&m->sem)==NS_OK);nt_notify(s);assert(nt_yield(s));assert(m->high==1);m->finished++;}
static void irq_waiter(nt_sched *s,void *a){model *m=a;uint32_t bits=0;assert(nt_irq_wait(s,&bits,20000)==NT_OK&&bits==5u);assert(nt_irq_wait(s,&bits,1000)==NT_TIMEOUT&&bits==0);m->finished++;}
static _Alignas(16) unsigned char stack[2][32768];
int main(void){model m={0};nt_sched s;nt_init(&s,clk,&m);assert(ns_sem_init(&m.sem,1,0)&&ns_sem_init(&m.empty,1,0));assert(nt_bind_async(&s,&ops,&m));assert(nt_create(&s,low,&m,stack[0],sizeof stack[0],1)==0);assert(nt_create(&s,high,&m,stack[1],sizeof stack[1],0)==1);assert(!nt_bind_async(&s,&ops,&m));
    assert(nt_run_one(&s)==1&&s.t[1].state==NT_BLOCKED&&s.t[1].retry==10000);
    m.now=3000;assert(nt_run_one(&s)==1&&m.low==1);
    assert(nt_run_one(&s)==1&&s.t[1].state==NT_SLEEP);
    assert(nt_run_one(&s)==1&&s.t[0].state==NT_DONE);
    assert(nt_run_one(&s)==0);m.now=5000;assert(nt_run_one(&s)==1&&s.t[1].state==NT_BLOCKED);
    m.now=7999;assert(nt_run_one(&s)==0);m.now=8000;assert(nt_run_one(&s)==1&&s.t[1].state==NT_DONE);
    assert(m.finished==2&&m.notifies==1&&m.guards&&m.depth==0&&m.runs==6&&m.parks==6);
    assert(nt_reap(&s,0)&&nt_reap(&s,1)&&m.resets==4);
    assert(nt_create(&s,low,&m,stack[0],sizeof stack[0],1)==0&&m.resets==5);
    nt_sched irq;model im={0};nt_init(&irq,clk,&im);assert(nt_bind_async(&irq,&ops,&im));assert(nt_create(&irq,irq_waiter,&im,stack[1],sizeof stack[1],0)==0);
    assert(nt_run_one(&irq)==1&&irq.t[0].state==NT_BLOCKED);nt_irq_post(&irq,1);nt_irq_post(&irq,4);nt_irq_post(&irq,1);
    assert(im.notifies==0&&atomic_load(&irq.irq_bits)==5);assert(nt_run_one(&irq)==1&&irq.t[0].state==NT_BLOCKED);assert(!atomic_load(&irq.irq_bits));
    im.now=1000;assert(nt_run_one(&irq)==1&&irq.t[0].state==NT_DONE&&im.finished==1);
    puts("PASS ISR event latch: coalescing, blocked wake, consume, timeout, no port hook");
    puts("PASS generic async hooks: stackful wait, priority, 10ms retry, notification, sleep/timeout, guards and slot reuse (host ucontext substitute)");
}
