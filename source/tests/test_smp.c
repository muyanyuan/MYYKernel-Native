#include "native.h"
#include "ipc.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#define COUNT 200000u
static nk_mailbox q;
static nk_frame frames[2][NK_MAX];
static void *producer(void *ignored){(void)ignored;for(uint32_t i=0;i<COUNT;i++){nk_msg m={3,i^0xdeadbeefu,i/31,i};while(!nk_mail_push(&q,m))sched_yield();}return NULL;}
static void *consumer(void *ignored){(void)ignored;for(uint32_t i=0;i<COUNT;i++){nk_msg m;while(!nk_mail_pop(&q,&m))sched_yield();assert(m.kind==3&&m.resource==(i^0xdeadbeefu)&&m.generation==i/31&&m.sequence==i);}return NULL;}
int main(void){
    nk_mail_init(&q);nk_msg m={0};assert(!nk_mail_pop(&q,&m));
    for(unsigned i=0;i<NK_IPC_CAP;i++)assert(nk_mail_push(&q,(nk_msg){1,2,3,i}));
    assert(!nk_mail_push(&q,m));for(unsigned i=0;i<NK_IPC_CAP;i++){assert(nk_mail_pop(&q,&m));assert(m.sequence==i);}assert(!nk_mail_pending(&q));puts("PASS mailbox full/empty and FIFO");
    atomic_store(&q.head,UINT32_MAX-5);atomic_store(&q.tail,UINT32_MAX-5);
    for(unsigned i=0;i<NK_IPC_CAP;i++)assert(nk_mail_push(&q,(nk_msg){1,2,3,i}));
    for(unsigned i=0;i<NK_IPC_CAP;i++){assert(nk_mail_pop(&q,&m));assert(m.sequence==i);}assert(!nk_mail_pending(&q));puts("PASS mailbox counter wrap");
    nk_mail_init(&q);pthread_t p,c;assert(!pthread_create(&p,NULL,producer,NULL));assert(!pthread_create(&c,NULL,consumer,NULL));assert(!pthread_join(p,NULL));assert(!pthread_join(c,NULL));assert(!nk_mail_pending(&q));puts("PASS concurrent SPSC 200000 messages, ordered and intact");
    nk_sched s[2];for(int i=0;i<2;i++){nk_init(&s[i],0);assert(nk_add(&s[i],i?NK_GRAPHICS:NK_AUDIO,5,2,5,&frames[i][0])==0);assert(nk_dispatch(&s[i],0,NK_TICK)==0);}
    assert(nk_dispatch(&s[1],1,NK_WAIT_EVENT)==NK_IDLE);assert(s[0].current==0);assert(s[1].t[0].remaining==1);
    assert(nk_wake(&s[1],0));assert(nk_dispatch(&s[1],1,NK_TICK)==0);assert(s[1].t[0].remaining==1);
    assert(nk_dispatch(&s[1],2,NK_WAIT_EVENT)==NK_IDLE);assert(nk_wake(&s[1],0));assert(nk_dispatch(&s[1],2,NK_TICK)==NK_IDLE);assert(nk_dispatch(&s[1],5,NK_TICK)==0);puts("PASS independent schedulers and event wake cannot bypass budget");
    assert(nk_dispatch(&s[1],5,NK_WAIT_EVENT)==NK_IDLE);uint32_t before=s[1].t[0].misses;assert(nk_dispatch(&s[1],10,NK_TICK)==NK_IDLE);assert(nk_dispatch(&s[1],20,NK_TICK)==NK_IDLE);assert(s[1].t[0].misses==before);assert(nk_wake(&s[1],0));assert(nk_dispatch(&s[1],20,NK_TICK)==0);puts("PASS event sleep across periods and no false deadline miss");
    assert(nk_dispatch(&s[1],20,NK_EXIT)==NK_IDLE);assert(!nk_wake(&s[1],0));assert(!nk_wake(&s[1],-1));assert(!nk_wake(&s[1],NK_MAX));puts("PASS reject invalid and exited wake targets");
    return 0;
}
