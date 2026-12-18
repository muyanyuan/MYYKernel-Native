#ifndef MYY_SOURCE_CONTROL_H
#define MYY_SOURCE_CONTROL_H
#include <stdint.h>
#include <stdbool.h>
#include "pcm_engine.h"
#include "track_span.h"
#include "tone_model.h"
/* Core0 only. Holds insert silence without advancing the decoder. Retire
 * actual frames only after the existing PCM payload/tag check succeeds. */
typedef struct {
    uint16_t frames[MYY_PCM_POOL];
    uint32_t tags[MYY_PCM_POOL];
    myy_track_span spans[MYY_PCM_POOL];
    myy_track_cursor produced_track,retired_track;
    uint32_t published_blocks,retired_blocks;
    uint64_t produced,retired;
    bool account_fault;
    uint32_t boundary;
    unsigned volume,applied;
    bool paused,hold,announced;
} myy_source_control;
static inline void myy_source_init(myy_source_control *c){*c=(myy_source_control){.volume=1,.applied=1,.produced_track={1u,0u},.retired_track={1u,0u}};}
/* Core0 owns the ledger. Hardware-completed is a separate snapshot from
 * the ISR, and is not yet CRC-verified until normal retirement. */
/* Called only on a fresh session, before any descriptor is published. */
static inline bool myy_source_seed_track(myy_source_control *c,uint32_t g){
    if(!g||c->account_fault||c->published_blocks!=c->retired_blocks||
       c->produced||c->retired)return false;
    c->produced_track=c->retired_track=(myy_track_cursor){g,0u};return true;
}
static inline bool myy_source_publish_spans(myy_source_control *c,uint32_t block,myy_track_span span){
    unsigned n=(unsigned)span.first_frames+span.second_frames;
    myy_track_cursor cursor=c->produced_track;
    if(c->account_fault||block!=c->published_blocks||
       (uint32_t)(block-c->retired_blocks)>=MYY_PCM_POOL||
       UINT64_MAX-c->produced<n||!myy_track_span_advance(&cursor,span)){
        c->account_fault=true;return false;
    }
    unsigned slot=MYY_PCM_INDEX(block);
    c->frames[slot]=(uint16_t)n;c->tags[slot]=block;c->spans[slot]=span;
    c->produced_track=cursor;c->produced+=n;c->published_blocks=block+1u;return true;
}
static inline bool myy_source_publish(myy_source_control *c,uint32_t block,unsigned n){
    if(n>MYY_I2S_FRAMES){c->account_fault=true;return false;}
    return myy_source_publish_spans(c,block,(myy_track_span){
        n?c->produced_track.generation:0u,(uint16_t)n,0u});
}
static inline bool myy_source_span_read(const myy_source_control *c,uint32_t block,
                                       myy_track_cursor *cursor,unsigned *n){
    unsigned slot=MYY_PCM_INDEX(block);
    myy_track_span span=c->spans[slot];
    *n=(unsigned)span.first_frames+span.second_frames;
    return c->tags[slot]==block&&*n==c->frames[slot]&&
           myy_track_span_advance(cursor,span);
}
static inline bool myy_source_retire(myy_source_control *c,uint32_t block){
    unsigned n;
    myy_track_cursor cursor=c->retired_track;
    if(c->account_fault||block!=c->retired_blocks||
       !myy_pcm_ready_for(c->published_blocks,block)||
       !myy_source_span_read(c,block,&cursor,&n)||
       UINT64_MAX-c->retired<n||c->retired+n>c->produced){
        c->account_fault=true;return false;
    }
    c->retired_track=cursor;c->retired+=n;c->retired_blocks=block+1u;return true;
}
static inline bool myy_source_dma_snapshot(const myy_source_control *c,uint32_t completed,
                                           uint64_t *out,myy_track_cursor *track){
    if(!out||c->account_fault)return false;
    uint32_t pending=completed-c->retired_blocks,queued=c->published_blocks-c->retired_blocks;
    if(queued>MYY_PCM_POOL||pending>queued)return false;
    uint64_t n=c->retired;myy_track_cursor cursor=c->retired_track;
    for(uint32_t i=0;i<pending;i++){
        unsigned count;
        if(!myy_source_span_read(c,c->retired_blocks+i,&cursor,&count)||
           UINT64_MAX-n<count)return false;
        n+=count;
    }
    if(n>c->produced)return false;
    *out=n;if(track)*track=cursor;return true;
}
static inline bool myy_source_dma_samples(const myy_source_control *c,uint32_t completed,uint64_t *out){
    return myy_source_dma_snapshot(c,completed,out,0);
}
static inline void myy_source_hold(myy_source_control *c,uint32_t ready,bool analog){
    (void)analog; /* retained for existing callers; only pause may hold PCM */
    bool needed=c->paused;
    if(needed&&!c->hold){c->boundary=ready;c->announced=false;}
    c->hold=needed;
}
static inline bool myy_source_drained(const myy_source_control *c,uint32_t done){return c->hold&&(uint32_t)(done-c->boundary)<0x80000000u;}
static inline unsigned myy_source_level(unsigned v){return v>MYY_TONE_MAX_LEVEL?MYY_TONE_MAX_LEVEL:v;}
static inline bool myy_source_analog_allowed(unsigned rate,bool enable,bool high,bool legacy,bool wav){
    if(enable){if(rate==32000u||rate==44100u||rate==48000u)return true;
        if(high&&(rate==88200u||rate==96000u||rate==176400u||rate==192000u||rate==352800u||rate==384000u))return true;}
    return legacy&&wav&&rate==48000u;
}
/* Reserve at least 20 ms of queued PCM beyond the DMA descriptor window.
 * Wrap-safe; a depleted or invalid queue defers the user request. */
static inline bool myy_source_volume_ready(uint32_t ready,uint32_t done,unsigned rate){
    uint32_t ahead=ready-done;
    unsigned reserve=(rate+50u*MYY_I2S_FRAMES-1u)/(50u*MYY_I2S_FRAMES);
    return rate&&ahead<=MYY_PCM_POOL&&ahead>=MYY_I2S_N+reserve;
}
/* DS1155F2 7.5.3-5: 0xec has BEQA=1, SZC=10 (soft ramp),
 * manual mute clear. A controls both channels, B is ignored. 0xff
 * is digital mute. No PCM hold, no manual mute toggle, no power write. */
static inline bool myy_source_dac_volume(myy_dac_io io,myy_dac_report *r,unsigned level){
    *r=(myy_dac_report){0};uint8_t v=myy_tone_volume(myy_source_level(level));
    if(!dac_expect(io,r,DAC_PWR,0xa6,0xff,0)||
       !dac_expect(io,r,DAC_MUTE,0xec,0xff,0)||
       !dac_write_verify(io,r,DAC_VOL_A,v,0xff)) {io.reset(io.ctx,true);return false;}
    return true;
}
#endif
