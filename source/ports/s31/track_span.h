#ifndef MYY_TRACK_SPAN_H
#define MYY_TRACK_SPAN_H
#include <stdint.h>
#include <stdbool.h>
#include "pcm_engine.h"
/* One DMA block can contain the tail of a generation and the head of its
 * successor. Generation zero is reserved; rollover skips zero. A generation
 * is a playback segment, not a persistent library index. Core0 owns this
 * metadata; no IRQ access, no DAC-wire timing claims. */
typedef struct {
    uint32_t generation;
    uint64_t frames;
} myy_track_cursor;
typedef struct {
    uint32_t first_generation;
    uint16_t first_frames,second_frames;
} myy_track_span;
static inline uint32_t myy_track_next(uint32_t g){return g==UINT32_MAX?1u:g+1u;}
static inline bool myy_track_span_advance(myy_track_cursor *c,myy_track_span s){
    if(!c||!c->generation)return false;
    unsigned a=s.first_frames,b=s.second_frames;
    if(a+b>MYY_I2S_FRAMES||(!a&&b))return false;
    if(!a)return !s.first_generation; /* only a completely empty span is silence */
    if(!s.first_generation)return false;
    myy_track_cursor n=*c;
    if(s.first_generation!=n.generation){
        if(s.first_generation!=myy_track_next(n.generation)||!n.frames)return false;
        n.generation=s.first_generation;n.frames=0;
    }
    if(UINT64_MAX-n.frames<a)return false;
    n.frames+=a;
    if(b){n.generation=myy_track_next(n.generation);n.frames=b;}
    *c=n;return true;
}
/* Inputs are already packed stereo I2S slots. Copy verbatim; zero only the
 * unused tail. Nonoverlapping input/output arrays are required. Never mix,
 * resample, fade or shift sample bits. */
static inline bool myy_track_splice(uint32_t *dst,const uint32_t *a,unsigned na,
                                    const uint32_t *b,unsigned nb){
    if(!dst||na>MYY_I2S_FRAMES||nb>MYY_I2S_FRAMES-na||
       (na&&!a)||(nb&&!b)||(!na&&nb))return false;
    for(unsigned i=0;i<MYY_STREAM_WORDS;i++)
        dst[i]=i<2u*na?a[i]:i<2u*(na+nb)?b[i-2u*na]:0u;
    return true;
}
#endif
