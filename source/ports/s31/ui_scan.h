#ifndef MYY_UI_SCAN_H
#define MYY_UI_SCAN_H
#include "ui_te.h"
/* Experimental scan model: TE rising approximately at scan-frame boundary.
 * Scan direction is not measured; exclude both forward and reverse row
 * intervals. Keep a phase margin for unknown blanking/edge offset.
 * The measured physical scan may differ, so this is not a tear-free guarantee.
 * Budget is conservative relative to measured 40 MHz SPI DMA (~16.2 cycles/B).
 * It includes per-rectangle command/descriptor overhead. */
#define MYY_SCAN_CYCLES_PER_BYTE 22u
#define MYY_SCAN_RECT_OVERHEAD 60000u
typedef struct {uint32_t start, budget, end;} myy_scan_slot;
static inline uint32_t myy_scan_budget(const myy_ui_batch *b){
    uint32_t n=0;
    for(unsigned i=0;i<b->count;i++)
        n+=MYY_SCAN_RECT_OVERHEAD+b->rect[i].w*b->rect[i].h*2u*MYY_SCAN_CYCLES_PER_BYTE;
    return n;
}
static inline bool myy_scan_slot_for(const myy_ui_batch *b,uint32_t period,myy_scan_slot *out){
    if(!b||!out||!b->count||b->count>2||!myy_te_period_valid(period))return false;
    uint32_t guard=period/12u, line=period/MYY_LCD_H, budget=myy_scan_budget(b);
    if(budget>=period-2u*guard)return false;
    /* Endpoint rounding: line*H <= period. Pad the upper limit with H
       cycles to cover the discarded fractional cycles. */
    uint32_t lo[4],hi[4];unsigned n=0;
    for(unsigned i=0;i<b->count;i++){
        myy_ui_damage d=b->rect[i];
        if(!d.h||d.y>=MYY_LCD_H||d.h>MYY_LCD_H-d.y)return false;
        for(unsigned rev=0;rev<2;rev++){
            unsigned y=rev?MYY_LCD_H-d.y-d.h:d.y;
            uint32_t a=line*y,z=line*(y+d.h)+MYY_LCD_H;
            lo[n]=a>guard?a-guard:0;
            hi[n]=z+guard<period?z+guard:period;
            n++;
        }
    }
    /* Earliest interval that does not overlap either possible scan band.
       Each restart advances past at least one interval. */
    uint32_t start=guard;
    for(unsigned pass=0;pass<=n;pass++){
        if(start>period-guard-budget)return false;
        uint32_t end=start+budget,next=start,limit=period-guard;
        for(unsigned j=0;j<n;j++){
            if(start<hi[j]&&end>lo[j]&&hi[j]>next)next=hi[j];
            if(lo[j]>=end&&lo[j]<limit)limit=lo[j];
        }
        if(next==start){*out=(myy_scan_slot){start,budget,limit};return true;}
        start=next;
    }
    return false;
}
#endif
