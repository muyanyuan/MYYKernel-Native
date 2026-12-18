#ifndef MYY_PCM_ENGINE_H
#define MYY_PCM_ENGINE_H
#include "i2s_stream.h"
/* Power-of-two pool; eight DMA descriptors plus 56 queued blocks. All payloads
 * stay in internal SRAM. Single-core producer / preempting EOF ISR. Counters
 * are monotonic modulo 2^32; outstanding distance is bounded by POOL. */
#define MYY_PCM_POOL 64u
#define MYY_PCM_INDEX(n) ((uint32_t)(n)&(MYY_PCM_POOL-1u))
_Static_assert(MYY_PCM_POOL>MYY_I2S_N && !(MYY_PCM_POOL&(MYY_PCM_POOL-1u)),"PCM pool geometry");
static inline bool myy_pcm_can_produce(uint32_t ready,uint32_t completed){
    return (uint32_t)(ready-completed)<MYY_PCM_POOL;
}
static inline bool myy_pcm_ready_for(uint32_t ready,uint32_t block){
    uint32_t distance=ready-block;
    return distance>0u&&distance<=MYY_PCM_POOL;
}
/* Soft foreground budget: always fill one block when needed; if reserve is
 * low, allow up to eight blocks and 2 ms rather than yielding at four.
 * A single decoder/SD call may exceed the budget; no hard RT claim. */
static inline bool myy_pcm_refill_yield(unsigned filled,uint32_t ready,uint32_t done,uint32_t elapsed){
    uint32_t ahead=ready-done;
    if(filled>=8u)return true;
    if(filled>=1u&&elapsed>=640000u)return true;
    return filled>=4u&&ahead>=MYY_PCM_POOL-4u;
}
/* Wide playback has a 667us block period. Give low reserve priority,
 * but bound every foreground visit and never spin on missing input. */
static inline bool myy_wide_burst_continue(unsigned before,unsigned after,unsigned attempts,uint32_t elapsed,unsigned queued){
    return before!=after&&attempts<(queued<16u?12u:8u)&&elapsed<(queued<16u?1280000u:queued<32u?960000u:640000u);
}
static inline bool myy_wide_refill_yield(unsigned filled,unsigned queued,uint32_t elapsed){
    return filled>=16u||queued>=MYY_PCM_POOL||elapsed>=(queued<16u?1280000u:queued<32u?960000u:640000u);
}
/* Wide diagnostic alone coalesces UI dispatch, never audio dispatch.
 * 5ms normally, 8ms when producer reserve is low. Input still receives
 * bounded service and normal playback retains its original cadence. */
static inline bool myy_wide_ui_due(unsigned queued,uint32_t now,uint32_t last){
    return (uint32_t)(now-last)>=(queued<32u?2560000u:1600000u);
}
/* Leave at least three quarters of a block period for foreground work. */
static inline unsigned myy_pcm_idle_us(unsigned rate,unsigned queued){
    if(!rate||queued>MYY_PCM_POOL||queued<MYY_PCM_POOL-1u)return 100u;
    unsigned quarter=MYY_I2S_FRAMES*250000u/rate;
    return quarter<500u?quarter:500u;
}
/* CRC-32/ISO-HDLC over little-endian 32-bit DMA words. Not a wire CRC. */
static inline void myy_pcm_crc_init(uint32_t table[256]){
    for(unsigned i=0;i<256;i++){
        uint32_t c=i;
        for(unsigned b=0;b<8;b++)c=(c>>1)^((c&1u)?0xedb88320u:0u);
        table[i]=c;
    }
}
static inline uint32_t myy_pcm_crc_word(const uint32_t table[256],uint32_t c,uint32_t w){
    for(unsigned j=0;j<4;j++){c=table[(c^w)&255u]^(c>>8);w>>=8;}
    return c;
}
static inline uint32_t myy_pcm_crc_block(const uint32_t table[256],const volatile uint32_t *p){
    uint32_t c=~0u;
    for(unsigned i=0;i<MYY_STREAM_WORDS;i++)c=myy_pcm_crc_word(table,c,p[i]);
    return ~c;
}
/* Lossless container packing; callers validate width before submitting. */
static inline bool myy_pcm_pack_stereo(uint32_t *dst,const uint32_t *src,unsigned frames,unsigned bits){
    if(!dst||!src||!frames||frames>MYY_I2S_FRAMES||(bits!=16u&&bits!=24u&&bits!=32u))return false;
    for(unsigned i=0;i<frames*2u;i++)dst[i]=myy_pcm_slot(src[i],bits);
    return true;
}
#endif
