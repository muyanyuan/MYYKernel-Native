#include <assert.h>
#include <stdio.h>
#include "ui_glass.h"
#include "ui_damage.h"
int main(void){
    unsigned n=0;
    for(unsigned scale=MYY_GLASS_PRESSED;scale<=MYY_GLASS_FULL;scale++){
        for(int y=-2;y<WIN_H+2;y++)for(int x=-2;x<WIN_W+2;x++){
            uint16_t p=myy_glass_pixel(0x1020,0x6baf,x,y,scale);
            if(x<0||y<0||x>=WIN_W||y>=WIN_H)assert(p==0x1020);
            n++;
        }
    }
    myy_glass_anim a={256,256,0};
    myy_glass_target(&a,224,UINT32_MAX-70);
    unsigned old=256;
    for(unsigned i=0;i<=150;i++){unsigned v=myy_glass_scale(a,(UINT32_MAX-70u)+i);assert(v<=old&&v>=224);old=v;}
    assert(old==224);
    myy_glass_target(&a,256,100);
    for(unsigned i=0;i<=150;i++){unsigned v=myy_glass_scale(a,100+i);assert(v>=old&&v<=256);old=v;}
    assert(old==256);
    myy_glass_target(&a,224,300);
    unsigned mid=myy_glass_scale(a,345);
    myy_glass_target(&a,256,345);assert(myy_glass_scale(a,345)==mid);
    assert(myy_glass_mix(0,0xffff,0)==0);
    assert(myy_glass_mix(0,0xffff,255)==0xffff);
    assert(myy_glass_pixel(0,0x6baf,WIN_W/2,WIN_H/2,256)==0x6baf);
    printf("GLASS PASS pixels=%u monotonic animation, wrap and reversal\n",n);
}
