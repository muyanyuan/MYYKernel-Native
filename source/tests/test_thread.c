#define _XOPEN_SOURCE 700
#include "thread.h"
#include <assert.h>
#include <stdio.h>
#include <fenv.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#define STK 32768
static _Alignas(16) unsigned char stacks[2][2][STK];
static nt_sched s[2];static uint64_t clockv[2];static ns_queue q[2];static uint32_t storage[2][2];static ns_sem ack[2],empty;static ns_event event[2];static ns_mutex mutex;static unsigned tx[2],rx[2],tested[2];
static uint64_t clk(void *a){return *(uint64_t*)a;}
static void sender(nt_sched *sc,void *arg){unsigned h=(unsigned)(uintptr_t)arg,peer=h^1;volatile uint32_t sentinel=0x87654321+h;int f=h?FE_UPWARD:FE_DOWNWARD;assert(fesetround(f)==0);assert(nt_yield(sc));assert(fegetround()==f);for(unsigned i=1;i<=256;i++){uint32_t v=(h<<16)|i;assert(nt_queue_send(sc,&q[peer],&v,false,NT_FOREVER)==NT_OK);nt_notify(&s[peer]);tx[h]++;assert(nt_sem_wait(sc,&ack[h],NT_FOREVER)==NT_OK);assert(sentinel==0x87654321+h);assert(fegetround()==f);}while(ns_event_set(&event[peer],1)==NS_AGAIN)assert(nt_yield(sc));nt_notify(&s[peer]);uint64_t before=clk(&clockv[h]);assert(nt_sleep(sc,3000));assert(clk(&clockv[h])-before>=3000);}
static void receiver(nt_sched *sc,void *arg){unsigned h=(unsigned)(uintptr_t)arg,peer=h^1;for(unsigned i=1;i<=256;i++){uint32_t v;assert(nt_queue_recv(sc,&q[h],&v,NT_FOREVER)==NT_OK);assert(v==((peer<<16)|i));rx[h]++;while(ns_sem_give(&ack[peer])==NS_AGAIN)assert(nt_yield(sc));nt_notify(&s[peer]);}uint32_t v;assert(nt_event_wait(sc,&event[h],1,true,true,&v,NT_FOREVER)==NT_OK&&v==1);assert(nt_sem_wait(sc,&empty,0)==NT_TIMEOUT);uint64_t before=clockv[h];assert(nt_sem_wait(sc,&empty,3000)==NT_TIMEOUT);assert(clockv[h]-before>=3000);assert(nt_mutex_wait(sc,&mutex,h+1,NT_FOREVER)==NT_OK);while(ns_mutex_put(&mutex,h+1)==NS_AGAIN)assert(nt_yield(sc));nt_notify(&s[peer]);tested[h]++;}
static void *run(void *arg){unsigned h=(unsigned)(uintptr_t)arg;assert(nt_create(&s[h],sender,arg,stacks[h][0],STK,1)==0);assert(nt_create(&s[h],receiver,arg,stacks[h][0],STK,1)==-1);assert(nt_create(&s[h],receiver,arg,stacks[h][1],STK,1)==1);assert(!nt_reap(&s[h],0));for(unsigned n=0;n<1000000;n++){int r=nt_run_one(&s[h]);assert(r>=0);if(s[h].t[0].state==NT_DONE&&s[h].t[1].state==NT_DONE)return 0;clockv[h]+=100; if(r==0)sched_yield();}assert(!"threads did not finish");return 0;}
static void one(nt_sched *sc,void *arg){(void)arg;assert(nt_yield(sc));}
int main(void){assert(ns_sem_init(&empty,1,0));ns_mutex_init(&mutex,false);for(unsigned h=0;h<2;h++){nt_init(&s[h],clk,&clockv[h]);assert(ns_queue_init(&q[h],storage[h],sizeof(storage[h]),2,4));assert(ns_sem_init(&ack[h],1,0));ns_event_init(&event[h]);}
pthread_t t[2];for(unsigned h=0;h<2;h++)assert(!pthread_create(&t[h],0,run,(void*)(uintptr_t)h));for(unsigned h=0;h<2;h++){assert(!pthread_join(t[h],0));assert(tx[h]==256&&rx[h]==256&&tested[h]==1);for(unsigned i=0;i<2;i++){assert(nt_stack_ok(&s[h].t[i]));assert(nt_stack_peak(&s[h].t[i])>0);assert(nt_reap(&s[h],i));}assert(nt_next(&s[h])==UINT64_MAX);assert(nt_create(&s[h],one,0,stacks[h][0],STK,0)==0);assert(nt_run_one(&s[h])==1);stacks[h][0][0]=0;assert(nt_run_one(&s[h])==-1&&s[h].fault);}
puts("PASS stackful host two-hart 512 exchanges, FENV, timed block, sleep, mutex, overlap, reap, guard fault");return 0;}
