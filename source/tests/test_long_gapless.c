
#include <stdlib.h>
#define N 4096
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
#include "mp3_decoder.h"
static uint8_t cache[ST_LINES*ST_LINE_BYTES],ahead[ST_AHEAD_LINES*ST_LINE_BYTES],data[1500000],raw[1536],head[1536],expect[10000000];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static fs_entry load(unsigned first,const char *name,const char *path){
    FILE *f=fopen(path,"rb");assert(f);unsigned n=fread(data,1,sizeof data,f);assert(feof(f));fclose(f);
    fs_entry e={.first=first,.size=n,.valid=n,.contiguous=true};strcpy(e.name,name);
    for(unsigned i=0;i<n;i+=512)memcpy(at(600+first-2+i/512),data+i,n-i<512?n-i:512);
    return e;
}
static void window(st_service *st,const fs_entry *e,uint64_t off){
    assert(off<e->valid);uint64_t lba=600+e->first-2+off/512,base=lba-lba%32;
    assert(blocks(NULL,base,32,ahead+ST_LINE_BYTES));st->ahead[1]=(st_line){base,32,true};
}
static unsigned handles(st_service *st){unsigned n=0;for(unsigned i=0;i<ST_HANDLES;i++)n+=st->slot[i].live;return n;}
static unsigned collect(myy_wav_source *s,uint8_t *out,unsigned n){
    while(s->frames<myy_wav_begin(s))assert(!myy_wav_discard_frame(s,myy_wav_begin(s),raw));
    while(s->frames<myy_wav_end(s)){unsigned got;uint64_t left=myy_wav_end(s)-s->frames;
        assert(!myy_wav_read_limit(s,raw,slots,&got,left>256?256:(unsigned)left)&&got);
        unsigned bytes=got*s->info.align;assert(n+bytes<=sizeof expect);
        if(out)memcpy(out+n,raw,bytes);else assert(!memcmp(expect+n,raw,bytes));n+=bytes;
    }return n;
}
static void refill(st_service *st,const fs_entry *e,uint64_t off){
    if(e->contiguous){window(st,e,off);return;}
    unsigned n,before=reads,commands=st->commands;
    uint64_t base;
    bool plan=st_ahead_plan_entry_at(st,e,off,&base,&n);
    assert(reads==before&&commands==st->commands);
    if(!plan)return; /* scan budget exhausted, next call may discover a miss */
    assert(n<=32&&blocks(NULL,base,n,ahead+ST_LINE_BYTES));
    st->ahead[1]=(st_line){base,n,true};
}
static void prime_all(st_service *st,const fs_entry *mp){
    unsigned count=0;
    for(unsigned i=0;i<100&&count<4;i++){
        unsigned before=reads,r=myy_wav_prime_next_mp3(st,mp);
        assert(before==reads);
        if(r==1){count++;continue;}
        uint64_t off=0;assert(!r&&myy_wav_prime_need(st,mp,&off));refill(st,mp,off);
    }
    assert(count==4);
}
int main(int argc,char **argv){
    assert(argc==3||argc==4);reset();exboot(0);
    fs_entry wav=load(10,"A.WAV",argv[1]),mp=load(512,"B.MP3",argv[2]);
    if(argc==4){
        mp.first=2048;mp.contiguous=false;
        for(unsigned i=0;i<mp.size;i+=512){
            unsigned c=mp.first+3*(i/512);
            w32(at(24+c/128)+4*(c%128),i+512<mp.size?c+3:0xffffffffu);
            memcpy(at(600+c-2),data+i,mp.size-i<512?mp.size-i:512);
        }
    }
    assert(mp.size>16384);st_service st={0};
    assert(!st_mount(&st,0,capacity,blocks,cache,32));st_ahead_attach(&st,ahead);
    myy_wav_source base={0};assert(!myy_wav_open_entry(&base,&st,&mp)&&base.trim_active);
    unsigned size=collect(&base,expect,0);uint64_t duration=myy_wav_duration_frames(&base);
    myy_wav_close(&base);
    assert(!st_mount(&st,0,capacity,blocks,cache,32));st_ahead_attach(&st,ahead);mp3_decoder_prime_clear();
    myy_wav_source live={0};assert(!myy_wav_open_entry(&live,&st,&wav));window(&st,&mp,0);
    prime_all(&st,&mp);
    wav_info info;unsigned steps=0,windows=1;bool ready=false;
    assert(!myy_mp3_successor_prepare(&live,&mp,&info,head,slots));
    uint64_t cancelled;assert(myy_mp3_successor_need(&live,&mp,&cancelled));
    myy_mp3_successor_cancel();assert(!myy_mp3_successor_need(&live,&mp,&cancelled));
    window(&st,&mp,0);
    for(;steps<2000;steps++){
        unsigned r=reads,c=st.commands;
        ready=myy_mp3_successor_prepare(&live,&mp,&info,head,slots);
        assert(reads==r&&st.commands==c&&handles(&st)==1&&!live.frames);
        if(ready)break;
        uint64_t need;assert(myy_mp3_successor_need(&live,&mp,&need));refill(&st,&mp,need);windows++;
    }
    if(argc==4&&mp.size==77312)assert(steps<100);
    assert(ready&&steps>0&&windows>1&&!memcmp(head,expect,256*info.align));
    while(live.frames<myy_wav_end(&live)){unsigned got;assert(!myy_wav_read(&live,raw,slots,&got));}
    assert(myy_mp3_successor_take(&live,&mp,256)&&live.trim_active&&live.trim_count_verified&&live.mp3_indexed);
    assert(myy_wav_duration_frames(&live)==duration);
    assert(collect(&live,NULL,256*info.align)==size);
    myy_wav_close(&live);assert(!handles(&st));
    /* Wrong physical count, with no new disk reads during scan. */
    unsigned tag=0;while(tag+12u<mp.size&&memcmp(data+tag,"Xing",4)&&memcmp(data+tag,"Info",4))tag++;
    assert(tag+12u<mp.size);data[tag+11]^=1u;
    for(unsigned i=0;i<mp.size;i+=512)memcpy(at(600+mp.first-2+(mp.contiguous?1:3)*(i/512)),data+i,mp.size-i<512?mp.size-i:512);
    assert(!st_mount(&st,0,capacity,blocks,cache,32));st_ahead_attach(&st,ahead);mp3_decoder_prime_clear();
    assert(!myy_wav_open_entry(&live,&st,&wav));window(&st,&mp,0);
    prime_all(&st,&mp);
    for(unsigned i=0;i<2000;i++){
        unsigned r=reads,c=st.commands;
        assert(!myy_mp3_successor_prepare(&live,&mp,&info,head,slots));
        assert(reads==r&&st.commands==c&&handles(&st)==1&&!live.frames);
        uint64_t need;if(!myy_mp3_successor_need(&live,&mp,&need))break;
        assert(i<1999);refill(&st,&mp,need);
    }
    assert(!myy_mp3_successor_take(&live,&mp,256));
    myy_wav_close(&live);assert(!handles(&st));
    printf("PASS long MP3 bytes=%llu audible_frames=%llu PCM_bytes=%u offers=%u windows=%u exact PCM, no backend reads during prepare\n",(unsigned long long)mp.size,(unsigned long long)duration,size,steps+1,windows);
    return 0;
}
