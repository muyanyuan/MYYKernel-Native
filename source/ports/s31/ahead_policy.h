#ifndef MYY_AHEAD_POLICY_H
#define MYY_AHEAD_POLICY_H
#include "pcm_engine.h"
/* Exclude the eight DMA-owned blocks and one in-flight block. This is
 * producer reserve, not a guarantee of a real-time deadline. */
static inline unsigned myy_ahead_reserve_us(unsigned rate,unsigned queued){
    if(!rate||queued>MYY_PCM_POOL||queued<=MYY_I2S_N+1u)return 0;
    return (unsigned)((queued-MYY_I2S_N-1u)*MYY_I2S_FRAMES*1000000ull/rate);
}
/* Private-bank decode never borrows DMA-owned blocks. 24-bit only may
 * use a near-full queue after at most one cheap refill; retain 100ms reserve.
 * Observed slice maximum is a conservative guard, not a hard deadline. */
static inline bool myy_early_schedule_ok(unsigned bits,unsigned rate,unsigned queued,unsigned filled,unsigned wall_cycles,unsigned max_slice_cycles){
    if(!rate||rate>48000u||queued>MYY_PCM_POOL||myy_ahead_reserve_us(rate,queued)<100000u)return false;
    if(!filled&&queued==MYY_PCM_POOL)return true;
    return bits==24u&&queued>=30u&&filled<=1u&&wall_cycles<=320000u&&max_slice_cycles<=1280000u;
}
static inline unsigned myy_early_slice_budget(unsigned bits,unsigned max_slice_cycles){
    if(bits!=24u)return 2048u;
    return max_slice_cycles>640000u?1024u:3072u;
}
/* Once a 24-bit slice exceeds 2ms, keep the 1024-unit fallback.
 * Eight consecutive <=1ms fallback slices permit a cautious 2048-unit
 * retry, never the original 3072-unit budget. The lifetime hard guard
 * and queue/reserve admission still use the actual maximum. */
static inline unsigned myy_early_recover_budget(unsigned bits,unsigned max_slice_cycles,unsigned short_slices){
    unsigned b=myy_early_slice_budget(bits,max_slice_cycles);
    return b==1024u&&short_slices>=8u?2048u:b;
}
static inline unsigned myy_early_recover_count(unsigned current,unsigned budget,unsigned elapsed){
    if(elapsed>640000u)return 0;
    if(budget==1024u)return elapsed<=320000u?(current<8u?current+1u:8u):0u;
    return current;
}
static inline unsigned myy_ahead_budget_us(unsigned observed){return observed>12000u?observed:12000u;}
/* A 32-sector boot read took about 8.2 ms on the qualification card.
 * Admit high-rate reads only while the full queue covers that transfer
 * and leaves 4 ms for the producer and interrupt path. */
static inline unsigned myy_ahead_high_budget_us(unsigned observed){return observed>9000u?observed:9000u;}
static inline bool myy_ahead_start_ok(unsigned rate,unsigned queued,unsigned observed){
    if(rate==352800u||rate==384000u){
        unsigned reserve=myy_ahead_reserve_us(rate,queued),budget=myy_ahead_high_budget_us(observed);
        return queued>=31u&&queued<=MYY_PCM_POOL&&reserve>=4000u&&budget<=reserve-4000u;
    }
    if(!rate||(rate>48000u&&rate!=88200u&&rate!=96000u)||queued<26u||queued>MYY_PCM_POOL)return false;
    if(rate>=44100u&&queued<30u)return false;
    unsigned reserve=myy_ahead_reserve_us(rate,queued),budget=myy_ahead_budget_us(observed);
    return reserve>=32000u&&budget<=reserve-32000u;
}
static inline bool myy_ahead_defer_ok(unsigned rate,unsigned queued,unsigned observed,unsigned elapsed){
    if(rate==352800u||rate==384000u){
        unsigned reserve=myy_ahead_reserve_us(rate,queued),budget=myy_ahead_high_budget_us(observed);
        return queued<=MYY_PCM_POOL&&elapsed<budget&&reserve>=4000u&&budget-elapsed<=reserve-4000u;
    }
    if(!rate||(rate>48000u&&rate!=88200u&&rate!=96000u)||queued<24u||queued>MYY_PCM_POOL)return false;
    unsigned reserve=myy_ahead_reserve_us(rate,queued),budget=myy_ahead_budget_us(observed);
    /* If observed budget is already exceeded, stop deferring producer work. */
    return elapsed<budget&&reserve>=24000u&&budget-elapsed<=reserve-24000u;
}
#endif
