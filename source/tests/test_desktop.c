#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include "ui_render_mail.h"
#include "ui_scan.h"
static uint16_t bg[460*460],blur[460*460];
static uint8_t frame[460*460*2],ref[460*460*2],initial[460*460*2];
static void draw(myy_desktop_scene s,uint8_t *out){for(unsigned y=0;y<460;y++)myy_desktop_row(s,bg+460*y,blur+460*y,0,y,460,out+920*y);}
static unsigned tap(myy_desktop *d,unsigned x,unsigned y,uint32_t t){assert(myy_desktop_update(d,(myy_touch){true,x,y},t)==DESK_NONE);return myy_desktop_update(d,(myy_touch){false,x,y},t+20);}
static myy_render_mail mail;
static void *consume(void *unused){(void)unused;for(unsigned i=0;i<100000;i++){myy_desktop_scene s;uint32_t ms;while(!myy_desktop_take(&mail,&s,&ms)){}assert(s.app==i%4&&s.progress==i%256&&s.accent==i%2&&ms==i);myy_render_finish(&mail,(myy_render_stats){.frames=i},true);}return NULL;}
int main(void){
    myy_desktop d;myy_desktop_init(&d);
    assert(tap(&d,150,210,100)==DESK_OPEN);assert(myy_desktop_snapshot(&d,270).app==DESK_MUSIC);
    assert(myy_desktop_snapshot(&d,270).progress==255);assert(tap(&d,220,245,270)==DESK_TONE);assert(tap(&d,140,185,300)==DESK_BACK);assert(myy_desktop_snapshot(&d,470).app==DESK_HOME);
    assert(tap(&d,225,210,480)==DESK_OPEN);assert(myy_desktop_snapshot(&d,650).app==DESK_SETTINGS);
    assert(tap(&d,220,246,660)==DESK_ACCENT);assert(myy_desktop_snapshot(&d,680).accent==1);
    assert(myy_desktop_update(&d,(myy_touch){true,180,240},700)==DESK_NONE);
    assert(myy_desktop_update(&d,(myy_touch){true,280,241},720)==DESK_NONE);
    assert(myy_desktop_update(&d,(myy_touch){false,280,241},740)==DESK_BACK);
    assert(myy_desktop_snapshot(&d,900).app==DESK_HOME);
    assert(tap(&d,298,220,910)==DESK_OPEN);assert(myy_desktop_snapshot(&d,1080).app==DESK_ABOUT);
    myy_desktop_init(&d);assert(tap(&d,150,210,UINT32_MAX-40)==DESK_OPEN);assert(myy_desktop_snapshot(&d,25).progress>0);
    unsigned p=myy_desktop_snapshot(&d,45).progress;assert(tap(&d,140,180,25)==DESK_BACK);assert(myy_desktop_snapshot(&d,45).progress==p);assert(myy_desktop_snapshot(&d,196).app==DESK_HOME);
    myy_ui_batch b=myy_desktop_batch();assert(b.count==2);myy_scan_slot slot;assert(myy_scan_slot_for(&b,5365200,&slot));
    for(unsigned j=0;j<b.count;j++){myy_ui_damage a=b.rect[j];unsigned n;assert(!((a.x|a.y|a.w|a.h)&1));assert(a.x+a.w<=460&&a.y+a.h<=460);assert(myy_lcd_dma_count(a.w*a.h*2,&n));}
    for(unsigned i=0;i<460*460;i++){bg[i]=(uint16_t)(i*7919u);blur[i]=(uint16_t)(i*1337u+12u);}
    myy_desktop_scene home={0};draw(home,frame);memcpy(initial,frame,sizeof(frame));
    unsigned comparisons=0,scenes=0;
    for(unsigned a=1;a<=3;a++)for(unsigned accent=0;accent<2;accent++)for(unsigned k=0;k<=16;k++){
        myy_desktop_scene s={a,k==16?255:k*16,accent,0,0};draw(s,ref);
        for(unsigned j=0;j<b.count;j++){myy_ui_damage q=b.rect[j];for(unsigned y=q.y;y<q.y+q.h;y++){
            unsigned i=y*460+q.x;uint8_t guard[DESK_W*2+2];memset(guard,0xcc,sizeof(guard));
            myy_desktop_row(s,bg+i,blur+i,q.x,y,q.w,guard+1);assert(guard[0]==0xcc&&guard[sizeof(guard)-1]==0xcc);
            memcpy(frame+2*i,guard+1,q.w*2);}}
        assert(!memcmp(frame,ref,sizeof(frame)));comparisons+=460*460;scenes++;
    }
    draw(home,ref);assert(!memcmp(ref,initial,sizeof(ref)));
    for(unsigned y=DESK_Y;y<DESK_Y+DESK_H;y++){unsigned i=y*460+DESK_X;myy_desktop_row(home,bg+i,blur+i,DESK_X,y,DESK_W,frame+2*i);}
    assert(!memcmp(frame,initial,sizeof(frame)));comparisons+=460*460;scenes++;
    assert(myy_glass_bg_mode(0,0,true)!=0&&myy_glass_bg_mode(459,459,true)!=0);
    for(unsigned key=1;key<=5;key++)for(unsigned vol=0;vol<=30;vol+=15){
        myy_desktop_scene overlay={DESK_SETTINGS,255,0,vol,key};draw(overlay,ref);
        for(unsigned y=DESK_Y;y<DESK_Y+DESK_H;y++){unsigned i=y*460+DESK_X;myy_desktop_row(overlay,bg+i,blur+i,DESK_X,y,DESK_W,frame+2*i);}
        assert(!memcmp(frame,ref,sizeof(frame)));comparisons+=460*460;scenes++;
        for(unsigned y=DESK_Y;y<DESK_Y+DESK_H;y++){unsigned i=y*460+DESK_X;myy_desktop_row(home,bg+i,blur+i,DESK_X,y,DESK_W,frame+2*i);}
        assert(!memcmp(frame,initial,sizeof(frame)));comparisons+=460*460;scenes++;
    }
    pthread_t worker;assert(!pthread_create(&worker,NULL,consume,NULL));for(unsigned i=0;i<100000;i++){
        while(!myy_desktop_submit(&mail,(myy_desktop_scene){i%4,i%256,i%2,0,0},i)){}
        myy_render_stats r;while(!myy_render_collect(&mail,&r)){}assert(r.frames==i);}
    assert(!pthread_join(worker,NULL));
    printf("PASS desktop open/back/swipe/accent/reversal/wrap; %u scenes, %u full-frame pixel comparisons, 100000 desktop mailbox exchanges, DMA and scan plan\n",scenes,comparisons);
}
