#ifndef MYY_UI_DESKTOP_H
#define MYY_UI_DESKTOP_H
#include "ui_wm_fast.h"
#include "key_model.h"
#ifndef MYY_NORMAL_PLAYER
#define MYY_NORMAL_PLAYER 0
#endif
/* Native launcher. All mutable pixels lie in a fixed central viewport.
 * Normal mode uses multiple bounded bands; diagnostic mode retains two patches. */
#if MYY_NORMAL_PLAYER
#define DESK_X 70u
#define DESK_Y 70u
#define DESK_W 320u
#define DESK_H 320u
#define DESK_STRIP 40u
#else
#define DESK_X 118u
#define DESK_Y 178u
#define DESK_W 224u
#define DESK_H 104u
#define DESK_STRIP 52u
#endif
#define DESK_BYTES (DESK_W*DESK_STRIP*2u)
enum {DESK_HOME,DESK_MUSIC,DESK_SETTINGS,DESK_ABOUT};
enum {DESK_NONE,DESK_OPEN,DESK_BACK,DESK_ACCENT,DESK_TONE,DESK_PREV,DESK_NEXT,DESK_PICK,DESK_SEEK,DESK_FILTER,DESK_GAIN,DESK_EQ,DESK_BAL};
#if MYY_NORMAL_PLAYER
#define DESK_LIST_ROWS 4u
#else
#define DESK_LIST_ROWS 3u
#endif
#define DESK_NAME_CHARS 25u
#define DESK_TITLE_CHARS 97u
typedef struct {unsigned app,progress,accent,volume,key,dac_filter,hp_gain,eq_preset,balance;
#if MYY_NORMAL_PLAYER
unsigned media_progress,media_state,media_seconds,media_duration,play_mode;
bool media_seekable;
unsigned list_count,list_base,list_selected;bool list_open;
char list_names[DESK_LIST_ROWS][DESK_NAME_CHARS],media_name[DESK_NAME_CHARS];
#endif
} myy_desktop_scene;
typedef struct {unsigned app,accent,volume,key,dac_filter,hp_gain,eq_preset,balance;uint32_t key_at;bool down,moved;int sx,sy;uint32_t start;myy_glass_anim anim;
#if MYY_NORMAL_PLAYER
unsigned media_progress,media_state,media_seconds,media_duration,play_mode;
bool media_seekable;
unsigned list_count,list_base,list_selected;bool list_open;
char list_names[DESK_LIST_ROWS][DESK_NAME_CHARS],media_name[DESK_TITLE_CHARS];
#endif
 #if MYY_NORMAL_PLAYER
unsigned list_pick,seek_pos,seek_index;
bool seek_drag,list_seen;
unsigned title_index;uint32_t title_at;
#endif
} myy_desktop;
static inline void myy_desktop_init(myy_desktop *d){*d=(myy_desktop){.volume=MYY_NORMAL_PLAYER?12u:15u};}
static inline myy_desktop_scene myy_desktop_snapshot(myy_desktop *d,uint32_t ms){
    unsigned p=myy_glass_scale(d->anim,ms);
    if((uint32_t)(ms-d->anim.start)>=MYY_GLASS_MS)d->anim.from=d->anim.to;
    if(!p&&!d->anim.to)d->app=DESK_HOME;
    if(d->key&&(uint32_t)(ms-d->key_at)>=1200u)d->key=0;
#if MYY_NORMAL_PLAYER
    if(!d->down||!d->media_seekable||d->seek_index!=d->list_selected)d->seek_drag=false;
#endif
    myy_desktop_scene s={.app=d->app,.progress=p,.accent=d->accent,.volume=d->volume,.key=d->key,.dac_filter=d->dac_filter,.hp_gain=d->hp_gain,.eq_preset=d->eq_preset,.balance=d->balance
#if MYY_NORMAL_PLAYER
        ,.play_mode=d->play_mode,.media_progress=d->seek_drag?d->seek_pos:d->media_progress,.media_state=d->media_state,.media_seconds=d->seek_drag?(unsigned)((uint64_t)d->media_duration*d->seek_pos/1000u):d->media_seconds,.media_duration=d->media_duration,.media_seekable=d->media_seekable,.list_count=d->list_count,.list_base=d->list_base,.list_selected=d->list_selected,.list_open=d->list_open
#endif
    };
#if MYY_NORMAL_PLAYER
    if(d->title_index!=d->list_selected||d->app!=DESK_MUSIC||d->list_open){d->title_index=d->list_selected;d->title_at=ms;}
    unsigned len=0;while(len<DESK_TITLE_CHARS-1u&&d->media_name[len])len++;
    unsigned offset=0,span=len>=DESK_NAME_CHARS?len-(DESK_NAME_CHARS-1u):0u;
    uint32_t elapsed=ms-d->title_at;
    if(span&&elapsed>=1200u){offset=((elapsed-1200u)/350u)%(span+5u);if(offset>span)offset=span;}
    for(unsigned i=0;i<DESK_NAME_CHARS;i++){
        s.media_name[i]=i<DESK_NAME_CHARS-1u&&offset+i<len?d->media_name[offset+i]:0;
        for(unsigned j=0;j<DESK_LIST_ROWS;j++)s.list_names[j][i]=d->list_names[j][i];
    }
#endif
    return s;
}
#if MYY_NORMAL_PLAYER
/* Eight aligned 320x40 bands, 25600 bytes each. Progress/key updates
 * use just their own bands; page changes repaint the fixed viewport. */
