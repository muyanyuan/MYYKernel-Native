#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ui_render_mail.h"
static uint16_t bg[460*460],blur[460*460];
static uint8_t full[460*460*2],patch[460*460*2];
static void draw(myy_desktop_scene s,uint8_t *out){for(unsigned y=0;y<460;y++)myy_desktop_row(s,bg+460*y,blur+460*y,0,y,460,out+920*y);}
static unsigned taps(myy_desktop *d,unsigned x,unsigned y,uint32_t t){assert(myy_desktop_update(d,(myy_touch){true,x,y},t)==DESK_NONE);return myy_desktop_update(d,(myy_touch){false,x,y},t+40);}
static void gesture(myy_desktop *d,unsigned x,unsigned y,unsigned ex,unsigned ey,uint32_t t){assert(!myy_desktop_update(d,(myy_touch){true,x,y},t));assert(!myy_desktop_update(d,(myy_touch){true,ex,ey},t+20));assert(!myy_desktop_update(d,(myy_touch){false,ex,ey},t+40));}
static unsigned frames;
static void verify(myy_desktop_scene old,myy_desktop_scene s){
    myy_render_mail m={0};assert(myy_desktop_submit(&m,s,17));s.list_names[0][0]^=1;myy_desktop_scene t;uint32_t ms;assert(myy_desktop_take(&m,&t,&ms)&&ms==17);s.list_names[0][0]^=1;assert(!memcmp(s.list_names,t.list_names,sizeof s.list_names));
    draw(s,full);myy_ui_batch batches[4];unsigned nb=myy_desktop_batches(old,s,batches);assert(nb<=4);assert((nb!=0)==myy_desktop_dirty(old,s));
    for(unsigned k=0;k<nb;k++)for(unsigned j=0;j<batches[k].count;j++){myy_ui_damage q=batches[k].rect[j];unsigned n;assert(q.x+q.w<=460&&q.y+q.h<=460);assert(!((q.x|q.y|q.w|q.h)&1));assert(q.w*q.h*2<=MYY_UI_BATCH_BYTES&&myy_lcd_dma_count(q.w*q.h*2,&n));for(unsigned y=q.y;y<q.y+q.h;y++){
        unsigned z=y*460+q.x;uint8_t guard[DESK_W*2+2];memset(guard,0xcc,sizeof(guard));
        myy_desktop_row(t,bg+z,blur+z,q.x,y,q.w,guard+1);assert(guard[0]==0xcc&&guard[sizeof(guard)-1]==0xcc);memcpy(patch+2*z,guard+1,q.w*2);
    }}assert(!memcmp(full,patch,sizeof(full)));frames++;
}
int main(void){
    myy_desktop d;myy_desktop_init(&d);assert(taps(&d,230,150,100)==DESK_OPEN);assert(d.app==DESK_MUSIC);
    assert(taps(&d,80,280,200)==DESK_PREV);assert(taps(&d,280,340,300)==DESK_TONE);assert(taps(&d,380,340,400)==DESK_NEXT);
    assert(taps(&d,170,310,500)==DESK_NONE);assert(taps(&d,220,241,600)==DESK_NONE); /* progress disabled without a source */
    d.media_seekable=true;d.media_duration=300;assert(myy_desktop_update(&d,(myy_touch){true,84,240},650)==DESK_NONE);assert(myy_desktop_update(&d,(myy_touch){true,230,240},660)==DESK_NONE);myy_desktop_scene preview=myy_desktop_snapshot(&d,660);assert(preview.media_seconds==150&&preview.media_progress==500);assert(myy_desktop_update(&d,(myy_touch){false,380,240},670)==DESK_SEEK&&d.seek_pos==1000);d.media_seekable=false;
    gesture(&d,120,310,340,310,700);assert(d.app==DESK_MUSIC); /* drag across controls does not play/exit */
    d.key=1;d.key_at=750;assert(taps(&d,230,310,800)==DESK_TONE); /* volume feedback not modal */
    d.list_count=718;d.list_selected=515;assert(taps(&d,330,98,900)==DESK_NONE&&d.list_open&&d.list_base==512);
    assert(taps(&d,335,360,1000)==DESK_NONE&&d.list_base==516);
    assert(taps(&d,120,360,1100)==DESK_NONE&&d.list_base==512);
    gesture(&d,200,300,200,130,1200);assert(d.list_base==520); /* long swipe: two pages */
    gesture(&d,377,126,377,325,1300);assert(d.list_base==716);
    assert(taps(&d,335,360,1400)==DESK_NONE&&d.list_base==716);assert(taps(&d,200,250,1500)==DESK_NONE&&d.list_open); /* invalid row */
    assert(taps(&d,200,200,1600)==DESK_PICK&&d.list_pick==717&&!d.list_open);
    assert(taps(&d,330,98,1700)==DESK_NONE&&d.list_open&&d.list_base==716);assert(taps(&d,230,360,1750)==DESK_NONE&&d.list_base==512);assert(taps(&d,120,98,1800)==DESK_NONE&&!d.list_open);assert(taps(&d,120,98,1900)==DESK_BACK&&d.app==DESK_HOME);
    assert(taps(&d,230,235,2000)==DESK_OPEN&&d.app==DESK_SETTINGS);assert(taps(&d,230,225,2100)==DESK_ACCENT);assert(taps(&d,120,98,2200)==DESK_BACK);
    assert(taps(&d,230,150,2250)==DESK_OPEN);for(unsigned i=0;i<4;i++){assert(taps(&d,315,210,2260+50*i)==DESK_NONE&&d.play_mode==(i+1u)%4u);}
    strcpy(d.media_name,"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");d.title_index=99;d.list_selected=515;
    myy_desktop_scene title0=myy_desktop_snapshot(&d,2500),title1=myy_desktop_snapshot(&d,4050);assert(title0.media_name[0]=='A'&&title1.media_name[0]=='B');
    d.app=DESK_MUSIC;d.anim.from=d.anim.to=255;d.list_count=718;d.list_selected=515;d.list_base=512;d.list_open=true;
    strcpy(d.list_names[0],"TRACK 00513.WAV");strcpy(d.list_names[1],"??.FLAC");strcpy(d.list_names[2],"TRACK 00515.MP3");strcpy(d.list_names[3],"ABCDEFGHIJKLMNOPQRSTUVWX");
    myy_desktop_scene old={0};draw(old,patch);
    for(unsigned i=0;i<32;i++){
        d.list_open=(i/4u)%2u==0;d.list_count=i%7u?718:0;d.list_base=i%3u?512:716;d.list_selected=i+511;d.media_progress=i*31u;d.media_state=i%4u;d.accent=i%2u;d.key=i%3u;d.key_at=2300+i;d.volume=i%11u;d.list_names[0][0]=(char)('A'+i%26u);strcpy(d.media_name,"TRACK 00514.WAV");
        myy_desktop_scene s=myy_desktop_snapshot(&d,2300+i);verify(old,s);old=s;
    }
    /* Isolate every changing field, including count in list header. */
    myy_desktop_scene s=old;s.list_open=true;s.list_count=718;verify(old,s);old=s;
    s.list_count=719;verify(old,s);old=s;s.list_base=716;verify(old,s);old=s;s.list_selected=717;verify(old,s);old=s;s.list_names[3][0]='Z';verify(old,s);old=s;
    s.list_open=false;verify(old,s);old=s;s.media_progress=1000;myy_ui_batch one[4];assert(myy_desktop_batches(old,s,one)==1&&one[0].count==1);verify(old,s);old=s;
    s.play_mode=3;verify(old,s);old=s;
    s.volume=8;s.key=0;verify(old,s);old=s;
    s.media_seconds=123;s.media_duration=360;s.media_seekable=true;verify(old,s);old=s;
    s.media_state=4;s.media_seekable=false;verify(old,s);old=s;
    s.key=1;s.volume=10;verify(old,s);old=s;s.key=0;verify(old,s);old=s;s.media_state=2;verify(old,s);old=s;s.app=DESK_HOME;verify(old,s);
    printf("PASS accessible UI: touch targets, drag cancellation, list paging/rail, volume non-modal, %u exact partial/full frame comparisons, mailbox and DMA guards\n",frames);
}
