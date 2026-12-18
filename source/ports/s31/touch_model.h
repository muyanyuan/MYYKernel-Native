#ifndef MYY_TOUCH_MODEL_H
#define MYY_TOUCH_MODEL_H
#include <stdbool.h>
#include <stdint.h>
typedef struct {bool down; unsigned x,y;} myy_touch;
static inline bool myy_touch_decode(const uint8_t b[7], myy_touch *t){
    unsigned n=b[2]; if(n>1)return false;
    unsigned x=((unsigned)(b[3]&15)<<8)|b[4],y=((unsigned)(b[5]&15)<<8)|b[6];
    if(n&&(x>=460||y>=460))return false;
    *t=(myy_touch){n!=0,x,y};return true;
}
#define WIN_W 96
#define WIN_H 64
typedef struct {int x,y,dx,dy;bool down,drag;unsigned start_ms;int sx,sy;bool long_sent;} myy_window;
enum {MY_NONE,MY_DOWN,MY_MOVE,MY_TAP,MY_LONG,MY_SWIPE,MY_UP};
static inline int clamp(int n,int max){return n<0?0:n>max?max:n;}
static inline int abs_delta(int a,int b){return a>b?a-b:b-a;}
static inline unsigned myy_window_update(myy_window *w,myy_touch t,unsigned ms){
    if(t.down){
        if(!w->down){
            w->down=true;w->sx=(int)t.x;w->sy=(int)t.y;w->start_ms=ms;w->long_sent=false;
            w->drag=(int)t.x>=w->x&&(int)t.x<w->x+WIN_W&&(int)t.y>=w->y&&(int)t.y<w->y+WIN_H;
            w->dx=(int)t.x-w->x;w->dy=(int)t.y-w->y;return MY_DOWN;
        }
        if(w->drag){
            int x=clamp((int)t.x-w->dx,460-WIN_W),y=clamp((int)t.y-w->dy,460-WIN_H);
            if(x!=w->x||y!=w->y){w->x=x;w->y=y;return MY_MOVE;}
        }
        if(!w->long_sent&&ms-w->start_ms>=600&&abs_delta((int)t.x,w->sx)<12&&abs_delta((int)t.y,w->sy)<12){
            w->long_sent=true;return MY_LONG;
        }
    }else if(w->down){
        w->down=false;w->drag=false;
        if(w->long_sent)return MY_UP;
        /* release coordinates are not reliable: last valid point is supplied by caller */
        if(abs_delta((int)t.x,w->sx)>=35||abs_delta((int)t.y,w->sy)>=35)return MY_SWIPE;
        if(ms-w->start_ms<600)return MY_TAP;
        return MY_UP;
    }
    return MY_NONE;
}
#endif
