#include "ui_wm.h"
#include <assert.h>
#include <stdio.h>
static uint16_t panel[460*460];
static unsigned updates,patches,pixels;
static uint16_t pixel(const myy_wm_scene *s,unsigned x,unsigned y){
    uint16_t bg=(uint16_t)(x*37u+y*97u),blur=(uint16_t)(x*3u+y*71u);
    return myy_wm_pixel(s,x,y,bg,blur);
}
static void verify(myy_wm_scene old,myy_wm_scene new){
    unsigned dirty=myy_wm_dirty(old,new);
    for(unsigned k=0;k<2;k++)if(dirty&(1u<<k)){
        myy_ui_damage a,b;myy_ui_batch batch;
        assert(myy_ui_damage_for(old.view[k].x,old.view[k].y,&a));
        assert(myy_ui_damage_for(new.view[k].x,new.view[k].y,&b));
        assert(myy_ui_batch_for(a,b,&batch));
        for(unsigned i=0;i<batch.count;i++){
            myy_ui_damage d=batch.rect[i];unsigned n;
            assert(!(d.x%2||d.y%2||d.w%16||d.h%2));
            assert(d.x+d.w<=460&&d.y+d.h<=460);
            assert(myy_lcd_dma_count(d.w*d.h*2u,&n));
            for(unsigned y=d.y;y<d.y+d.h;y++)for(unsigned x=d.x;x<d.x+d.w;x++)panel[y*460+x]=pixel(&new,x,y);
            patches++;
        }
    }
    for(unsigned y=0;y<460;y++)for(unsigned x=0;x<460;x++)assert(panel[y*460+x]==pixel(&new,x,y));
    updates++;pixels+=460*460;
}
static unsigned step(myy_wm *w,bool down,unsigned x,unsigned y,uint32_t ms){
    myy_wm_scene old=myy_wm_snapshot(w);
    unsigned ev=myy_wm_update(w,(myy_touch){down,x,y},ms);
    myy_wm_tick(w,ms);
    verify(old,myy_wm_snapshot(w));return ev;
}
int main(void){
    myy_wm w;myy_wm_init(&w);
    myy_wm_scene init=myy_wm_snapshot(&w);
    for(unsigned y=0;y<460;y++)for(unsigned x=0;x<460;x++)panel[y*460+x]=pixel(&init,x,y);
    assert(!myy_wm_hit(init.view[0],124,156));
    assert(myy_wm_hit(init.view[0],172,188));
    assert(step(&w,true,172,188,10)==MYY_WM_RAISE);
    assert(w.grab==0&&w.top==0);
    assert(step(&w,true,260,250,30)==MYY_WM_DRAG);
    assert(w.card[1].view.x==218&&w.card[1].view.y==228);
    assert(step(&w,false,260,250,40)==MYY_WM_RELEASE);
    /* Overlap: top receives input. Press during recovery. */
    assert(step(&w,true,260,250,50)==MYY_WM_DOWN);assert(w.grab==0);
    step(&w,true,459,459,65);assert(w.card[0].view.x==364&&w.card[0].view.y==396);
    step(&w,false,459,459,70);
    assert(step(&w,true,266,260,80)==MYY_WM_RAISE);assert(w.grab==1);
    step(&w,true,40,40,95);step(&w,false,40,40,100);
    /* Background gestures: vertical and short moves do not close. */
    step(&w,true,240,340,110);step(&w,false,235,120,125);assert(w.card[1].alpha.to==255);
    step(&w,true,300,200,130);step(&w,false,260,200,140);assert(w.card[1].alpha.to==255);
    step(&w,true,310,200,150);assert(step(&w,false,180,200,170)==MYY_WM_HIDE);
    for(unsigned t=180;t<330;t+=15)step(&w,false,180,200,t);
    step(&w,false,180,200,330);assert(w.card[1].view.alpha==0);
    step(&w,true,130,200,340);assert(step(&w,false,280,200,350)==MYY_WM_SHOW);
    /* Reverse while opening, then reopen. */
    step(&w,true,310,200,360);assert(step(&w,false,180,200,370)==MYY_WM_HIDE);
    step(&w,true,130,200,380);assert(step(&w,false,280,200,390)==MYY_WM_SHOW);
    for(unsigned t=400;t<=550;t+=10)step(&w,false,280,200,t);
    assert(w.card[1].view.alpha==255&&w.card[1].view.scale==256);
    /* Move both cards to overlap and change z order. */
    step(&w,true,48,32,560);step(&w,true,230,230,575);step(&w,false,230,230,580);
    step(&w,true,410,428,590);step(&w,true,205,215,600);step(&w,false,205,215,610);
    step(&w,true,252,240,620);step(&w,false,252,240,630);
    /* Cancel stale input after I2C failures, no accidental gesture. */
    myy_wm_scene prev=myy_wm_snapshot(&w);myy_wm_cancel(&w,640);myy_wm_tick(&w,800);verify(prev,myy_wm_snapshot(&w));assert(!w.down&&w.grab==-1);
    /* Timer wrap with active animation. */
    myy_glass_target(&w.card[0].scale,224,UINT32_MAX-30);prev=myy_wm_snapshot(&w);myy_wm_tick(&w,20);verify(prev,myy_wm_snapshot(&w));
    prev=myy_wm_snapshot(&w);myy_wm_tick(&w,200);verify(prev,myy_wm_snapshot(&w));assert(w.card[0].view.scale==224);
    /* Deterministic random moves and z-order changes, with arbitrary
       simultaneous opacity changes, exercise dirty coverage independently. */
    uint32_t seed=0x87abcd;
    for(unsigned k=0;k<120;k++){
        prev=myy_wm_snapshot(&w);
        seed=1664525u*seed+1013904223u;unsigned i=seed&1u;
        seed=1664525u*seed+1013904223u;w.card[i].view.x=(int)(seed%365u);
        seed=1664525u*seed+1013904223u;w.card[i].view.y=(int)(seed%397u);
        seed=1664525u*seed+1013904223u;w.card[i].view.scale=192u+seed%65u;
        seed=1664525u*seed+1013904223u;w.card[i].view.alpha=seed%256u;
        w.top=(seed>>9)&1u;verify(prev,myy_wm_snapshot(&w));
    }
    printf("PASS WM %u scene transitions, %u DMA patches, %u full-frame reference pixel comparisons\n",updates,patches,pixels);
}