static inline unsigned desk_normal_mask(myy_desktop_scene a,myy_desktop_scene b){
    if(a.app!=b.app||a.list_open!=b.list_open||a.accent!=b.accent||a.dac_filter!=b.dac_filter||a.hp_gain!=b.hp_gain||a.eq_preset!=b.eq_preset||a.balance!=b.balance)return 255u;
    unsigned mask=0;
    if(b.app==DESK_MUSIC){
        if(b.list_open){
            if(a.list_count!=b.list_count)mask|=255u;
            if(a.list_base!=b.list_base||a.list_selected!=b.list_selected||a.media_state!=b.media_state)mask|=0xfeu;
            for(unsigned j=0;j<DESK_LIST_ROWS;j++)for(unsigned i=0;i<DESK_NAME_CHARS;i++)if(a.list_names[j][i]!=b.list_names[j][i])mask|=0x7eu;
        }else{
            if(a.list_count!=b.list_count||a.list_selected!=b.list_selected)mask|=0x06u;
            for(unsigned i=0;i<DESK_NAME_CHARS;i++)if(a.media_name[i]!=b.media_name[i])mask|=0x06u;
            if(a.media_state!=b.media_state)mask|=0x78u;
            if(a.play_mode!=b.play_mode)mask|=0x08u;
            if(a.media_progress!=b.media_progress||a.media_seconds!=b.media_seconds||a.media_duration!=b.media_duration||a.media_seekable!=b.media_seekable)mask|=0x10u;
        }
    }
    if(!b.list_open&&(a.key!=b.key||((b.key||b.app==DESK_MUSIC)&&a.volume!=b.volume)))mask|=128u;
    return mask;
}
static inline bool myy_desktop_dirty(myy_desktop_scene a,myy_desktop_scene b){return desk_normal_mask(a,b)!=0;}
#else
static inline bool myy_desktop_dirty(myy_desktop_scene a,myy_desktop_scene b){
#if MYY_NORMAL_PLAYER
    if(b.app==DESK_MUSIC){
        if((!b.list_open&&(a.media_progress!=b.media_progress||a.media_state!=b.media_state))||(b.list_open&&!b.list_count&&a.media_state!=b.media_state)||a.list_count!=b.list_count||a.list_base!=b.list_base||a.list_selected!=b.list_selected||a.list_open!=b.list_open)return true;
        for(unsigned i=0;i<DESK_NAME_CHARS;i++){if(a.media_name[i]!=b.media_name[i])return true;for(unsigned j=0;j<DESK_LIST_ROWS;j++)if(a.list_names[j][i]!=b.list_names[j][i])return true;}
    }
#endif
    return
        a.app!=b.app||a.progress!=b.progress||a.accent!=b.accent||a.key!=b.key||(b.key&&a.volume!=b.volume);
}
#endif
static inline bool myy_desktop_animating(myy_desktop *d,uint32_t ms){return myy_glass_scale(d->anim,ms)!=d->anim.to;}
static inline unsigned myy_desktop_hit(int x,int y){
    if(y<188||y>=270)return DESK_HOME;
    for(unsigned i=0;i<3;i++)if(x>=124+(int)i*72&&x<188+(int)i*72)return i+1;
    return DESK_HOME;
}
#if MYY_NORMAL_PLAYER
/* Normal player: one clear action per touch, no animation lockout.
 * All targets use the same geometry as the renderer. */
