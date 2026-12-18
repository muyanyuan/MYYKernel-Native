#ifndef MYY_I2S_RATES_H
#define MYY_I2S_RATES_H
#include <stdint.h>
#include <stdbool.h>
/* XTAL / (N+B/A) / 128; BCLK divider 2, two 32-bit slots.
 * Match SDK i2s_ll_tx_set_mclk fraction encoding. High-rate plans use APLL / N / 128. */
typedef struct {unsigned hz,n,b,a;} myy_rate_plan;
static const myy_rate_plan myy_rates[]={
    {48000,6,49,96},{32000,9,49,64},{44100,7,38,441},
    {88200,3,271,499},{96000,3,49,192}
};
/* 40 MHz XTAL, PLL VCO 361.2672/393.216 MHz, output divisor 4.
 * SDM coefficients rounded to nearest Q16; no fractional I2S divider. */
typedef struct {myy_rate_plan rate; unsigned pll_hz,sdm;} myy_apll_plan;
static const myy_apll_plan myy_high_rates[]={
    {{176400,4,0,1},90316800,0x5081c},
    {{192000,4,0,1},98304000,0x5d495},
    {{352800,2,0,1},90316800,0x5081c},
    {{384000,2,0,1},98304000,0x5d495}
};
#define MYY_HIGH_COUNT (sizeof(myy_high_rates)/sizeof(myy_high_rates[0]))
#define MYY_HIGH_WINDOW_TICKS 960000u
static inline unsigned myy_count_rate(unsigned edges,uint32_t ticks){
    return ticks?(unsigned)(((uint64_t)edges*16000000u+ticks/2u)/ticks):0;
}
#define MYY_RATE_COUNT (sizeof(myy_rates)/sizeof(myy_rates[0]))
typedef struct {unsigned x,y,z,yn1;} myy_rate_div;
static inline myy_rate_div myy_rate_encode(myy_rate_plan p){
    unsigned flip=p.b*2u>p.a, z=flip?p.a-p.b:p.b;
    return z?(myy_rate_div){p.a/z-1u,p.a%z,z,flip}:(myy_rate_div){0,0,0,0};
}
static inline bool myy_rate_match(unsigned measured,unsigned target,unsigned per_mille){
    uint64_t delta=measured>target?measured-target:target-measured;
    return target&&delta*1000u<=(uint64_t)target*per_mille;
}
/* Input is the unsigned bit representation of a signed PCM word.
 * No signed shifts, rounding, dither, gain or resampling. */
static inline uint32_t myy_pcm_slot(uint32_t bits,unsigned width){
    switch(width){case 16:return (bits&0xffffu)<<16;
    case 24:return (bits&0xffffffu)<<8;case 32:return bits;default:return 0;}
}
static inline uint32_t myy_pcm_unslot(uint32_t slot,unsigned width){
    switch(width){case 16:return slot>>16;case 24:return slot>>8;
    case 32:return slot;default:return 0;}
}
/* Known non-identical channel patterns, digital-only with DAC ASP/HP off.
 * Each frame alternates widths. Low-order bits exercise packing. */
static inline uint32_t myy_pcm_pattern(unsigned word){
    unsigned frame=word/2u,channel=word&1u;
    unsigned width=frame%3u==0?16u:frame%3u==1?24u:32u;
    uint32_t seed=(0x9e3779b9u*(frame+1u))^(channel?0xa5a5c33cu:0x5a5a3cc3u);
    return myy_pcm_slot(seed,width);
}
#endif
