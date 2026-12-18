#include "wireless_abi.h"
#include <assert.h>
#include <stdio.h>
static _Alignas(64) unsigned char arena_buf[65536];
static mya_arena arena;
static ns_lock gate;
static nt_sched sched;
static wa_ctx ctx;
static uint64_t now;
static unsigned failed_put,done,callbacks;
static wa_handle event,timer;
static uint64_t clock_us(void *p){return *(uint64_t*)p;}
static ns_result take(void *p,mya_owner o,uint32_t n,uint32_t a,mya_handle *h,void **v){(void)p;return ns_arena_take(&gate,&arena,o,n,a,h,v);}
static ns_result put(void *p,mya_handle h){(void)p;if(failed_put){failed_put--;return NS_AGAIN;}return ns_arena_put(&gate,&arena,h);}
static const nt_stack_allocator ops={take,put};
static void waiter(nt_sched *s,void *p){(void)s;uint32_t n=0;unsigned i=(unsigned)(uintptr_t)p;assert(wa_event_wait(&ctx,event,i?3:1,i!=0,true,10,&n)==NT_OK&&n==7);done|=1u<<i;assert(wa_event_wait(&ctx,event,8,false,false,2,&n)==NT_TIMEOUT&&n==4);done|=4u<<i;}
static void callback(void *p){(void)p;callbacks++;assert(wa_timer_poll(&ctx)==-1);if(callbacks==2)assert(wa_timer_disarm(&ctx,timer)==NS_OK);}
int main(void){assert(mya_init(&arena,arena_buf,sizeof arena_buf));assert(mya_set_quota(&arena,MYA_NETWORK,32768));ns_lock_init(&gate);nt_init(&sched,clock_us,&now);assert(nt_bind_allocator(&sched,&ops,0));wa_init(&ctx,&sched,&ops,0);
for(unsigned i=0;i<100;i++){assert(wa_extended_selftest(&ctx,&now)==0);}assert(!arena.live&&!arena.used);
event=wa_event_create(&ctx);assert(event);int a,b;assert(wa_task_create(&ctx,waiter,(void*)0,8192,10,&a)==NS_OK);assert(wa_task_create(&ctx,waiter,(void*)1,8192,10,&b)==NS_OK);assert(nt_run_one(&sched)==1);assert(nt_run_one(&sched)==1);assert(!done);assert(wa_delete(&ctx,event)==NS_INVALID);uint32_t v=0;assert(wa_event_set(&ctx,event,7,&v)==NS_OK&&v==4);assert(wa_event_set(&ctx,event,0x1000000,&v)==NS_INVALID);assert(wa_event_wait(&ctx,event,0,false,false,0,&v)==NT_INVALID);
for(unsigned i=0;i<30&&done!=15;i++){int r=nt_run_one(&sched);assert(r>=0);if(!r)now=nt_next(&sched);}assert(done==15);assert(wa_task_reap(&ctx,a)==NS_OK&&wa_task_reap(&ctx,b)==NS_OK);assert(wa_delete(&ctx,event)==NS_OK);assert(wa_event_clear(&ctx,event,1,&v)==NS_INVALID);
timer=wa_timer_create(&ctx,callback,0);assert(timer);now=UINT32_MAX-50ull;assert(wa_timer_arm(&ctx,timer,100,true)==NS_OK);now+=99;assert(!wa_timer_poll(&ctx));now++;assert(wa_timer_poll(&ctx)==1&&callbacks==1);now+=10000;assert(wa_timer_poll(&ctx)==1&&callbacks==2);assert(wa_timer_next(&ctx)==UINT64_MAX);assert(!wa_timer_poll(&ctx));now=UINT64_MAX-5;assert(wa_timer_arm(&ctx,timer,5,false)==NS_INVALID);assert(wa_delete(&ctx,timer)==NS_OK);
assert(!wa_calloc(&ctx,UINT32_MAX,2));assert(!wa_calloc(&ctx,0,8));unsigned char *p=wa_calloc(&ctx,1,64);assert(p);for(unsigned i=0;i<64;i++)p[i]=(unsigned char)i;assert(!wa_realloc(&ctx,p,32768));for(unsigned i=0;i<64;i++)assert(p[i]==i);failed_put=2;assert(!wa_realloc(&ctx,p,128));assert(arena.live==2);for(unsigned i=0;i<64;i++)assert(p[i]==i);assert(wa_heap_collect(&ctx)==NS_OK&&arena.live==1);unsigned char *q=wa_realloc(&ctx,p,16);assert(q);for(unsigned i=0;i<16;i++)assert(q[i]==i);assert(wa_free(&ctx,q)==NS_OK);assert(!arena.live&&!arena.used);
#ifdef MYY_TEST_OSI_SUBSET
extern unsigned myy_wifi_osi_subset_smoke(wa_ctx *,unsigned *);unsigned bytes;now=123;for(unsigned i=0;i<100;i++)assert(!myy_wifi_osi_subset_smoke(&ctx,&bytes)&&bytes>0);assert(!arena.live&&!arena.used);
#endif
puts("PASS extended wireless resources: broadcast to 2 blocked threads, timer coalescing/rollover/reentrancy, heap rollback/deferred reclaim, 100 smoke cycles");}
