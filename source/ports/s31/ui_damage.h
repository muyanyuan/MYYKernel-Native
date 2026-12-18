#ifndef MYY_UI_DAMAGE_H
#define MYY_UI_DAMAGE_H
#include "amoled_dma_plan.h"
#include "touch_model.h"
/* Original panel flush callback aligns starts down to even and inclusive
 * ends up to odd. Expand (never snap touch coordinates). Keep row payload
 * a multiple of 32 bytes for SPI2 AXI-GDMA. At right edge shift left.
 * All dimensions below are exclusive extents, not inclusive endpoints. */
#define MYY_UI_PATCH_MAX_W ((WIN_W + 1u + 15u) & ~15u)
#define MYY_UI_PATCH_MAX_H (WIN_H + 2u)
#define MYY_UI_PATCH_BYTES (MYY_UI_PATCH_MAX_W * MYY_UI_PATCH_MAX_H * 2u)
typedef struct {unsigned x,y,w,h;} myy_ui_damage;
static inline bool myy_ui_damage_for(int x,int y,myy_ui_damage *d){
    if(!d || x<0 || y<0 || x>(int)MYY_LCD_W-WIN_W || y>(int)MYY_LCD_H-WIN_H)return false;
    unsigned x0=(unsigned)x&~1u,y0=(unsigned)y&~1u;
    unsigned w=(((unsigned)x-x0+WIN_W)+15u)&~15u;
    unsigned h=(((unsigned)y-y0+WIN_H)+1u)&~1u;
    if(x0+w>MYY_LCD_W)x0=MYY_LCD_W-w;
    if(y0+h>MYY_LCD_H)y0=MYY_LCD_H-h;
    if((x0|y0|w|h)&1u || w>MYY_UI_PATCH_MAX_W || h>MYY_UI_PATCH_MAX_H ||
       (w*2u&31u) || x0>(unsigned)x || y0>(unsigned)y ||
       x0+w<(unsigned)x+WIN_W || y0+h<(unsigned)y+WIN_H)return false;
    *d=(myy_ui_damage){x0,y0,w,h};
    return true;
}
static inline bool myy_ui_damage_same(myy_ui_damage a,myy_ui_damage b){
    return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h;
}
#endif
