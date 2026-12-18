#include <assert.h>
#include <stdio.h>
#include "idle_policy.h"
int main(void){
    myy_idle_clock c={0};
    uint32_t a=myy_idle_clock_step(&c,true,100000,5000);
    uint32_t b=myy_idle_clock_step(&c,true,116000,5020);
    assert(b-a==320000u);
    c=(myy_idle_clock){0};
    a=myy_idle_clock_step(&c,true,214748360u,UINT32_MAX-100);
    b=myy_idle_clock_step(&c,true,214764360u,200);
    assert(b-a==320000u);
    assert(myy_idle_elapsed(a,b,1000));
    assert(!myy_idle_elapsed(a,b,1001));
    uint32_t d=myy_idle_clock_step(&c,false,0,800);
    assert(d-b==600&&c.failed);
    assert(myy_idle_clock_step(&c,true,1,900)==d+100);
    c=(myy_idle_clock){0};assert(myy_idle_clock_step(&c,false,0,17)==17&&c.failed);
    assert(myy_idle_clock_step(&c,true,100000,33)==33);
    unsigned streak=0;
    for(unsigned n=0;n<7;n++)assert(!myy_idle_fast_failure(&streak,100,false));
    assert(!myy_idle_fast_failure(&streak,100,true)&&streak==0);
    for(unsigned n=0;n<7;n++)assert(!myy_idle_fast_failure(&streak,100,false));
    assert(myy_idle_fast_failure(&streak,100,false));
    assert(!myy_idle_fast_failure(&streak,MYY_IDLE_FAST_CYCLES,false)&&streak==0);
    for(unsigned w=0;w<=1000;w+=10){
        uint32_t p=myy_idle_pack(w,1000-w,1000,true);
        assert(myy_idle_unpack(p,0)==w&&myy_idle_unpack(p,1)==1000-w&&myy_idle_unpack(p,2)==1000&&myy_idle_sample_valid(p));
    }
    assert(!myy_idle_sample_valid(0)&&!myy_idle_sample_valid(myy_idle_pack(1,2,3,false)));
    puts("PASS idle wall clock, stopped mcycle, wrap, sticky fallback, fast-WFI fallback and packed profile");
}
