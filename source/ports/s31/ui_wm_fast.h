#ifndef MYY_UI_WM_FAST_H
#define MYY_UI_WM_FAST_H
#include "ui_wm.h"
/* Exact RGB565 renderer: same rounding, layer ordering and coverage as the
 * 0.08.7 reference. A tiny SRAM table caches only rounded-corner coverage.
 * Scene geometry is computed once, not for every pixel. */
#define MYY_FAST_R 14u
#define MYY_FAST_CORNER ((MYY_FAST_R+1u)*MYY_FAST_R*MYY_FAST_R)
typedef struct { uint8_t corner[MYY_FAST_CORNER]; } myy_wm_fast_lut;
typedef struct { int x,y,w,h,r; unsigned alpha,index; } myy_wm_fast_card;
typedef struct { myy_wm_fast_card card[2]; } myy_wm_fast_scene;
static inline void myy_wm_fast_init(myy_wm_fast_lut *t){
    for(unsigned r=1;r<=MYY_FAST_R;r++)for(unsigned y=0;y<r;y++)for(unsigned x=0;x<r;x++)
        t->corner[(r*MYY_FAST_R+y)*MYY_FAST_R+x]=(uint8_t)myy_glass_coverage((int)x,(int)y,2*(int)r+2,2*(int)r+2,(int)r);
}
static inline myy_wm_fast_scene myy_wm_fast_prepare(const myy_wm_scene *s){
    myy_wm_fast_scene o;
    for(unsigned j=0;j<2;j++){
        unsigned i=j?s->top:1u-s->top;myy_wm_view v=s->view[i];
        int w=(int)(WIN_W*v.scale/256u),h=(int)(WIN_H*v.scale/256u);
        o.card[j]=(myy_wm_fast_card){v.x+(WIN_W-w)/2,v.y+(WIN_H-h)/2,w,h,(int)(14u*v.scale/256u),v.alpha,i};
    }
    return o;
}
/* Exact floor(v/255) for our bounded nonnegative numerators (<=16192). */
static inline unsigned myy_wm_fast_div255(unsigned v){return (v+1u+(v>>8))>>8;}
static inline uint16_t myy_wm_fast_mix(uint16_t a,uint16_t b,unsigned t){
    if(!t||a==b)return a;
    if(t==255u)return b;
    unsigned u=255u-t;
    unsigned r=myy_wm_fast_div255((a>>11)*u+(b>>11)*t+127u);
    unsigned g=myy_wm_fast_div255(((a>>5)&63u)*u+((b>>5)&63u)*t+127u);
    unsigned z=myy_wm_fast_div255((a&31u)*u+(b&31u)*t+127u);
    return (uint16_t)((r<<11)|(g<<5)|z);
}
static inline unsigned myy_wm_fast_coverage(const myy_wm_fast_lut *t,int x,int y,int w,int h,int r){
    if(x<0||y<0||x>=w||y>=h)return 0;
    if((x>=r&&x<w-r)||(y>=r&&y<h-r))return 255;
    if(x>=w-r)x=w-1-x;
    if(y>=h-r)y=h-1-y;
    return t->corner[((unsigned)r*MYY_FAST_R+(unsigned)y)*MYY_FAST_R+(unsigned)x];
}
/* Render tightly packed wire-endian RGB565; all input coordinates refer to
 * the original 460px wallpaper. Each row is independent. No DMA ownership
 * changes here, the caller cleans the buffer only after all rows finish. */
__attribute__((optimize("O2"))) static inline void myy_wm_fast_row(const myy_wm_fast_lut *t,const myy_wm_fast_scene *s,
                                   const uint16_t *bg,const uint16_t *blur,
                                   unsigned x,unsigned y,unsigned n,uint8_t *out){
    for(unsigned i=0;i<n;i++){uint16_t c=bg[i];out[2*i]=(uint8_t)(c>>8);out[2*i+1]=(uint8_t)c;}
    for(unsigned j=0;j<2;j++){
        myy_wm_fast_card v=s->card[j];int ly=(int)y-v.y;
        if(!v.alpha||ly<0||ly>=v.h)continue;
        int first=v.x>(int)x?v.x:(int)x;
        int end=v.x+v.w<(int)(x+n)?v.x+v.w:(int)(x+n);
        if(first>=end)continue;
        unsigned highlight=0;
        int hfirst=0,hend=0;
        if(ly>=v.h/4&&ly<v.h/4+2){highlight=170;hfirst=v.w/4;hend=v.w*3/4;}
        else if(ly>=v.h*3/5&&ly<v.h*3/5+3){highlight=215;hfirst=v.w/3;hend=v.w*2/3;}
        unsigned tint_a=v.index?45u:32u;uint16_t tint_c=v.index?0xe5bc:0x651f;
        for(int px=first;px<end;px++){
            int lx=px-v.x;unsigned k=(unsigned)(px-(int)x);
            unsigned a=myy_wm_fast_coverage(t,lx,ly,v.w,v.h,v.r);
            if(!a)continue;
            uint16_t c=bg[k];
            if(j)c=(uint16_t)((unsigned)out[2*k]<<8|out[2*k+1]);
            uint16_t p=myy_wm_fast_mix(blur[k],tint_c,tint_a);
            if(j&&c!=bg[k])p=myy_wm_fast_mix(p,c,30u);
            unsigned inner=myy_wm_fast_coverage(t,lx-1,ly-1,v.w-2,v.h-2,v.r-1);
            if(inner<255u)p=myy_wm_fast_mix(p,0xffff,myy_wm_fast_div255((255u-inner)*110u));
            if(highlight&&lx>=hfirst&&lx<hend)p=myy_wm_fast_mix(p,0xffff,highlight);
            p=myy_wm_fast_mix(c,p,a);
            p=myy_wm_fast_mix(c,p,v.alpha);
            out[2*k]=(uint8_t)(p>>8);out[2*k+1]=(uint8_t)p;
        }
    }
}
#endif
