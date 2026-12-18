#include "profile.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    myy_profile_window p={0};unsigned v=123;
    assert(!myy_profile_sample(&p,UINT32_MAX-499,1000,1000,&v));
    assert(!myy_profile_sample(&p,0,1200,1000,&v));
    assert(myy_profile_sample(&p,500,1400,1000,&v)&&v==400);
    assert(!myy_profile_sample(&p,1500,2500,1000,&v));
    assert(myy_profile_sample(&p,2500,2500,1000,&v)&&v==0);
    assert(myy_profile_permille(38400000,19200000000ULL)==2);
    assert(myy_profile_permille(0,0)==0);
    assert(myy_profile_exclusive(1000,200)==800);
    assert(myy_profile_exclusive(100,200)==0);
    puts("PASS profiler: wrap, window, invalid sample, IRQ overlap, 64-bit rate");
}
