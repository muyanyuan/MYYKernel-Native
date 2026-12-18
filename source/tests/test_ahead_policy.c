#include <assert.h>
#include <stdio.h>
#include "ahead_policy.h"
int main(void){
    assert(myy_ahead_reserve_us(48000,32)==122666u);
    assert(myy_ahead_reserve_us(48000,30)==112000u);
    assert(myy_ahead_start_ok(48000,30,12000));
    assert(!myy_ahead_start_ok(48000,29,12000));
    assert(myy_ahead_start_ok(32000,26,12000));
    assert(myy_ahead_start_ok(96000,32,0));
    assert(myy_ahead_start_ok(352800,32,8186));
    assert(myy_ahead_start_ok(384000,32,8186));
    assert(!myy_ahead_start_ok(384000,30,8186));
    assert(!myy_ahead_start_ok(384000,32,12000));
    assert(!myy_ahead_start_ok(384000,32,~0u));
    assert(myy_ahead_defer_ok(384000,31,8186,5000));
    assert(!myy_ahead_defer_ok(384000,20,8186,5000));
    assert(myy_ahead_start_ok(96000,32,29333));
    assert(!myy_ahead_start_ok(96000,32,29334));
    assert(!myy_ahead_start_ok(192000,32,0));
    assert(myy_pcm_idle_us(384000,32)==166&&myy_pcm_idle_us(192000,32)==333);
    assert(myy_pcm_idle_us(96000,32)==500&&myy_pcm_idle_us(384000,30)==100);
    assert(myy_ahead_reserve_us(384000,32)==15333u);
    assert(!myy_ahead_start_ok(48000,30,80001));
    assert(myy_ahead_start_ok(48000,30,80000));
    assert(!myy_ahead_start_ok(48000,32,~0u));
    assert(!myy_ahead_defer_ok(48000,30,12000,12000));
    assert(myy_ahead_defer_ok(48000,24,12000,11999));
    assert(!myy_ahead_defer_ok(48000,24,90000,0));
    assert(myy_early_schedule_ok(24,48000,30,1,320000,640000));
    assert(!myy_early_schedule_ok(16,48000,30,1,0,0));
    assert(!myy_early_schedule_ok(24,48000,29,1,0,0));
    assert(!myy_early_schedule_ok(24,48000,30,2,0,0));
    assert(!myy_early_schedule_ok(24,48000,30,1,320001,0));
    assert(myy_early_schedule_ok(24,48000,30,1,0,640001));
    assert(!myy_early_schedule_ok(24,48000,30,1,0,1280001));
    assert(!myy_early_schedule_ok(24,96000,32,0,0,0));
    assert(myy_early_schedule_ok(16,44100,32,0,0,0));
    assert(myy_early_slice_budget(24,0)==3072);
    assert(myy_early_slice_budget(24,640001)==1024);
    assert(myy_early_slice_budget(16,0)==2048);
    unsigned short_count=0;
    for(unsigned i=0;i<8u;i++){
        assert(myy_early_recover_budget(24,640001u,short_count)==1024u);
        short_count=myy_early_recover_count(short_count,1024u,320000u);
    }
    assert(myy_early_recover_budget(24,640001u,short_count)==2048u);
    short_count=myy_early_recover_count(short_count,2048u,640001u);
    assert(!short_count&&myy_early_recover_budget(24,640001u,short_count)==1024u);
    assert(!myy_early_recover_count(7u,1024u,320001u));
    assert(myy_early_recover_budget(16,900000u,8u)==2048u);
    assert(myy_early_recover_budget(24,0u,8u)==3072u);
    unsigned rates[]={0,8000,16000,22050,24000,32000,44100,48000,88200,96000,100000,176400,192000,352800,384000};
    unsigned cases=0;
    for(unsigned i=0;i<sizeof rates/sizeof rates[0];i++)for(unsigned q=0;q<=34;q++)for(unsigned budget=0;budget<=200000;budget+=1000){
        unsigned r=rates[i],reserve=myy_ahead_reserve_us(r,q);
        if(myy_ahead_start_ok(r,q,budget))assert(r&&q<=32&&((r<=96000&&q>=26&&reserve>=32000+myy_ahead_budget_us(budget))||((r==352800||r==384000)&&q>=31&&reserve>=myy_ahead_high_budget_us(budget)+4000)));
        if(myy_ahead_defer_ok(r,q,budget,0))assert(r&&q<=32&&((r<=96000&&q>=24&&reserve>=24000+myy_ahead_budget_us(budget))||((r==352800||r==384000)&&reserve>=myy_ahead_high_budget_us(budget)+4000)));
        cases++;
    }
    printf("PASS rate-aware ahead policy: %u admission/defer combinations, timeout, invalid queue and rate guards\n",cases);
}