enum {N_NONE,N_BACK,N_LIST,N_PREV,N_PLAY,N_NEXT,N_PAGE_PREV,N_PAGE_NEXT,N_RAIL,N_ROW0,N_ROW1,N_ROW2,N_ROW3,N_MUSIC,N_SETUP,N_ABOUT,N_ACCENT,N_SEEK,N_MODE,N_NOW,N_FILTER,N_GAIN,N_EQ,N_BAL};
static inline unsigned desk_normal_hit(const myy_desktop *d,int x,int y){
    if(d->app==DESK_HOME){
        if(x>=86&&x<374){if(y>=122&&y<190)return N_MUSIC;if(y>=204&&y<272)return N_SETUP;if(y>=286&&y<354)return N_ABOUT;}
        return N_NONE;
    }
    if(x>=76&&x<164&&y>=76&&y<120)return N_BACK;
    if(d->app==DESK_MUSIC){
        if(d->list_open){
            if(x>=366&&x<390&&y>=126&&y<326)return N_RAIL;
            if(x>=76&&x<358&&y>=126&&y<326)return N_ROW0+(unsigned)(y-126)/50u;
            if(y>=338&&y<382){if(x>=76&&x<174)return N_PAGE_PREV;if(x>=286&&x<384)return N_PAGE_NEXT;if(x>=174&&x<286)return N_NOW;}
        }else{
            if(x>=286&&x<384&&y>=76&&y<120)return N_LIST;
            if(x>=254&&x<384&&y>=190&&y<230)return N_MODE;
            if(d->media_seekable&&x>=76&&x<384&&y>=230&&y<274)return N_SEEK;
            if(y>=278&&y<346){if(x>=76&&x<166)return N_PREV;if(x>=174&&x<286)return N_PLAY;if(x>=294&&x<384)return N_NEXT;}
        }
    }else if(d->app==DESK_SETTINGS){
        if(y>=144&&y<200){if(x>=76&&x<224)return N_ACCENT;if(x>=236&&x<384)return N_GAIN;}
        if(y>=232&&y<288&&x>=76&&x<384)return N_FILTER;
        if(y>=320&&y<376){if(x>=76&&x<224)return N_EQ;if(x>=236&&x<384)return N_BAL;}
    }
    return N_NONE;
}
static inline unsigned desk_list_last(const myy_desktop *d){return d->list_count?((d->list_count-1u)/DESK_LIST_ROWS)*DESK_LIST_ROWS:0;}
static inline void desk_list_page(myy_desktop *d,int pages){
    int base=(int)d->list_base+pages*(int)DESK_LIST_ROWS;
    d->list_base=(unsigned)clamp(base,(int)desk_list_last(d));
}
static inline void desk_list_rail(myy_desktop *d,int y){
    unsigned pos=(unsigned)clamp(y-126,199),last=desk_list_last(d)/DESK_LIST_ROWS;
    d->list_base=((last*pos+99u)/199u)*DESK_LIST_ROWS;
}
static inline unsigned desk_seek_pos(int x){return (unsigned)clamp(x-84,292)*1000u/292u;}
static inline unsigned myy_desktop_update(myy_desktop *d,myy_touch t,uint32_t ms){
    (void)myy_desktop_snapshot(d,ms);
    if(t.down){
        if(!d->down){d->down=true;d->moved=false;d->sx=(int)t.x;d->sy=(int)t.y;d->start=ms;d->seek_drag=desk_normal_hit(d,d->sx,d->sy)==N_SEEK;d->seek_index=d->list_selected;}
        else if(abs_delta((int)t.x,d->sx)>16||abs_delta((int)t.y,d->sy)>16)d->moved=true;
        if(d->seek_drag)d->seek_pos=desk_seek_pos((int)t.x);
        if(d->app==DESK_MUSIC&&d->list_open&&desk_normal_hit(d,d->sx,d->sy)==N_RAIL)desk_list_rail(d,(int)t.y);
        return DESK_NONE;
    }
    if(!d->down)return DESK_NONE;
    d->down=false;
    if(d->seek_drag){d->seek_drag=false;if(d->media_seekable&&d->seek_index==d->list_selected){d->seek_pos=desk_seek_pos((int)t.x);return DESK_SEEK;}return DESK_NONE;}
    int dx=(int)t.x-d->sx,dy=(int)t.y-d->sy;
    unsigned first=desk_normal_hit(d,d->sx,d->sy),last=desk_normal_hit(d,(int)t.x,(int)t.y);
    bool tap=!d->moved&&abs_delta(dx,0)<=16&&abs_delta(dy,0)<=16&&first==last&&(uint32_t)(ms-d->start)<800u;
    if(d->app==DESK_MUSIC&&d->list_open&&first==N_RAIL){desk_list_rail(d,(int)t.y);return DESK_NONE;}
    /* Right swipe only from the left edge, not from a playback control. */
    bool back=(tap&&first==N_BACK)||(d->app!=DESK_HOME&&d->sx<76&&dx>=70&&dx>2*abs_delta(dy,0));
    if(back){if(d->list_open){d->list_open=false;return DESK_NONE;}d->app=DESK_HOME;d->anim=(myy_glass_anim){0,0,ms};return DESK_BACK;}
    if(d->app==DESK_MUSIC&&d->list_open){
        if(first>=N_ROW0&&first<=N_ROW3&&abs_delta(dy,0)>=28&&abs_delta(dy,0)>abs_delta(dx,0)){
            int pages=1+(abs_delta(dy,0)-28)/75;desk_list_page(d,dy<0?pages:-pages);return DESK_NONE;
        }
        if(!tap)return DESK_NONE;
        if(first==N_PAGE_PREV)desk_list_page(d,-1);
        else if(first==N_PAGE_NEXT)desk_list_page(d,1);
        else if(first==N_NOW)d->list_base=(d->list_selected/DESK_LIST_ROWS)*DESK_LIST_ROWS;
        else if(first>=N_ROW0&&first<=N_ROW3){unsigned pick=d->list_base+first-N_ROW0;if(pick<d->list_count){d->list_pick=pick;d->list_open=false;return DESK_PICK;}}
        return DESK_NONE;
    }
    if(!tap)return DESK_NONE;
    if(first==N_MUSIC||first==N_SETUP||first==N_ABOUT){d->app=first==N_MUSIC?DESK_MUSIC:first==N_SETUP?DESK_SETTINGS:DESK_ABOUT;d->anim=(myy_glass_anim){255,255,ms};return DESK_OPEN;}
    if(first==N_LIST){d->list_open=true;if(!d->list_seen)d->list_base=(d->list_selected/DESK_LIST_ROWS)*DESK_LIST_ROWS;d->list_seen=true;if(d->list_base>desk_list_last(d))d->list_base=desk_list_last(d);return DESK_NONE;}
    if(first==N_MODE){d->play_mode=(d->play_mode+1u)%4u;return DESK_NONE;}
    if(first==N_PREV)return DESK_PREV;
    if(first==N_PLAY)return DESK_TONE;
    if(first==N_NEXT)return DESK_NEXT;
    if(first==N_ACCENT){d->accent^=1u;return DESK_ACCENT;}
    if(first==N_FILTER){d->dac_filter=(d->dac_filter+1u)%5u;return DESK_FILTER;}
    if(first==N_GAIN){d->hp_gain=(d->hp_gain+1u)%4u;return DESK_GAIN;}
    if(first==N_EQ){d->eq_preset=(d->eq_preset+1u)%6u;return DESK_EQ;}
    if(first==N_BAL){d->balance=(d->balance+1u)%13u;return DESK_BAL;}
    return DESK_NONE;
}
#else
static inline unsigned myy_desktop_update(myy_desktop *d,myy_touch t,uint32_t ms){
    (void)myy_desktop_snapshot(d,ms);
    if(t.down){
        if(!d->down){d->down=true;d->moved=false;d->sx=(int)t.x;d->sy=(int)t.y;d->start=ms;}
        else if(abs_delta((int)t.x,d->sx)>12||abs_delta((int)t.y,d->sy)>12)d->moved=true;
        return DESK_NONE;
    }
    if(!d->down)return DESK_NONE;
    d->down=false;
    int dx=(int)t.x-d->sx,dy=(int)t.y-d->sy;
    bool tap=!d->moved&&abs_delta(dx,0)<=12&&abs_delta(dy,0)<=12&&(uint32_t)(ms-d->start)<600u;
    if(d->app!=DESK_HOME){
#if MYY_NORMAL_PLAYER
        if(d->app==DESK_MUSIC&&d->anim.to==255&&myy_glass_scale(d->anim,ms)==255){
            if(d->list_open){
                if((dx>=55&&dx>2*abs_delta(dy,0))||(tap&&t.x>=124&&t.x<176&&t.y>=178&&t.y<210)){d->list_open=false;return DESK_NONE;}
                if(d->list_count){
                    unsigned last=((d->list_count-1u)/DESK_LIST_ROWS)*DESK_LIST_ROWS;
                    if(d->sx>=324&&d->sx<342&&d->sy>=211&&d->sy<277){
                        int y=(int)t.y-211;if(y<0)y=0;if(y>65)y=65;
                        d->list_base=((last/DESK_LIST_ROWS)*(unsigned)y/65u)*DESK_LIST_ROWS;
                    }else if(abs_delta(dy,0)>=25&&abs_delta(dy,0)>abs_delta(dx,0)){
                        if(dy<0)d->list_base=d->list_base<last?d->list_base+DESK_LIST_ROWS:last;
                        else d->list_base=d->list_base>=DESK_LIST_ROWS?d->list_base-DESK_LIST_ROWS:0;
                    }else if(tap&&t.x>=132&&t.x<324&&t.y>=211&&t.y<277){
                        unsigned pick=d->list_base+((unsigned)t.y-211u)/22u;
                        if(pick<d->list_count){d->list_pick=pick;d->list_open=false;return DESK_PICK;}
                    }
                }return DESK_NONE;
            }
            if(tap&&t.x>=280&&t.x<340&&t.y>=178&&t.y<210){d->list_open=true;d->list_base=(d->list_selected/DESK_LIST_ROWS)*DESK_LIST_ROWS;return DESK_NONE;}
        }
#endif
        /* Right swipe or fixed back target. No hardware setting is changed. */
        if((dx>=55&&dx>2*abs_delta(dy,0))||(tap&&t.x>=124&&t.x<176&&t.y>=178&&t.y<210)){
            if(d->anim.to){myy_glass_target(&d->anim,0,ms);return DESK_BACK;}
        }else if(tap&&d->app==DESK_MUSIC&&d->anim.to==255&&myy_glass_scale(d->anim,ms)==255&&t.x>=144&&t.x<316&&t.y>=220&&t.y<268){
#if MYY_NORMAL_PLAYER
            if(t.x<192)return DESK_PREV;
            if(t.x>=268)return DESK_NEXT;
#endif
            return DESK_TONE;
        }else if(tap&&d->app==DESK_SETTINGS&&d->anim.to==255&&t.x>=144&&t.x<316&&t.y>=220&&t.y<268){
            d->accent^=1u;return DESK_ACCENT;
        }
        return DESK_NONE;
    }
    if(tap){unsigned app=myy_desktop_hit((int)t.x,(int)t.y);if(app){d->app=app;myy_glass_target(&d->anim,255,ms);return DESK_OPEN;}}
    return DESK_NONE;
}
#endif
static inline void myy_desktop_key(myy_desktop *d,unsigned key,uint32_t ms){
    if(!key)return;
    int v=(int)d->volume+(key==KEY_UP_SHORT?1:key==KEY_DOWN_SHORT?-1:key==KEY_DOWN_LONG?-10:0);
    d->volume=(unsigned)(v<0?0:v>60?60:v);d->key=key;d->key_at=ms;
}
static inline myy_ui_batch myy_desktop_batch(void){return (myy_ui_batch){{{DESK_X,DESK_Y,DESK_W,DESK_STRIP},{DESK_X,DESK_Y+DESK_STRIP,DESK_W,DESK_STRIP}},2};}
static inline unsigned myy_desktop_batches(myy_desktop_scene a,myy_desktop_scene b,myy_ui_batch out[4]){
#if MYY_NORMAL_PLAYER
    unsigned mask=desk_normal_mask(a,b),n=0;
    for(unsigned i=0;i<8;i++)if(mask&(1u<<i)){
        unsigned j=n/2u,k=n%2u;
        if(!k)out[j].count=0;
        out[j].rect[k]=(myy_ui_damage){DESK_X,DESK_Y+i*DESK_STRIP,DESK_W,DESK_STRIP};out[j].count++;n++;
    }
    return (n+1u)/2u;
#else
    if(!myy_desktop_dirty(a,b))return 0;
    out[0]=myy_desktop_batch();return 1;
#endif
}
/* Small embedded 5x7 upper-case bitmap font; no font partition writes. */
static const uint8_t desk_font[36][7]={
{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14}};
static inline unsigned desk_glyph(char c,unsigned y){
    if(c>='A'&&c<='Z')return desk_font[c-'A'][y];
    if(c>='0'&&c<='9')return desk_font[26+c-'0'][y];
    if(c>='a'&&c<='z')return desk_font[c-'a'][y];
    if(c=='?')return (const uint8_t[7]){14,17,1,2,4,0,4}[y];
    if(c=='_')return y==6?31u:0u;
    if(c=='.')return y==6?4u:0u;
    if(c==':')return y==2||y==5?4u:0u;
    if(c=='/')return (const uint8_t[7]){1,2,2,4,8,8,16}[y];
    if(c=='%')return (const uint8_t[7]){25,26,2,4,8,11,19}[y];
    if(c=='-')return y==3?14u:0u;
    if(c=='<')return y==3?16u:y==2||y==4?8u:y==1||y==5?4u:0u;
    return 0;
}
typedef struct {unsigned x,y,n;uint8_t *out;const uint16_t *blur;} desk_row;
static inline void desk_span(desk_row r,int a,int b,uint16_t c,unsigned alpha){
    if(a<(int)r.x)a=(int)r.x;
    if(b>(int)(r.x+r.n))b=(int)(r.x+r.n);
    if(!alpha||a>=b)return;
#if MYY_NORMAL_PLAYER
    if(alpha==255u){for(int x=a;x<b;x++){unsigned k=2u*(unsigned)(x-(int)r.x);r.out[k]=(uint8_t)(c>>8);r.out[k+1]=(uint8_t)c;}return;}
#endif
    for(int x=a;x<b;x++){unsigned k=2u*(unsigned)(x-(int)r.x);uint16_t old=(uint16_t)((unsigned)r.out[k]<<8|r.out[k+1]);uint16_t p=myy_wm_fast_mix(old,c,alpha);r.out[k]=(uint8_t)(p>>8);r.out[k+1]=(uint8_t)p;}
}
static inline void desk_text(desk_row r,int x,int y,const char *s,unsigned scale,uint16_t c,unsigned alpha){
    int ly=(int)r.y-y;if(ly<0||ly>=(int)(7u*scale))return;
    for(;*s;s++,x+=(int)(6u*scale)){unsigned bits=desk_glyph(*s,(unsigned)ly/scale);
        for(unsigned j=0;j<5;j++)if(bits&(16u>>j))desk_span(r,x+(int)(j*scale),x+(int)((j+1)*scale),c,alpha);}
}
static inline void desk_glass(desk_row r,int x,int y,int w,int h,int radius,uint16_t tint,unsigned alpha){
    int ly=(int)r.y-y;if(ly<0||ly>=h||!alpha)return;
    int a=x>(int)r.x?x:(int)r.x,b=x+w<(int)(r.x+r.n)?x+w:(int)(r.x+r.n);
    for(int p=a;p<b;p++){
        unsigned cov=myy_glass_coverage(p-x,ly,w,h,radius);if(!cov)continue;
        unsigned k=(unsigned)(p-(int)r.x),i=k*2u;
        uint16_t c=myy_wm_fast_mix(r.blur[k],tint,48u);
        unsigned inner=myy_glass_coverage(p-x-1,ly-1,w-2,h-2,radius-1);
        if(inner<255)c=myy_wm_fast_mix(c,0xffff,(255-inner)*90u/255u);
        uint16_t old=(uint16_t)((unsigned)r.out[i]<<8|r.out[i+1]);
        c=myy_wm_fast_mix(old,c,(cov*alpha+127u)/255u);r.out[i]=(uint8_t)(c>>8);r.out[i+1]=(uint8_t)c;
    }
}
static inline void desk_rect(desk_row r,int x,int y,int w,int h,uint16_t c,unsigned a){if((int)r.y>=y&&(int)r.y<y+h)desk_span(r,x,x+w,c,a);}
#if MYY_NORMAL_PLAYER
static inline void desk_num(char *out,unsigned v,unsigned digits){out[digits]=0;while(digits){out[--digits]=(char)('0'+v%10u);v/=10u;}}
static inline void desk_time(char *out,unsigned seconds){
    unsigned hours=seconds/3600u;if(hours>99u)hours=99u;
    desk_num(out,hours,2);out[2]=':';desk_num(out+3,(seconds/60u)%60u,2);out[5]=':';desk_num(out+6,seconds%60u,2);
}
static inline void desk_label(desk_row r,int x,int y,int w,const char *s,unsigned scale,uint16_t c){
    unsigned len=0;while(s[len])len++;desk_text(r,x+(w-(int)(len*6u*scale))/2,y,s,scale,c,255);
}
static inline void desk_button(desk_row r,int x,int y,int w,int h,const char *s,unsigned scale,uint16_t fill,uint16_t ink){
    int ly=(int)r.y-y;if(ly>=0&&ly<h){int inset=ly<5?5-ly:ly>=h-5?ly-(h-6):0;desk_span(r,x+inset,x+w-inset,fill,255);}
    desk_label(r,x,y+(h-(int)(7u*scale))/2,w,s,scale,ink);
}
static inline void desk_normal_row(myy_desktop_scene s,unsigned x,unsigned y,unsigned n,uint8_t *out){
    for(unsigned i=0;i<n*2u;i++)out[i]=0;
    if(y<DESK_Y||y>=DESK_Y+DESK_H)return;
    desk_row r={x,y,n,out,0};const uint16_t white=0xffff,dim=0x9cf3,card=0x18e3,accent=s.accent?0xe5bc:0x651f;
    if(s.app==DESK_HOME){
        desk_label(r,70,82,320,"MYYOS",4,white);
        desk_button(r,86,122,288,68,"MUSIC",3,card,white);
        desk_button(r,86,204,288,68,"SETTINGS",3,card,white);
        desk_button(r,86,286,288,68,"ABOUT",3,card,white);
    }else{
        desk_button(r,76,76,88,44,"BACK",2,card,white);
        if(s.app==DESK_MUSIC){
            if(s.list_open){
                desk_label(r,170,90,114,"LIBRARY",2,white);
                char count[6];desk_num(count,s.list_count,5);desk_label(r,286,90,98,count,2,dim);
                if(!s.list_count)desk_label(r,76,210,282,s.media_state==3?"SCANNING":"NO MUSIC",2,dim);
                for(unsigned j=0;j<DESK_LIST_ROWS;j++){
                    unsigned idx=s.list_base+j;if(idx>=s.list_count)break;
                    int yy=126+(int)j*50;char number[6];desk_num(number,idx+1u,5);
                    desk_rect(r,76,yy,282,46,idx==s.list_selected?0x2949:card,255);
                    if(idx==s.list_selected)desk_rect(r,76,yy,4,46,accent,255);
                    desk_text(r,84,yy+5,number,1,dim,255);
                    char name[23];unsigned i=0;for(;i<22&&s.list_names[j][i];i++)name[i]=s.list_names[j][i];name[i]=0;
                    if(i==22&&s.list_names[j][i]){name[19]='.';name[20]='.';name[21]='.';}
                    desk_text(r,84,yy+21,name,2,white,255);
                }
                if(s.list_count){unsigned last=((s.list_count-1u)/DESK_LIST_ROWS)*DESK_LIST_ROWS;
                    desk_rect(r,374,126,6,200,card,255);desk_rect(r,369,126+(int)(last?180u*s.list_base/last:0),16,20,accent,255);}
                desk_button(r,76,338,98,44,"PREV",2,s.list_base?card:0x0861,s.list_base?white:dim);
                desk_button(r,286,338,98,44,"NEXT",2,s.list_base+DESK_LIST_ROWS<s.list_count?card:0x0861,s.list_base+DESK_LIST_ROWS<s.list_count?white:dim);
                char page[6];desk_num(page,s.list_count?s.list_base/DESK_LIST_ROWS+1u:0u,5);desk_button(r,178,338,104,44,"NOW",2,card,white);desk_label(r,178,369,104,page,1,dim);
            }else{
                desk_label(r,170,90,114,"MUSIC",2,white);
                desk_button(r,286,76,98,44,"LIST",2,card,white);
                char name[DESK_NAME_CHARS];for(unsigned i=0;i<DESK_NAME_CHARS;i++)name[i]=s.media_name[i];name[DESK_NAME_CHARS-1]=0;
                desk_label(r,70,142,320,name[0]?name:"NO TRACK",2,white);
                char number[12];desk_num(number,s.list_count?s.list_selected+1u:0u,5);number[5]='/';desk_num(number+6,s.list_count,5);desk_label(r,70,170,320,number,2,dim);
                desk_label(r,76,202,170,s.media_state==2?"PAUSED":s.media_state==1?"PLAYING":s.media_state==3?"SCANNING":s.media_state==4?"SEEKING":"READY",2,dim);
                const char *modes[]={"ORDER","LOOP","ONE","SHUFFLE"};
                desk_button(r,254,190,130,38,modes[s.play_mode%4u],2,card,white);
                unsigned progress=s.media_progress>1000u?1000u:s.media_progress;
                desk_rect(r,84,238,292,8,card,255);desk_rect(r,84,238,(int)(292u*progress/1000u),8,accent,255);
                if(s.media_seekable)desk_rect(r,80+(int)(292u*progress/1000u),234,8,16,accent,255);
                char elapsed[9],total[9];desk_time(elapsed,s.media_seconds);desk_time(total,s.media_duration);
                desk_text(r,84,254,elapsed,2,dim,255);desk_text(r,280,254,total,2,dim,255);
                desk_button(r,76,278,90,68,"PREV",2,card,white);
                desk_button(r,174,278,112,68,s.media_state==1?"PAUSE":s.media_state==4?"RESUME":"PLAY",3,accent,0x0000);
                desk_button(r,294,278,90,68,"NEXT",2,card,white);
            }
        }else if(s.app==DESK_SETTINGS){
            static const char *const fnames[5]={"FAST LIN","SLOW LIN","FAST MIN","SLOW MIN","NOS"};
            static const char *const gnames[4]={"AUTO","LOW 1V","MID 1.4V","HIGH 2V"};
            static const char *const eqnames[6]={"OFF","BASS","VOCAL","POP","JAZZ","TREBLE"};
            static const char *const bnames[13]={"CENTER","L+1DB","L+2DB","L+3DB","L+4DB","L+5DB","L+6DB","R+1DB","R+2DB","R+3DB","R+4DB","R+5DB","R+6DB"};
            desk_label(r,170,86,200,"SETTINGS",2,white);
            desk_label(r,76,124,148,"ACCENT",1,dim);
            desk_button(r,76,144,148,56,s.accent?"PINK":"BLUE",2,accent,0);
            desk_label(r,236,124,148,"HP GAIN",1,dim);
            desk_button(r,236,144,148,56,gnames[s.hp_gain<4u?s.hp_gain:0u],2,card,white);
            desk_label(r,76,212,308,"DAC FILTER",1,dim);
            desk_button(r,76,232,308,56,fnames[s.dac_filter<5u?s.dac_filter:0u],2,card,white);
            desk_label(r,76,300,148,"EQ",1,dim);
            desk_button(r,76,320,148,56,eqnames[s.eq_preset<6u?s.eq_preset:0u],2,s.eq_preset?accent:card,s.eq_preset?0:white);
            desk_label(r,236,300,148,"BALANCE",1,dim);
            desk_button(r,236,320,148,56,bnames[s.balance<13u?s.balance:0u],2,s.balance?accent:card,s.balance?0:white);
        }else{
            desk_label(r,170,90,200,"ABOUT",2,white);
            desk_label(r,70,154,320,"ESP32 S31",3,white);desk_label(r,70,206,320,"DUAL CORE",2,dim);desk_label(r,70,240,320,"16MB PSRAM",2,dim);
        }
    }
    /* Key feedback never replaces play controls, list rows or page buttons. */
    if(!s.list_open&&s.key){char v[3];desk_num(v,s.volume>99?99:s.volume,2);desk_rect(r,76,358,308,28,card,255);desk_text(r,92,366,"VOLUME",2,white,255);desk_text(r,342,366,v,2,white,255);}
    else if(s.app==DESK_MUSIC&&!s.list_open){char v[3];desk_num(v,s.volume>99?99:s.volume,2);desk_label(r,76,366,240,"SIDE KEYS FOR VOLUME",1,dim);desk_text(r,322,366,"VOL",1,dim,255);desk_text(r,346,366,v,1,white,255);}
}
#endif
__attribute__((optimize("O2"))) static inline void myy_desktop_row(myy_desktop_scene s,const uint16_t *bg,const uint16_t *blur,unsigned x,unsigned y,unsigned n,uint8_t *out){
#if MYY_NORMAL_PLAYER
    (void)bg;(void)blur;desk_normal_row(s,x,y,n,out);
#else
    for(unsigned i=0;i<n;i++){out[2*i]=(uint8_t)(bg[i]>>8);out[2*i+1]=(uint8_t)bg[i];}
    desk_row r={x,y,n,out,blur};
    desk_text(r,155,91,"MYYOS",5,0xffff,255);
    desk_text(r,152,137,"NATIVE SYSTEM",2,0xe73f,220);
    desk_text(r,116,321,"SWIPE RIGHT TO HOME",2,0xffff,180);
    desk_text(r,176,350,"ALPHA 092",2,0xd69a,180);
    if(y<DESK_Y||y>=DESK_Y+DESK_H)return;
    if(s.key){
        desk_glass(r,118,178,224,104,14,0x651f,255);
        const char *name=s.key==KEY_UP_LONG?"POWER LONG":s.key==KEY_BOTH?"BOTH KEYS":"TONE LEVEL";
        desk_text(r,140,194,name,2,0xffff,255);
        char value[3]={(char)('0'+s.volume/10u),(char)('0'+s.volume%10u),0};
        desk_text(r,202,222,value,3,0xffff,255);
        desk_rect(r,142,255,176,5,0xffff,65);
        desk_rect(r,142,255,(int)(176u*s.volume/60u),5,0xffff,255);
        return;
    }
    /* Home remains behind the animated panel. All pixels are clipped to the viewport. */
    unsigned home=255u-s.progress;
    if(home){
        const char *labels[3]={"MUSIC","SETUP","ABOUT"};
        const char *icons[3]={"M","S","I"};
        for(unsigned i=0;i<3;i++){
            int left=124+(int)i*72;
            desk_glass(r,left,188,64,82,12,i==0?0x651f:i==1?0x8d97:0xe5bc,home);
            desk_text(r,left+22,202,icons[i],4,0xffff,home);
            desk_text(r,left+3,247,labels[i],2,0xffff,home);
        }
    }
    if(!s.app||!s.progress)return;
    unsigned a=s.progress;int shift=(int)((255u-a)*8u/255u),py=178+shift;
    /* Slide-in panel bottom is clipped at fixed viewport; no pixel outside
       the mutable damage rectangle is ever changed. */
    uint16_t tint=s.accent?0xe5bc:0x651f;
    desk_glass(r,118,py,224,104,14,tint,a);
    desk_text(r,132,py+8,"<",3,0xffff,a);
    const char *title=s.app==DESK_MUSIC?"MUSIC":s.app==DESK_SETTINGS?"SETUP":"ABOUT";
    desk_text(r,181,py+8,title,3,0xffff,a);
    if(s.app==DESK_MUSIC){
#if MYY_NORMAL_PLAYER
        if(s.list_open){
            char total[6];unsigned tv=s.list_count;total[5]=0;for(unsigned k=5;k>0;k--){total[k-1]=(char)('0'+tv%10u);tv/=10u;}
            desk_text(r,286,py+14,total,1,0xffff,a);
            if(!s.list_count)desk_text(r,144,py+50,s.media_state==3?"SCANNING":"NO MUSIC",2,0xffff,a);
            else {
                unsigned last=((s.list_count-1u)/DESK_LIST_ROWS)*DESK_LIST_ROWS;
                desk_rect(r,330,py+33,2,64,0xffff,a/3u);
                desk_rect(r,327,py+33+(int)(last?58u*s.list_base/last:0),7,6,0xffff,a);
            }
            for(unsigned j=0;j<DESK_LIST_ROWS;j++){
                unsigned idx=s.list_base+j;if(idx>=s.list_count)break;
                char number[6];unsigned v=idx+1u;number[5]=0;for(unsigned k=5;k>0;k--){number[k-1]=(char)('0'+v%10u);v/=10u;}
                int row=py+33+(int)j*22;
                if(idx==s.list_selected)desk_rect(r,126,row,197,21,0xffff,a/4u);
                desk_text(r,132,row+7,number,1,0xffff,a);
                desk_text(r,169,row+6,s.list_names[j],1,0xffff,a);
            }return;
        }
        desk_text(r,286,py+14,"LIST",1,0xffff,a);
        desk_text(r,144,py+35,s.media_state==2?"PAUSED":s.media_state==1?"PLAYING":s.media_state==3?"SCANNING":"LOCAL MUSIC",2,0xffff,a);
        desk_text(r,144,py+52,s.media_name,1,0xffff,a);
        desk_text(r,144,py+78,"PREV PLAY NEXT",2,0xe73f,a);
#else
        desk_text(r,142,py+36,"TEST TONE",3,0xffff,a);
#endif
        desk_rect(r,144,py+63,172,3,0xffff,a/2u);
#if MYY_NORMAL_PLAYER
        desk_rect(r,144,py+63,(int)(172u*s.media_progress/1000u),3,0xffff,a);
#endif
#if !MYY_NORMAL_PLAYER
        desk_text(r,144,py+78,"TAP TO TEST",2,0xe73f,a);
#endif
    }else if(s.app==DESK_SETTINGS){
        desk_glass(r,144,py+36,172,52,10,tint,a);
        desk_text(r,152,py+46,"UI ACCENT",2,0xffff,a);
        desk_rect(r,152,py+65,32,10,0x651f,a);desk_rect(r,194,py+65,32,10,0xe5bc,a);
        desk_text(r,242,py+65,s.accent?"PINK":"BLUE",2,0xffff,a);
    }else{
        desk_text(r,142,py+36,"ESP32 S31",2,0xffff,a);
        desk_text(r,142,py+54,"DUAL CORE",2,0xffff,a);
        desk_text(r,142,py+72,"16MB PSRAM",2,0xffff,a);
    }
#endif
}
#endif
