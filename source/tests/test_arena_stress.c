#include <assert.h>
#include <stdio.h>
#include "arena_stress.h"
static _Alignas(64) unsigned char a[65536],b[2097152];
static unsigned feeds;
static void feed(void){feeds++;}
int main(void){
    mya_arena ar;mya_stress_result r;
    assert(mya_init(&ar,a,sizeof a));assert(mya_stress(&ar,2048,feed,&r));
    assert(r.ops==2048&&r.checks>100000&&r.peak>0&&feeds==64);
    assert(mya_init(&ar,b,sizeof b));assert(mya_stress(&ar,2048,feed,&r));
    assert(r.ops==2048&&r.checks>100000&&r.peak>0&&feeds==128);
    puts("PASS identical boot arena stress: 4096 operations across two pools, byte checks, bounds, alignment, coalescing");
}
