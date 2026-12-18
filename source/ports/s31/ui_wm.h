#ifndef MYY_UI_WM_H
#define MYY_UI_WM_H
#include "ui_glass.h"
#include "ui_te.h"
/* Two-layer native window manager. Static wallpaper blur is shared; lower
 * cards are composited in z order, not included in the wallpaper blur cache.
 * One finger owns either one card or a background swipe until release. */
#define MYY_WM_COUNT 2u
#define MYY_WM_OPEN 255u
#define MYY_WM_CLOSED 0u
#define MYY_WM_SMALL 192u
#define MYY_WM_SWIPE 55
#define MYY_WM_NONE 0u
#define MYY_WM_DOWN 1u
#define MYY_WM_DRAG 2u
#define MYY_WM_RELEASE 3u
#define MYY_WM_HIDE 4u
#define MYY_WM_SHOW 5u
#define MYY_WM_RAISE 6u
#define MYY_WM_CANCEL 7u

typedef struct {int x,y; unsigned scale,alpha;} myy_wm_view;
typedef struct {myy_wm_view view; myy_glass_anim scale,alpha;} myy_wm_card;
typedef struct {myy_wm_view view[MYY_WM_COUNT]; unsigned top;} myy_wm_scene;
typedef struct {
    myy_wm_card card[MYY_WM_COUNT];
    unsigned top;
    bool down;
    int grab,dx,dy,sx,sy;
} myy_wm;
static inline void myy_wm_init(myy_wm *w){
    *w=(myy_wm){.card={
        {{124,156,256,255},{256,256,0},{255,255,0}},
        {{218,228,256,255},{256,256,0},{255,255,0}}},.top=1,.grab=-1};
}
static inline void myy_wm_tick(myy_wm *w,uint32_t ms){
    for(unsigned i=0;i<MYY_WM_COUNT;i++){
        w->card[i].view.scale=myy_glass_scale(w->card[i].scale,ms);
        w->card[i].view.alpha=myy_glass_scale(w->card[i].alpha,ms);
        if((uint32_t)(ms-w->card[i].scale.start)>=MYY_GLASS_MS)w->card[i].scale.from=w->card[i].scale.to;
        if((uint32_t)(ms-w->card[i].alpha.start)>=MYY_GLASS_MS)w->card[i].alpha.from=w->card[i].alpha.to;
    }
}
static inline myy_wm_scene myy_wm_snapshot(const myy_wm *w){
    return (myy_wm_scene){{w->card[0].view,w->card[1].view},w->top};
}
static inline bool myy_wm_hit(myy_wm_view v,int x,int y){
    if(!v.alpha)return false;
    int width=(int)(WIN_W*v.scale/256u),height=(int)(WIN_H*v.scale/256u);
    return myy_glass_coverage(x-v.x-(WIN_W-width)/2,y-v.y-(WIN_H-height)/2,
                              width,height,(int)(14u*v.scale/256u))>=128u;
}
static inline bool myy_wm_animating(const myy_wm *w){
    for(unsigned i=0;i<MYY_WM_COUNT;i++)if(w->card[i].scale.to!=w->card[i].view.scale||
        w->card[i].alpha.to!=w->card[i].view.alpha)return true;
    return false;
}
static inline unsigned myy_wm_update(myy_wm *w,myy_touch t,uint32_t ms){
    myy_wm_tick(w,ms);
    if(t.down){
        if(!w->down){
            w->down=true;w->sx=(int)t.x;w->sy=(int)t.y;w->grab=-1;
            unsigned order[2]={w->top,1u-w->top};
            for(unsigned j=0;j<2;j++){
                unsigned i=order[j];myy_wm_card *c=&w->card[i];
                /* A closing card cannot acquire a new touch. */
                if(c->alpha.to==MYY_WM_CLOSED||!myy_wm_hit(c->view,w->sx,w->sy))continue;
                bool raise=w->top!=i;
                w->top=i;w->grab=(int)i;w->dx=w->sx-c->view.x;w->dy=w->sy-c->view.y;
                myy_glass_target(&c->scale,MYY_GLASS_PRESSED,ms);
                return raise?MYY_WM_RAISE:MYY_WM_DOWN;
            }
            return MYY_WM_DOWN;
        }
        if(w->grab>=0){
            myy_wm_view *v=&w->card[w->grab].view;
            int x=clamp((int)t.x-w->dx,460-WIN_W),y=clamp((int)t.y-w->dy,460-WIN_H);
            if(x!=v->x||y!=v->y){v->x=x;v->y=y;return MYY_WM_DRAG;}
        }
    }else if(w->down){
        w->down=false;
        if(w->grab>=0){
            myy_glass_target(&w->card[w->grab].scale,MYY_GLASS_FULL,ms);
            w->grab=-1;return MYY_WM_RELEASE;
        }
        int dx=(int)t.x-w->sx,dy=abs_delta((int)t.y,w->sy);
        /* Background left swipe dismisses card 1, right reopens it.
         * Horizontal dominance avoids interpreting vertical scroll as swipe. */
        if(abs_delta(dx,0)>=MYY_WM_SWIPE&&abs_delta(dx,0)>2*dy){
            myy_wm_card *c=&w->card[1];
            if(dx<0&&c->alpha.to!=MYY_WM_CLOSED){
                myy_glass_target(&c->alpha,MYY_WM_CLOSED,ms);
                myy_glass_target(&c->scale,MYY_WM_SMALL,ms);return MYY_WM_HIDE;
            }
            if(dx>0&&c->alpha.to!=MYY_WM_OPEN){
                w->top=1;
                myy_glass_target(&c->alpha,MYY_WM_OPEN,ms);
                myy_glass_target(&c->scale,MYY_GLASS_FULL,ms);return MYY_WM_SHOW;
            }
        }
        return MYY_WM_RELEASE;
    }
    return MYY_WM_NONE;
}
static inline void myy_wm_cancel(myy_wm *w,uint32_t ms){
    if(w->grab>=0)myy_glass_target(&w->card[w->grab].scale,MYY_GLASS_FULL,ms);
    w->grab=-1;w->down=false;
}
static inline bool myy_wm_view_changed(myy_wm_view a,myy_wm_view b){
    return (a.alpha||b.alpha)&&(a.x!=b.x||a.y!=b.y||a.scale!=b.scale||a.alpha!=b.alpha);
}
/* A z-order change alters only the raised card's footprint. A second
 * simultaneously animating card can generate a second batch; all batches
 * sample the same final scene, avoiding erasure of overlapping windows. */
