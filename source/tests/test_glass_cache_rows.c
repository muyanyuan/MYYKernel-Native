#include "render.h"
#include <assert.h>
#include <stdio.h>
static uint16_t bg[MG_MAX_DIM*MG_MAX_DIM],out[MG_MAX_DIM*MG_MAX_DIM],tile[MG_TILE_W*MG_TILE_H];
static mg_rgb lo[128*128],tmp[128*128];
static mg_glass_rows rows;
static unsigned total;
static void check(unsigned w,unsigned h,unsigned tint,unsigned alpha){
    mg_scene s;
    assert(mg_init(&s,w,h,lo,sizeof(lo),tmp,sizeof(tmp),3));
    uint32_t seed=12345u;
    for(unsigned i=0;i<w*h;i++){seed=seed*1664525u+1013904223u;bg[i]=(uint16_t)(seed>>16);}
    assert(mg_background(&s,bg,w*h));while(!mg_blur_step(&s,8)){}
    mg_layer l={.rect={0,0,w,h},.kind=MG_GLASS,.opacity=255,.tint_alpha=alpha,.color=tint};
    assert(mg_set_layer(&s,0,&l));mg_glass_rows_init(&rows);
    for(unsigned y=0;y<h;y++)assert(mg_glass_cache_row(&s,&rows,y,tint,alpha,out+y*w,w));
    for(unsigned y=h;y>0;y--)assert(mg_glass_cache_row(&s,&rows,y-1,tint,alpha,out+(y-1)*w,w));
    for(unsigned i=0;i<(unsigned)s.cols*s.rows;i++){
        mg_rect r;assert(mg_render_tile(&s,i,tile,MG_TILE_W*MG_TILE_H,&r));
        for(unsigned y=0;y<r.h;y++)for(unsigned x=0;x<r.w;x++){
            assert(out[(r.y+y)*w+r.x+x]==tile[y*r.w+x]);total++;
        }
    }
    assert(!mg_glass_cache_row(&s,&rows,h,tint,alpha,out,w));
    assert(!mg_glass_cache_row(&s,&rows,0,tint,alpha,out,w-1));
}
int main(void){
    check(460,460,0xbdf7,48);check(460,460,0xffff,0);check(460,460,0x1234,255);
    check(512,512,0x39e7,127);check(459,461,0x4b96,93);check(1,1,0,0);check(7,5,0xf81f,48);check(3,9,0x07e0,128);
    printf("PASS exact row glass cache: %u reference pixels, forward/reverse rows, odd dimensions, alpha boundaries\n",total);
    return 0;
}
