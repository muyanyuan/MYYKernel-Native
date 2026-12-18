#ifndef MYY_UI_TE_H
#define MYY_UI_TE_H
#include "ui_damage.h"
/* GPIO35 TE mode 0: synchronize the start of a bounded dirty batch to
 * a fresh rising edge. Timing constants assume the probe's nominal 300MHz. */
#define MYY_TE_TIMEOUT_CYCLES 13500000u
#define MYY_TE_PERIOD_MIN 900000u
#define MYY_TE_PERIOD_MAX 12000000u
#define MYY_UI_BATCH_BYTES (MYY_LCD_DESC_MAX * MYY_LCD_DESC_CHUNK)
static inline bool myy_te_period_valid(uint32_t delta){
    return delta>=MYY_TE_PERIOD_MIN && delta<=MYY_TE_PERIOD_MAX;
}
static inline bool myy_te_timeout(uint32_t start,uint32_t now){
    return (uint32_t)(now-start)>=MYY_TE_TIMEOUT_CYCLES;
}
/* A fresh rising edge, never a high level left over from a previous frame. */
typedef struct { bool low_seen; } myy_te_edge;
static inline bool myy_te_rising(myy_te_edge *e,bool high){
    if(!high){e->low_seen=true;return false;}
    if(e->low_seen){e->low_seen=false;return true;}
    return false;
}
typedef struct {myy_ui_damage rect[2];unsigned count;} myy_ui_batch;
static inline bool myy_ui_batch_for(myy_ui_damage a,myy_ui_damage b,myy_ui_batch *out){
    if(!out)return false;
    unsigned x=a.x<b.x?a.x:b.x,y=a.y<b.y?a.y:b.y;
    unsigned x1=a.x+a.w>b.x+b.w?a.x+a.w:b.x+b.w;
    unsigned y1=a.y+a.h>b.y+b.h?a.y+a.h:b.y+b.h;
    unsigned w=(x1-x+15u)&~15u,h=y1-y,n;
    if(w<=MYY_LCD_W && x+w>MYY_LCD_W)x=MYY_LCD_W-w;
    if(w<=MYY_LCD_W && h<=MYY_LCD_H &&
        4u*w*h<=5u*(a.w*a.h+b.w*b.h) && myy_lcd_dma_count(w*h*2u,&n)){
        out->rect[0]=(myy_ui_damage){x,y,w,h};out->count=1;
    }else{
        /* Keep both already-aligned rectangles, ordered by top edge.
         * Both payloads will be prepared before waiting for TE. */
        out->rect[0]=a.y<=b.y?a:b;
        out->rect[1]=a.y<=b.y?b:a;
        out->count=myy_ui_damage_same(a,b)?1u:2u;
    }
    return true;
}
#endif
