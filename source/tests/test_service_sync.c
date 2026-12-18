#include "service_probe.h"
#include "service_watch.h"
#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#include <time.h>
static ns_probe p;static ns_lock gates[2];static mya_arena a[2];static _Alignas(64) unsigned char mem[2][8192];
static bool expired(void *arg){return time(NULL)>*(time_t*)arg;}
static void *worker(void *arg){time_t end=time(NULL)+5;assert(ns_probe_run(&p,(unsigned)(uintptr_t)arg,gates,a,expired,&end));return NULL;}
static bool budget(void *arg){unsigned *n=arg;return ++*n>32;}
static ns_step step(void *arg,uint64_t now,uint64_t *next){unsigned *n=arg;(*n)++;*next=now+10;return *n==3?NS_STEP_DONE:NS_STEP_SLEEP;}
static void watch_test(void){
 ns_probe_watch w;unsigned delay;bool feed;uint32_t start=0xfffffff0u;
 ns_watch_init(&w,start,0);assert(!ns_watch_poll(&w,start,0,NS_PROBE_SEND,&delay,&feed)&&!delay&&!feed);
 assert(!ns_watch_poll(&w,start+1,0,NS_PROBE_SEND,&delay,&feed)&&delay==1&&!feed);
 assert(!ns_watch_poll(&w,start+NS_WATCH_FEED_CYCLES,0,NS_PROBE_RECV,&delay,&feed)&&feed&&!delay);
 assert(!ns_watch_poll(&w,start+NS_WATCH_FEED_CYCLES+NS_WATCH_STALL_CYCLES,0,NS_PROBE_RECV,&delay,&feed)&&!feed);
 assert(ns_watch_poll(&w,start+NS_WATCH_FEED_CYCLES+NS_WATCH_STALL_CYCLES+1,0,NS_PROBE_RECV,&delay,&feed)&&!feed);
 ns_watch_init(&w,start,1);for(unsigned i=0;i<8;i++){assert(!ns_watch_poll(&w,start+i*320000000u,i,NS_PROBE_LOOP,&delay,&feed)&&!feed);}
 assert(ns_watch_poll(&w,start+NS_WATCH_TOTAL_CYCLES+1,9,NS_PROBE_LOOP,&delay,&feed)&&!feed);
 ns_watch_init(&w,start,1);assert(!ns_watch_poll(&w,start,0,NS_PROBE_SEND,&delay,&feed));assert(!ns_watch_poll(&w,start+1,0,NS_PROBE_SEND,&delay,&feed)&&delay==2&&!feed);
 puts("PASS service deadline: stall, progress, absolute bound, wrap, asymmetric backoff, Core0-only progress feed");
}
int main(void){watch_test();
 ns_sem sem;assert(!ns_sem_init(&sem,0,0));assert(!ns_sem_init(&sem,1,2));assert(ns_sem_init(&sem,2,0));assert(ns_sem_take(&sem)==NS_AGAIN);assert(ns_sem_give(&sem)==NS_OK);assert(ns_sem_give(&sem)==NS_OK);assert(ns_sem_give(&sem)==NS_AGAIN);assert(ns_sem_take(&sem)==NS_OK);
#ifndef MYY_SERVICE_LEGACY_ATOMICS
 assert(ns_lock_try(&sem.gate));assert(ns_sem_take(&sem)==NS_AGAIN&&ns_sem_give(&sem)==NS_AGAIN);ns_lock_release(&sem.gate);assert(atomic_load(&sem.count)==1);
#endif
 ns_mutex m;ns_mutex_init(&m,false);assert(ns_mutex_take(&m,0)==NS_INVALID);assert(ns_mutex_take(&m,1)==NS_OK);assert(ns_mutex_take(&m,1)==NS_AGAIN);assert(ns_mutex_put(&m,2)==NS_INVALID);assert(ns_mutex_put(&m,1)==NS_OK);
 ns_event e;ns_event_init(&e);uint32_t v;assert(ns_event_set(&e,5)==NS_OK);assert(ns_event_wait(&e,3,true,true,&v)==NS_AGAIN);assert(ns_event_wait(&e,3,false,true,&v)==NS_OK&&v==1);assert(ns_event_wait(&e,4,true,false,&v)==NS_OK&&v==4);assert(ns_event_wait(&e,4,true,true,&v)==NS_OK);assert(ns_event_wait(&e,4,false,false,&v)==NS_AGAIN);
 ns_queue q;uint32_t b[3],x=1,y=2,z=3;assert(!ns_queue_init(&q,b,4,3,4));assert(ns_queue_init(&q,b,sizeof(b),3,4));assert(ns_queue_recv(&q,&v)==NS_AGAIN);assert(ns_queue_send(&q,&x,false)==NS_OK);assert(ns_queue_send(&q,&y,false)==NS_OK);assert(ns_queue_send(&q,&z,true)==NS_OK);assert(ns_queue_send(&q,&x,true)==NS_AGAIN);assert(ns_queue_recv(&q,&v)==NS_OK&&v==3);assert(ns_queue_recv(&q,&v)==NS_OK&&v==1);assert(ns_queue_recv(&q,&v)==NS_OK&&v==2);assert(ns_lock_try(&q.gate));assert(ns_queue_send(&q,&x,false)==NS_AGAIN);ns_lock_release(&q.gate);
 ns_tasks s;ns_tasks_init(&s);unsigned n[2]={0};assert(ns_task_add(&s,step,n,0)==0);assert(ns_task_add(&s,step,n+1,0)==1);for(unsigned i=0;i<3;i++){assert(ns_task_run_one(&s,i*10));assert(ns_task_run_one(&s,i*10));assert(!ns_task_run_one(&s,i*10));}assert(n[0]==3&&n[1]==3&&ns_task_next(&s)==UINT64_MAX);
 for(unsigned r=0;r<2;r++){assert(mya_init(&a[r],mem[r],sizeof(mem[r])));ns_lock_init(&gates[r]);}mya_handle h;void *ptr;assert(ns_lock_try(&gates[0]));assert(ns_arena_take(&gates[0],&a[0],MYA_NETWORK,64,64,&h,&ptr)==NS_AGAIN&&!ptr);ns_lock_release(&gates[0]);assert(ns_arena_take(&gates[0],&a[0],MYA_NETWORK,64,64,&h,&ptr)==NS_OK);assert(ns_arena_put(&gates[0],&a[0],h)==NS_OK);assert(ns_arena_put(&gates[0],&a[0],h)==NS_INVALID);
 for(unsigned r=0;r<2;r++){assert(mya_init(&a[r],mem[r],sizeof(mem[r])));ns_lock_init(&gates[r]);}
 assert((uintptr_t)&p.q[0].v%64==0&&(uintptr_t)&p.q[1].v%64==0&&(uintptr_t)&p.sem[0].v%64==0&&(uintptr_t)&p.sem[1].v%64==0);
 for(unsigned i=0;i<100;i++){ns_probe_init(&p);pthread_t t[2];assert(!pthread_create(t,0,worker,(void*)0));assert(!pthread_create(t+1,0,worker,(void*)1));assert(!pthread_join(t[0],0));assert(!pthread_join(t[1],0));assert(p.shared_count==2*NS_PROBE_OPS);assert(ns_probe_clean(&p,gates,a));assert(atomic_load(&p.done[0])==1&&atomic_load(&p.done[1])==1);for(unsigned r=0;r<2;r++){mya_stats st=mya_get_stats(&a[r]);assert(!st.live&&!st.used&&st.largest==sizeof(mem[r]));}}
 /* Reject residual state even with both done=PASS. */
 uint32_t msg=1;assert(ns_queue_send(&p.q[0].v,&msg,false)==NS_OK);assert(!ns_probe_clean(&p,gates,a));assert(ns_queue_recv(&p.q[0].v,&v)==NS_OK);assert(ns_probe_clean(&p,gates,a));
 assert(ns_sem_give(&p.sem[0].v)==NS_OK);assert(!ns_probe_clean(&p,gates,a));assert(ns_sem_take(&p.sem[0].v)==NS_OK);assert(ns_probe_clean(&p,gates,a));
 assert(ns_lock_try(&p.sem[0].v.gate));assert(!ns_probe_clean(&p,gates,a));ns_lock_release(&p.sem[0].v.gate);assert(ns_probe_clean(&p,gates,a));
 assert(ns_lock_try(&p.mutex.gate));assert(!ns_probe_clean(&p,gates,a));ns_lock_release(&p.mutex.gate);assert(ns_probe_clean(&p,gates,a));
 /* Exercise real failure paths, not only successful probes. */
 ns_probe_init(&p);unsigned tries=0;assert(!ns_probe_run(&p,0,gates,a,budget,&tries));assert(atomic_load(&p.errors[0])==2&&p.diag[0].step==NS_PROBE_RECV&&p.diag[0].cause==NS_PROBE_CAUSE_TIMEOUT);
 ns_probe_init(&p);tries=0;assert(ns_lock_try(&p.q[0].v.gate));assert(!ns_probe_run(&p,0,gates,a,budget,&tries));assert(p.diag[0].step==NS_PROBE_SEND&&p.diag[0].cause==NS_PROBE_CAUSE_TIMEOUT);ns_lock_release(&p.q[0].v.gate);
 ns_probe_init(&p);tries=0;uint32_t bad=0xdeadbeef;assert(ns_queue_send(&p.q[1].v,&bad,false)==NS_OK);assert(!ns_probe_run(&p,0,gates,a,budget,&tries));assert(p.diag[0].step==NS_PROBE_COMPARE&&p.diag[0].cause==NS_PROBE_CAUSE_DATA&&p.diag[0].expected==0x80000000&&p.diag[0].observed==bad);
 tries=0;assert(!ns_probe_run(&p,1,gates,a,budget,&tries));assert(p.diag[1].cause==NS_PROBE_CAUSE_PEER);
 puts("PASS service isolation and strict residual-state gate");
 puts("PASS service diagnostics: send/receive timeout, corrupt payload, peer abort");
 puts("PASS native service sync: bounded errors, queue ordering, event masks, cooperative deadlines, 100 dual-thread probes / 51200 exchanges and arena allocations");
}
