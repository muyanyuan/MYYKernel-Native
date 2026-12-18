#ifndef MYY_STORAGE_OVERLAP_H
#define MYY_STORAGE_OVERLAP_H
#include <stdbool.h>
#include <stdint.h>
/* One foreground storage job, with nested higher-priority audio checkpoints.
 * Progress is the 384k DMA completion count + 1; zero means outside window.
 * No ISR calls or cross-hart access. Gap is per-step, not the root-loop gap. */
#define SO_START 1500u
#define SO_LIMIT 75000u
#define SO_INTERVAL 32000u /* 100 us at 320 MHz */
#define SO_MIN_ADVANCE 1u
#define SO_MAX_GAP 960000u /* 3 ms acceptance threshold within a storage step */
typedef struct {
    uint32_t first,last,tick,max_gap;
    unsigned steps,checkpoints;
    bool live,in_step,bad;
} st_overlap;
static inline bool so_begin(st_overlap *o,uint32_t p,uint32_t t){
    if(!o||o->in_step||o->bad||p<SO_START||p>=SO_LIMIT||(o->live&&p<o->last))return false;
    if(!o->live){o->live=true;o->first=p;}
    o->last=p;o->tick=t;o->in_step=true;o->steps++;return true;
}
static inline bool so_due(const st_overlap *o,uint32_t t){return o->in_step&&(uint32_t)(t-o->tick)>=SO_INTERVAL;}
static inline bool so_checkpoint(st_overlap *o,uint32_t p,uint32_t t,bool ok){
    if(!o->in_step)return false;
    uint32_t gap=t-o->tick;if(gap>o->max_gap)o->max_gap=gap;
    o->tick=t;o->checkpoints++;
    if(!ok||!p||p<o->last||p>=SO_LIMIT||gap>SO_MAX_GAP)o->bad=true;
    if(p>=o->last)o->last=p;
    return !o->bad;
}
static inline bool so_end(st_overlap *o,uint32_t p,uint32_t t){
    if(!o->in_step)return false;
    uint32_t gap=t-o->tick;if(gap>o->max_gap)o->max_gap=gap;
    o->in_step=false;
    if(!p||p<o->last||p>=SO_LIMIT||gap>SO_MAX_GAP)o->bad=true;
    if(p>=o->last)o->last=p;
    return !o->bad;
}
static inline bool so_pass(const st_overlap *o){return o->live&&!o->in_step&&!o->bad&&o->steps&&o->checkpoints&&o->last-o->first>=SO_MIN_ADVANCE;}
#endif
