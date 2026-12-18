/* Host ucontext execution, arena leases and concurrent SPSC producer. */
#include "thread.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
static _Alignas(64) unsigned char mem[131072];
typedef struct {mya_arena a;ns_lock gate;unsigned fail_release;bool invalid_pointer;} pool;
static pool p;
static ns_result take(void *arg,mya_owner o,uint32_t n,uint32_t align,mya_handle *h,void **ptr){pool *x=arg;ns_result r=ns_arena_take(&x->gate,&x->a,o,n,align,h,ptr);if(r==NS_OK&&x->invalid_pointer)*ptr=(unsigned char*)*ptr+1;return r;}
static ns_result put(void *arg,mya_handle h){pool *x=arg;if(x->fail_release){x->fail_release--;return NS_AGAIN;}return ns_arena_put(&x->gate,&x->a,h);}
static const nt_stack_allocator allocator={take,put};
static uint64_t clk(void *arg){return *(uint64_t*)arg;}
static void entry(nt_sched *s,void *arg){unsigned *n=arg;(*n)++;assert(nt_yield(s));(*n)++;}
static void resources(void){
    uint64_t now=0;nt_sched s;unsigned n=0;int id=-1,other=-1;nt_init(&s,clk,&now);assert(nt_bind_allocator(&s,&allocator,&p));
    assert(mya_init(&p.a,mem,sizeof mem));ns_lock_init(&p.gate);assert(mya_set_quota(&p.a,MYA_APP,32768));
    assert(ns_lock_try(&p.gate));assert(nt_managed_create(&s,entry,&n,MYA_APP,32768,1,&id)==NS_AGAIN&&id==-1);ns_lock_release(&p.gate);
    assert(nt_managed_create(&s,entry,&n,MYA_APP,32768,1,&id)==NS_OK&&id==0);
    mya_handle old=s.t[id].lease;assert(p.a.used==32768&&p.a.live==1);
    assert(nt_managed_create(&s,entry,&n,MYA_APP,32768,1,&other)==NS_INVALID&&other==-1);
    assert(nt_managed_create(&s,entry,&n,MYA_SYSTEM,32768,1,&other)==NS_OK&&other==1);
    assert(nt_managed_reap(&s,id)==NS_INVALID&&p.a.used==65536);
    while(nt_run_one(&s)>0){}assert(n==4&&s.t[id].state==NT_DONE&&s.t[other].state==NT_DONE);
    assert(!nt_reap(&s,id));p.fail_release=1;
    assert(nt_managed_reap(&s,id)==NS_AGAIN&&s.t[id].detached&&p.a.used==65536);
    assert(nt_managed_reap(&s,id)==NS_OK&&nt_managed_reap(&s,other)==NS_OK&&p.a.used==0&&p.a.live==0);
    assert(!mya_ptr(&p.a,old));assert(nt_managed_create(&s,entry,&n,MYA_SYSTEM,32768,1,&id)==NS_OK&&id==0);
    assert(s.t[id].lease.generation!=old.generation);while(nt_run_one(&s)>0){}assert(nt_managed_reap(&s,id)==NS_OK);
    p.invalid_pointer=true;p.fail_release=1;
    assert(nt_managed_create(&s,entry,&n,MYA_SYSTEM,32768,1,&id)==NS_INVALID&&id==0&&s.t[id].detached&&p.a.live==1);
    assert(nt_managed_reap(&s,id)==NS_OK&&p.a.live==0);p.invalid_pointer=false;
    assert(nt_managed_create(&s,entry,&n,MYA_SYSTEM,32768,1,&id)==NS_OK);
    while(nt_run_one(&s)>0){}s.t[id].stack[0]=0;
    assert(nt_managed_reap(&s,id)==NS_INVALID&&s.t[id].state==NT_FAULT&&s.fault&&p.a.live==1);
    puts("PASS managed stack leases: quota, allocate/release contention, DONE-only release, generation reuse, failed-create rollback and guard quarantine");
}
#define N 20000u
static nt_sched irq;static nt_irq_queue q;static nt_irq_count c;static uint64_t now;
static _Alignas(16) unsigned char stk[32768];
static void consume(nt_sched *s,void *arg){(void)arg;uint32_t v;
    for(unsigned i=0;i<8;i++){assert(nt_irq_count_wait(s,&c,0)==NT_OK);assert(nt_irq_queue_wait(s,&q,&v,0)==NT_OK&&v==i);}
    assert(nt_irq_count_wait(s,&c,0)==NT_TIMEOUT&&nt_irq_queue_wait(s,&q,&v,0)==NT_TIMEOUT);
    for(unsigned i=0;i<N;i++){assert(nt_irq_count_wait(s,&c,NT_FOREVER)==NT_OK);assert(nt_irq_queue_wait(s,&q,&v,NT_FOREVER)==NT_OK&&v==(i^0x5a5a0000u));}
}
static void *produce(void *arg){(void)arg;for(unsigned i=0;i<N;i++){while(nt_irq_count_post(&irq,&c)==NS_AGAIN)sched_yield();while(nt_irq_queue_post(&irq,&q,i^0x5a5a0000u)==NS_AGAIN)sched_yield();}return 0;}
int main(void){resources();nt_init(&irq,clk,&now);assert(nt_irq_count_init(&c,8)&&nt_irq_queue_init(&q,8));
    assert(!nt_irq_queue_init(&q,3));atomic_store(&c.wr,UINT32_MAX-4);atomic_store(&c.rd,UINT32_MAX-4);atomic_store(&q.index.wr,UINT32_MAX-4);atomic_store(&q.index.rd,UINT32_MAX-4);
    for(unsigned i=0;i<8;i++){assert(nt_irq_count_post(&irq,&c)==NS_OK);assert(nt_irq_queue_post(&irq,&q,i)==NS_OK);}
    assert(nt_irq_count_post(&irq,&c)==NS_AGAIN&&nt_irq_queue_post(&irq,&q,99)==NS_AGAIN);
    assert(nt_create(&irq,consume,0,stk,sizeof stk,0)==0);assert(nt_run_one(&irq)==1&&irq.t[0].state==NT_BLOCKED);
    pthread_t t;assert(!pthread_create(&t,0,produce,0));for(unsigned i=0;irq.t[0].state!=NT_DONE;i++){assert(i<10000000u);assert(nt_run_one(&irq)>=0);now+=1;sched_yield();}
    assert(!pthread_join(t,0));assert(atomic_load(&c.wr)==atomic_load(&c.rd)&&atomic_load(&q.index.wr)==atomic_load(&q.index.rd));assert(nt_reap(&irq,0));
    puts("PASS IRQ SPSC count + queue: full rejection, counter wrap, timeout, blocked wake and 20000 ordered cross-thread publications each");return 0;
}
