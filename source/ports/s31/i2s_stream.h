#ifndef MYY_I2S_STREAM_H
#define MYY_I2S_STREAM_H
#include "i2s_model.h"
#include "i2s_rates.h"
#define MYY_STREAM_RATE 48000u
#define MYY_STREAM_SECONDS 15u
#define MYY_STREAM_TICKS (MYY_STREAM_SECONDS*MYY_I2S_REF_HZ)
#define MYY_STREAM_OWNER 0x80000000u
/* Abort conservatively before an entire 42.67ms ring can be consumed. */
#define MYY_STREAM_GAP_TICKS (32u*16000u)
#define MYY_STREAM_GAP_CYCLES (32u*320000u)
#define MYY_STREAM_WORDS (MYY_I2S_BYTES/4u)
typedef struct {uint32_t completed;uint32_t block[MYY_I2S_N];} myy_stream_ring;
static inline void myy_stream_init(myy_stream_ring *r){
    r->completed=0;for(unsigned i=0;i<MYY_I2S_N;i++)r->block[i]=i;
}
static inline unsigned myy_stream_slot(const myy_stream_ring *r){return r->completed%MYY_I2S_N;}
static inline bool myy_stream_recycle(myy_stream_ring *r,unsigned slot,bool owner){
    if(owner||slot>=MYY_I2S_N||slot!=myy_stream_slot(r)||r->block[slot]!=r->completed)return false;
    r->block[slot]+=MYY_I2S_N;r->completed++;return true;
}
static inline uint32_t myy_stream_word(uint32_t block,unsigned word){
    return myy_pcm_pattern(block*MYY_STREAM_WORDS+word);
}
static inline bool myy_stream_count_ok(uint32_t blocks,uint32_t ticks){
    if(ticks<MYY_STREAM_TICKS||ticks>MYY_STREAM_TICKS+MYY_STREAM_GAP_TICKS)return false;
    uint32_t expected=(uint32_t)((uint64_t)ticks*MYY_STREAM_RATE/(MYY_I2S_REF_HZ*(uint64_t)MYY_I2S_FRAMES));
    return blocks+2u>=expected&&blocks<=expected+2u;
}
#endif
