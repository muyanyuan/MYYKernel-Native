#define _POSIX_C_SOURCE 200809L
#include "thread.h"
#include "thread_runtime.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <fenv.h>
static _Atomic unsigned done;
uint32_t myy_s31_wall_cycles(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint32_t)((uint64_t)t.tv_sec*320000000u+(uint64_t)t.tv_nsec*32u/100u);}
int esp_rom_printf(const char *fmt,...){char buf[512];va_list v;va_start(v,fmt);int n=vsnprintf(buf,sizeof(buf),fmt,v);va_end(v);fputs(buf,stdout);if(strstr(buf,"MYYK THREAD CORE=")){assert(strstr(buf,"RESULT=PASS")&&strstr(buf,"TX=32 RX=32 REG=2 SLEEP=1 TIMEOUT=1 MUTEX=1")&&strstr(buf,"GUARD=1"));}if(strstr(buf,"MYYK THREAD SUITE")){assert(strstr(buf,"RESULT=PASS"));atomic_store(&done,1);}return n;}
unsigned nt_register_probe(nt_sched *s,unsigned seed){int mode=seed&1?FE_DOWNWARD:FE_UPWARD;return fesetround(mode)==0&&nt_yield(s)&&fegetround()==mode;}
static void *run(void *arg){unsigned h=(unsigned)(uintptr_t)arg;for(unsigned n=0;n<30000&&!atomic_load(&done);n++){uint32_t cap=myy_thread_poll(h,h==0);assert(cap<=1000);struct timespec t={0,100000};nanosleep(&t,0);}return 0;}
int main(void){pthread_t t[2];for(unsigned h=0;h<2;h++)assert(!pthread_create(&t[h],0,run,(void*)(uintptr_t)h));for(unsigned h=0;h<2;h++)assert(!pthread_join(t[h],0));assert(atomic_load(&done));puts("PASS actual resident thread probe orchestration on host (ucontext/FENV substitute, no target register execution)");return 0;}
