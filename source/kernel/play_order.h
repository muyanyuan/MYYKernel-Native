#ifndef MYY_PLAY_ORDER_H
#define MYY_PLAY_ORDER_H
#include <stdint.h>
#include "music_library.h"
/* Core0 owns the shuffled permutation; no I/O, no heap, no repeated tracks
 * in a cycle. Explicit NEXT/PREV traverse the same order. */
enum {MYY_ORDER_SEQUENCE,MYY_ORDER_LOOP,MYY_ORDER_ONE,MYY_ORDER_SHUFFLE,MYY_ORDER_COUNT};
typedef struct {uint16_t item[ML_CAPACITY];unsigned count,cursor;uint32_t rng;} myy_play_order;
_Static_assert(ML_CAPACITY<=65536u,"shuffle index width");
static inline uint32_t po_random(myy_play_order *o){uint32_t x=o->rng?o->rng:0x9e3779b9u;x^=x<<13;x^=x>>17;x^=x<<5;return o->rng=x;}
static inline void po_shuffle(myy_play_order *o,unsigned count,unsigned current,uint32_t seed){
    o->count=count<=ML_CAPACITY?count:0u;o->cursor=0;o->rng^=seed;
    for(unsigned i=0;i<o->count;i++)o->item[i]=(uint16_t)i;
    for(unsigned i=o->count;i>1u;i--){unsigned j=po_random(o)%i;uint16_t t=o->item[i-1u];o->item[i-1u]=o->item[j];o->item[j]=t;}
    for(unsigned i=0;i<o->count;i++)if(o->item[i]==current){o->item[i]=o->item[0];o->item[0]=(uint16_t)current;break;}
}
static inline void po_align(myy_play_order *o,unsigned current){for(unsigned i=0;i<o->count;i++)if(o->item[i]==current){o->cursor=i;return;}}
static inline unsigned po_move(myy_play_order *o,unsigned current,unsigned count,unsigned mode,int delta){
    if(mode!=MYY_ORDER_SHUFFLE||o->count!=count||!count)return ml_move(current,count,delta);
    if(o->item[o->cursor]!=current)po_align(o,current);
    o->cursor=ml_move(o->cursor,count,delta);return o->item[o->cursor];
}
/* Predict automatic EOF successor without changing shuffle cursor or RNG. */
static inline bool po_next_auto(const myy_play_order *o,unsigned current,unsigned count,unsigned mode,unsigned *next){
    if(!count||current>=count||!next)return false;
    if(mode==MYY_ORDER_ONE){*next=current;return true;}
    if(mode==MYY_ORDER_SEQUENCE&&current+1u>=count)return false;
    if(mode==MYY_ORDER_SHUFFLE){
        if(!o||o->count!=count)return false;
        unsigned i=o->cursor;
        if(i>=count||o->item[i]!=current){for(i=0;i<count&&o->item[i]!=current;i++){}if(i==count)return false;}
        *next=o->item[(i+1u)%count];return *next<count;
    }
    *next=ml_move(current,count,1);return true;
}
/* Only an actual automatic successor may be offered to continuous playback.
 * Self repeat stays on the ordinary restart path. Invalid shuffle state
 * must not silently fall back to list order. */
static inline bool po_cross_next(const myy_play_order *o,unsigned current,unsigned count,unsigned mode,unsigned *next){
    return mode!=MYY_ORDER_ONE&&mode<MYY_ORDER_COUNT&&po_next_auto(o,current,count,mode,next)&&*next!=current;
}
#endif
