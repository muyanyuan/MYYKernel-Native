#include "ui_wm_fast.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
static myy_wm_fast_lut lut;
static uint16_t bg[460],blur[460];
static uint8_t out[920];
static uint32_t rng=0x886341u;
static unsigned rand32(void){rng=rng*1664525u+1013904223u;return rng;}
static unsigned long long checked;
static void row(myy_wm_scene *s,unsigned y,unsigned x,unsigned n){
    myy_wm_fast_scene f=myy_wm_fast_prepare(s);
    memset(out,0x5a,sizeof out);
    myy_wm_fast_row(&lut,&f,bg+x,blur+x,x,y,n,out);
    for(unsigned i=0;i<n;i++){
        uint16_t got=(uint16_t)((unsigned)out[2*i]<<8|out[2*i+1]);
        uint16_t ref=myy_wm_pixel(s,x+i,y,bg[x+i],blur[x+i]);
        assert(got==ref);checked++;
    }
    for(unsigned i=n*2;i<sizeof out;i++)assert(out[i]==0x5a);
}
int main(void){
    myy_wm_fast_init(&lut);
    for(unsigned v=0;v<=16192;v++)assert(myy_wm_fast_div255(v)==v/255u);
    for(unsigned r=1;r<=14;r++)for(int h=2*(int)r+2;h<=2*(int)r+5;h++)
        for(int y=-1;y<=h;y++)for(int x=-1;x<=h+3;x++)
            assert(myy_wm_fast_coverage(&lut,x,y,h+3,h,(int)r)==myy_glass_coverage(x,y,h+3,h,(int)r));
    for(unsigned i=0;i<460;i++){bg[i]=(uint16_t)(rand32()>>16);blur[i]=(uint16_t)(rand32()>>16);}
    /* Every animation scale, both z orders, overlapping and clipped spans. */
    for(unsigned scale=192;scale<=256;scale++)for(unsigned top=0;top<2;top++){
        myy_wm_scene s={{{124,156,scale,255},{154,176,448-scale,128}},top};
        for(unsigned y=145;y<252;y++)row(&s,y,96,160);
        s.view[0].alpha=0;s.view[1].alpha=255;
        for(unsigned y=165;y<245;y++)row(&s,y,143,87);
    }
    for(unsigned k=0;k<1800;k++){
        myy_wm_scene s;
        unsigned ox=rand32()%365,oy=rand32()%397;
        s.view[0]=(myy_wm_view){(int)ox,(int)oy,192+rand32()%65,rand32()%256};
        s.view[1]=(myy_wm_view){(int)((ox+rand32()%75)%365),(int)((oy+rand32()%55)%397),192+rand32()%65,rand32()%256};
        s.top=(rand32()>>16)&1;
        unsigned y=(oy+rand32()%80)%460,x=rand32()%460,n=1+rand32()%(460-x);
        row(&s,y,x,n);
    }
    printf("PASS fast WM exact wire RGB565: %llu pixels, all 65 scales, clipping, opacity, z-order, coverage, guard bytes\n",checked);
}
