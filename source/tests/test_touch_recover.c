#include <assert.h>
#include <stdio.h>
#include "touch_recover.h"
typedef struct {unsigned clocks,release_at,fail_at;bool scl,sda,stop,slave;} bus;
static void sda(void *p,bool release){bus *b=p;if(!b->sda&&release&&b->scl)b->stop=true;b->sda=release;}
static void low(void *p){((bus*)p)->scl=false;}
static bool high(void *p){bus *b=p;if(b->fail_at&&b->clocks+1>=b->fail_at){b->scl=false;return false;}
 if(!b->scl){++b->clocks;if(b->clocks>=b->release_at)b->slave=false;} b->scl=true;return true;}
static bool read_sda(void *p){bus *b=p;return b->sda&&!b->slave;}
static void delay(void *p){(void)p;}
int main(void){
 unsigned tests=0;
 for(unsigned release=0;release<=12;release++){
  for(unsigned fail=0;fail<=12;fail++){
   bus b={.release_at=release,.fail_at=fail,.scl=true,.sda=true,.slave=release!=0};
   myy_bus_ops o={&b,sda,low,high,read_sda,delay};unsigned n=99;
   bool result=myy_bus_clear(o,&n);
   assert(n<=9&&b.sda);
   if(!fail){assert(result==(release<=10));if(release==0)assert(n==0&&!b.stop);else assert(b.stop);}
   if(result)assert(b.scl&&!b.slave);
   tests++;
  }
 }
 printf("PASS I2C recovery: %u bus model combinations; bounded 9 clocks, STOP and release on error\\n",tests);
}
