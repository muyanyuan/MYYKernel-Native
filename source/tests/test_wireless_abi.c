#include "wireless_abi.h"
#include <assert.h>
#include <stdio.h>
static _Alignas(64) unsigned char arena_buf[65536];
static mya_arena arena;
static ns_lock gate;
static nt_sched sched;
static wa_ctx ctx;
static uint64_t now;
static unsigned done;
static wa_handle sem,queue,mutex;
static uint64_t clock_us(void *p){(void)p;return now;}
static ns_result take(void *p,mya_owner o,uint32_t n,uint32_t a,mya_handle *h,void **v){(void)p;return ns_arena_take(&gate,&arena,o,n,a,h,v);}
static ns_result put(void *p,mya_handle h){(void)p;return ns_arena_put(&gate,&arena,h);}
static const nt_stack_allocator ops={take,put};
static void consumer(nt_sched *s,void *p){(void)s;(void)p;uint32_t v=0;assert(wa_sem_take(&ctx,sem,10)==NT_OK);assert(wa_queue_recv(&ctx,queue,&v,10)==NT_OK&&v==123);assert(wa_mutex_lock(&ctx,mutex,10)==NT_OK);assert(wa_mutex_unlock(&ctx,mutex)==NS_OK);assert(wa_sem_take(&ctx,sem,2)==NT_TIMEOUT);done|=1;}
static void producer(nt_sched *s,void *p){(void)p;uint32_t v=123;assert(wa_mutex_lock(&ctx,mutex,0)==NT_OK);assert(wa_queue_send(&ctx,queue,&v,false,0)==NT_OK);assert(wa_sem_give(&ctx,sem)==NS_OK);assert(nt_sleep(s,1000));assert(wa_mutex_unlock(&ctx,mutex)==NS_OK);done|=2;}
int main(void){assert(mya_init(&arena,arena_buf,sizeof arena_buf));assert(mya_set_quota(&arena,MYA_NETWORK,32768));ns_lock_init(&gate);nt_init(&sched,clock_us,0);assert(nt_bind_allocator(&sched,&ops,0));wa_init(&ctx,&sched,&ops,0);
for(unsigned i=0;i<100;i++)assert(wa_selftest(&ctx)==0);
assert(!arena.live&&!arena.used);assert(wa_ticks_us(0xfffffffeu)==4294967294000ull);assert(wa_ms_ticks(UINT32_MAX)==UINT32_MAX-1);assert(!wa_queue_create(&ctx,64,256));assert(!wa_sem_create(&ctx,0,0));
wa_handle h[WA_SLOTS];for(unsigned i=0;i<WA_SLOTS;i++)assert((h[i]=wa_sem_create(&ctx,1,0)));assert(!wa_sem_create(&ctx,1,0));for(unsigned i=0;i<WA_SLOTS;i++)assert(wa_delete(&ctx,h[i])==NS_OK);
sem=wa_sem_create(&ctx,1,0);queue=wa_queue_create(&ctx,2,4);mutex=wa_mutex_create(&ctx,false);assert(sem&&queue&&mutex);
int a,b;assert(wa_task_create(&ctx,consumer,0,8192,10,&a)==NS_OK);assert(wa_task_create(&ctx,producer,0,8192,5,&b)==NS_OK);assert(wa_delete(&ctx,sem)==NS_INVALID);assert(wa_sem_take(&ctx,h[0],0)==NT_INVALID);assert(wa_sem_take(&ctx,sem,10)==NT_INVALID);
for(unsigned i=0;i<100&&done!=3;i++){int r=nt_run_one(&sched);assert(r>=0);if(!r)now=nt_next(&sched);}
assert(done==3);assert(wa_task_reap(&ctx,a)==NS_OK);assert(wa_task_reap(&ctx,b)==NS_OK);assert(wa_delete(&ctx,sem)==NS_OK);assert(wa_delete(&ctx,queue)==NS_OK);assert(wa_delete(&ctx,mutex)==NS_OK);
void *p=wa_alloc(&ctx,32768,true);assert(p);assert(!wa_alloc(&ctx,1,false));assert(wa_free(&ctx,(char*)p+1)==NS_INVALID);assert(wa_free(&ctx,p)==NS_OK);assert(wa_free(&ctx,p)==NS_INVALID);assert(!arena.live&&!arena.used);puts("PASS wireless resource bridge: 100 root smoke cycles, stale handles, capacity/quota, real stackful blocking and priority, full reclaim");}
