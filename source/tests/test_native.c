#include "native.h"
#include <assert.h>
#include <stdio.h>
static nk_frame f[8];
int main(void){nk_sched s;nk_init(&s,0);
assert(nk_add(&s,NK_AUDIO,5,1,5,&f[0])==0);
assert(nk_add(&s,NK_GRAPHICS,16,2,16,&f[1])==1);
assert(nk_add(&s,NK_SERVICE,10,2,10,&f[2])==2);
assert(nk_dispatch(&s,0,NK_TICK)==0);
assert(nk_dispatch(&s,0,NK_WAIT_PERIOD)==2); /* EDF across nonaudio */
assert(nk_dispatch(&s,2,NK_TICK)==1);assert(s.t[2].throttles==1);
assert(nk_dispatch(&s,4,NK_TICK)==NK_IDLE);assert(s.t[1].throttles==1);
assert(nk_dispatch(&s,5,NK_TICK)==0);puts("PASS budget exhaustion, idle and periodic audio wake");
assert(nk_dispatch(&s,5,NK_WAIT_PERIOD)==NK_IDLE);
assert(nk_dispatch(&s,10,NK_TICK)==0);assert(s.t[2].remaining==2);puts("PASS budget replenishment and audio priority");
nk_init(&s,0);assert(nk_add(&s,NK_SERVICE,10,3,5,&f[0])==0);assert(nk_dispatch(&s,0,NK_TICK)==0);assert(nk_dispatch(&s,6,NK_TICK)==NK_IDLE);assert(s.t[0].misses==1);assert(nk_dispatch(&s,7,NK_TICK)==NK_IDLE);assert(s.t[0].misses==1);puts("PASS deadline overrun and one-time accounting");
nk_init(&s,0);assert(nk_add(&s,NK_GRAPHICS,20,5,20,&f[0])==0);assert(nk_add(&s,NK_GRAPHICS,20,5,20,&f[1])==1);assert(nk_dispatch(&s,0,NK_TICK)==0);assert(nk_dispatch(&s,1,NK_TICK)==1);assert(nk_dispatch(&s,2,NK_TICK)==0);assert(nk_dispatch(&s,3,NK_EXIT)==1);assert(s.t[0].state==NK_DONE);puts("PASS equal-deadline rotation and exit");
nk_init(&s,0);assert(nk_add(&s,NK_AUDIO,0,1,1,&f[0])==-1);assert(nk_add(&s,NK_AUDIO,5,6,5,&f[0])==-1);assert(nk_add(&s,NK_AUDIO,5,1,6,&f[0])==-1);assert(nk_add(&s,NK_AUDIO,5,1,5,0)==-1);for(int i=0;i<8;i++)assert(nk_add(&s,NK_SERVICE,10,1,10,&f[i])==i);assert(nk_add(&s,NK_SERVICE,10,1,10,&f[0])==-1);puts("PASS invalid parameters and capacity");
nk_init(&s,UINT64_C(0xffffffff)-2);assert(nk_add(&s,NK_AUDIO,5,1,5,&f[0])==0);assert(nk_dispatch(&s,s.now,NK_TICK)==0);assert(nk_dispatch(&s,UINT64_C(0x100000003),NK_TICK)==0);assert(s.t[0].jobs==2);puts("PASS 64-bit time across 32-bit wrap");
nk_init(&s,0);assert(nk_add(&s,NK_SERVICE,10,2,5,&f[0])==0);assert(nk_dispatch(&s,0,NK_TICK)==0);assert(nk_dispatch(&s,2,NK_TICK)==NK_IDLE);assert(s.t[0].misses==0);assert(nk_dispatch(&s,5,NK_TICK)==NK_IDLE);assert(s.t[0].misses==1);assert(nk_dispatch(&s,10,NK_TICK)==0);assert(s.t[0].remaining==2);puts("PASS throttled unfinished job deadline accounting");
nk_init(&s,0);assert(nk_add(&s,NK_AUDIO,10,5,5,&f[0])==0);assert(nk_dispatch(&s,0,NK_TICK)==0);assert(nk_dispatch(&s,5,NK_WAIT_PERIOD)==NK_IDLE);assert(s.t[0].misses==0);puts("PASS completion at exact deadline");
return 0;}
