#ifndef MYY_UI_GLASS_H
#define MYY_UI_GLASS_H
#include <stdint.h>
#include <stdbool.h>
#include "touch_model.h"
/* Fixed outer damage footprint. Animated bounds never exceed it. */
#define MYY_GLASS_FULL 256u
#define MYY_GLASS_PRESSED 224u
#define MYY_GLASS_MS 150u
typedef struct {unsigned from,to;uint32_t start;} myy_glass_anim;
static inline unsigned myy_glass_scale(myy_glass_anim a,uint32_t now){
    unsigned t=now-a.start;
    if(t>=MYY_GLASS_MS)return a.to;
    /* Quadratic ease-out, bounded integer arithmetic. */
    unsigned d=MYY_GLASS_MS-t;
    unsigned den=MYY_GLASS_MS*MYY_GLASS_MS;
    return (a.to*(den-d*d)+a.from*d*d+den/2)/den;
}
static inline void myy_glass_target(myy_glass_anim *a,unsigned target,uint32_t now){
    if(a->to!=target){a->from=myy_glass_scale(*a,now);a->to=target;a->start=now;}
}
static inline uint16_t myy_glass_mix(uint16_t a,uint16_t b,unsigned t){
    unsigned u=255u-t;
    unsigned r=((a>>11)*u+(b>>11)*t+127u)/255u;
    unsigned g=(((a>>5)&63u)*u+((b>>5)&63u)*t+127u)/255u;
    unsigned z=((a&31u)*u+(b&31u)*t+127u)/255u;
    return (uint16_t)((r<<11)|(g<<5)|z);
}
static inline uint16_t myy_glass_rgb(unsigned r,unsigned g,unsigned b){
    return (uint16_t)(((r>>3)<<11)|((g>>2)<<5)|(b>>3));
}
static inline unsigned myy_glass_lobe(int x,int y,int cx,int cy,unsigned radius){
    int dx=x-cx,dy=y-cy;
    unsigned d=(unsigned)(dx*dx+dy*dy), rr=radius*radius;
    return d>=rr?0u:((rr-d)*255u/rr);
}
static inline uint16_t myy_glass_bg_mode(unsigned x,unsigned y,bool square){
    /* Generated wallpaper: no external asset, sharp detail to demonstrate real blur. */
    int dx=(int)x-230,dy=(int)y-230;
    unsigned r2=(unsigned)(dx*dx+dy*dy);
    unsigned fade=r2>=52900u?0u:(52900u-r2)*255u/52900u;
    uint16_t c=myy_glass_rgb(13+x*17u/459u,18+y*19u/459u,35+y*22u/459u);
    c=myy_glass_mix(c,0x34df,myy_glass_lobe(x,y,112,158,135));
    c=myy_glass_mix(c,0x9a77,myy_glass_lobe(x,y,330,260,156));
    c=myy_glass_mix(c,0x3c8c,myy_glass_lobe(x,y,190,354,124));
    if(((x+2*y)%59u)<2u)c=myy_glass_mix(c,0xc6df,78);
    if((x%38u)<2u&&(y%38u)<2u)c=myy_glass_mix(c,0xffff,150);
    return square?c:myy_glass_mix(0,c,fade>180u?255u:fade*255u/180u);
}
static inline uint16_t myy_glass_bg(unsigned x,unsigned y){return myy_glass_bg_mode(x,y,false);}
static inline unsigned myy_glass_coverage(int x,int y,int w,int h,int r){
    if(x<0||y<0||x>=w||y>=h)return 0;
    if((x>=r&&x<w-r)||(y>=r&&y<h-r))return 255;
    int cx=x<r?r:w-r,cy=y<r?r:h-r;
    unsigned hits=0;
    for(int j=1;j<=3;j+=2)for(int i=1;i<=3;i+=2){
        int dx=4*x+i-4*cx,dy=4*y+j-4*cy;
        hits+=(dx*dx+dy*dy<=16*r*r);
    }
    return (hits*255u+2u)/4u;
}
/* Cached blurred/tinted background sampled at screen coordinates, not a
 * translucent solid rectangle. The static bg is restored on old damage. */
static inline uint16_t myy_glass_pixel(uint16_t bg,uint16_t glass,int x,int y,unsigned scale){
    int w=(int)(WIN_W*scale/256u),h=(int)(WIN_H*scale/256u);
    int ox=(WIN_W-w)/2,oy=(WIN_H-h)/2;
    x-=ox;y-=oy;
    int r=(int)(14u*scale/256u);
    unsigned a=myy_glass_coverage(x,y,w,h,r);
    if(!a)return bg;
    uint16_t c=glass;
    unsigned inner=myy_glass_coverage(x-1,y-1,w-2,h-2,r-1);
    if(inner<255)c=myy_glass_mix(c,0xffff,(255-inner)*110u/255u);
    /* Small highlight and horizontal handle; both follow the animation. */
    if(y>=h/4&&y<h/4+2&&x>=w/4&&x<w*3/4)c=myy_glass_mix(c,0xffff,170);
    if(y>=h*3/5&&y<h*3/5+3&&x>=w/3&&x<w*2/3)c=myy_glass_mix(c,0xffff,215);
    return myy_glass_mix(bg,c,a);
}
#endif