static inline unsigned myy_wm_dirty(myy_wm_scene a,myy_wm_scene b){
    unsigned m=0;
    for(unsigned i=0;i<MYY_WM_COUNT;i++)if(myy_wm_view_changed(a.view[i],b.view[i]))m|=1u<<i;
    if(a.top!=b.top&&a.view[0].alpha&&a.view[1].alpha&&b.view[0].alpha&&b.view[1].alpha)m|=1u<<b.top;
    return m;
}
static inline uint16_t myy_wm_pixel(const myy_wm_scene *s,unsigned x,unsigned y,uint16_t bg,uint16_t blur){
    uint16_t c=bg;
    for(unsigned j=0;j<2;j++){
        unsigned i=j?s->top:1u-s->top;
        myy_wm_view v=s->view[i];int a=(int)x-v.x,b=(int)y-v.y;
        if(!v.alpha||a<0||b<0||a>=WIN_W||b>=WIN_H)continue;
        uint16_t tint=myy_glass_mix(blur,i?0xe5bc:0x651f,i?45u:32u);
        /* Shared wallpaper blur + a little of lower composited layer.
         * True dynamic lower-layer blur is explicitly deferred. */
        if(j&&c!=bg)tint=myy_glass_mix(tint,c,30u);
        uint16_t p=myy_glass_pixel(c,tint,a,b,v.scale);
        c=myy_glass_mix(c,p,v.alpha);
    }
    return c;
}
#endif
