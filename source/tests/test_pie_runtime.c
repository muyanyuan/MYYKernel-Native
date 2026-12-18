#define _XOPEN_SOURCE 700
#include "pie_runtime.h"
#include "pie_context.h"
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
static unsigned h=1,irq,state,fail_mode,reported;
static uint32_t cycles;
static myy_pie_image reg,initial;
static unsigned loads;
unsigned myy_pie_test_hart(void){return h;}
unsigned myy_pie_state(void){assert(h==1);return state;}
void myy_pie_enable(unsigned s){assert(h==1);state=s;}
void myy_pie_save(myy_pie_image *p){assert(h==1&&state);*p=reg;}
void myy_pie_load(const myy_pie_image *p){assert(h==1&&state);reg=*p;loads++;if(fail_mode==1&&loads==4)reg.bytes[0]^=1;}
void myy_pie_add4(const uint32_t *a,const uint32_t *b,uint32_t *z){assert(h==1&&state);for(int i=0;i<4;i++)z[i]=a[i]+b[i];}
unsigned myy_pie_irq_count(void){return irq;}
uint32_t myy_s31_wall_cycles(void){cycles+=320;return cycles;}
void myy_s31_idle_wait_limit(uint32_t us,bool w,bool e,uint32_t cap){assert(us==100&&w&&e&&cap==1000);irq++;if(fail_mode==2)reg.bytes[200]^=1;}
int esp_rom_printf(const char *fmt,...){char buf[512];va_list va;va_start(va,fmt);int n=vsnprintf(buf,sizeof buf,fmt,va);va_end(va);puts(buf);assert(strstr(buf,fail_mode?"RESULT=FAIL":"RESULT=PASS"));if(!fail_mode)assert(strstr(buf,"CHECK0=32 CHECK1=32 SWITCHES=64 GUARD=1")&&strstr(buf,"IRQ_WAIT=2 IRQ_OK=2"));reported++;return n;}
int main(int argc,char **argv){fail_mode=argc>1?(unsigned)atoi(argv[1]):0;static _Alignas(16) unsigned char stack[2][32768];nt_sched s={0};for(unsigned i=0;i<215;i++)initial.bytes[i]=(uint8_t)i;reg=initial;state=3;h=0;assert(!myy_pie_poll(&s,stack[0],stack[1],sizeof stack[0]));h=1;for(int i=0;i<100;i++){unsigned r=myy_pie_poll(&s,stack[0],stack[1],sizeof stack[0]);assert(state==3&&!memcmp(&reg,&initial,sizeof reg));if(!r)break;}h=0;myy_pie_report();myy_pie_report();assert(reported==1);puts("PASS PIE runtime host mock (not hardware ISA)");}
