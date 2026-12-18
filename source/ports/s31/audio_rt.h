#ifndef MYY_AUDIO_RT_H
#define MYY_AUDIO_RT_H
#include "i2s_stream.h"
#include "audio_irq.h"
#define MYY_AUDIO_CPU_HZ 320000000u
#ifndef MYY_AUDIO_LONG_SOAK
#define MYY_AUDIO_LONG_SOAK 0
#endif
#ifndef MYY_AUDIO_AUTO_UI
#define MYY_AUDIO_AUTO_UI 1
#endif
typedef struct {unsigned rate,seconds;} myy_audio_case;
static const myy_audio_case myy_audio_cases[]={
    {48000,15},{32000,5},{44100,5},{88200,5},{96000,5},
    {176400,5},{192000,5},{352800,5},{384000,60},
#if MYY_AUDIO_LONG_SOAK
    {384000,300},
#endif
};
#define MYY_AUDIO_CASES (sizeof(myy_audio_cases)/sizeof(myy_audio_cases[0]))
typedef struct {uint32_t last;uint64_t total;} myy_audio_time;
static inline void myy_audio_time_init(myy_audio_time *t,uint32_t now){t->last=now;t->total=0;}
static inline uint32_t myy_audio_time_step(myy_audio_time *t,uint32_t now){
    uint32_t delta=now-t->last;t->last=now;t->total+=delta;return delta;
}
/* Abort if progress stops for half the ring. Allows one block of IRQ/owner skew. */
static inline uint32_t myy_audio_deadline(unsigned rate){return (uint32_t)((uint64_t)MYY_AUDIO_CPU_HZ*MYY_I2S_FRAMES*4u/rate);}
static inline bool myy_audio_pace(unsigned rate,unsigned seconds,uint64_t ticks,uint32_t blocks){
    uint64_t target=(uint64_t)seconds*MYY_I2S_REF_HZ;
    if(ticks<target||ticks>target+MYY_I2S_REF_HZ/10u)return false;
    uint64_t expect=ticks*rate/((uint64_t)MYY_I2S_REF_HZ*MYY_I2S_FRAMES);
    /* EOF may precede owner writeback by one block. Allow boundary skew. */
    return (uint64_t)blocks+3u>=expect&&(uint64_t)blocks<=expect+3u;
}
#endif
