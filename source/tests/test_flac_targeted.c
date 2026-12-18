#define N 4096
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
static uint8_t cache[ST_LINES*ST_LINE_BYTES],ahead[ST_AHEAD_LINES*ST_LINE_BYTES],raw[1536],filebuf[800000],ref[200000];
static uint32_t words[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned load(const char *name,uint8_t *p,unsigned cap){FILE *f=fopen(name,"rb");assert(f);unsigned n=fread(p,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static fs_entry store(unsigned first,const char *name,unsigned n){fs_entry e={.first=first,.size=n,.valid=n,.contiguous=true};strcpy(e.name,name);for(unsigned i=0;i<n;i+=512u)memcpy(at(600+first-2+i/512),filebuf+i,n-i<512u?n-i:512u);return e;}
static unsigned live(st_service *st){unsigned n=0;for(unsigned i=0;i<ST_HANDLES;i++)n+=st->slot[i].live;return n;}
static unsigned prepare(st_service *st,myy_wav_source *src,const fs_entry *e,wav_info *info,uint8_t *head,uint32_t *out,unsigned *skipped){
    unsigned requests=0;uint64_t need=0,prev=UINT64_MAX;
    for(unsigned tries=0;tries<20;tries++){
        unsigned before=reads,commands=st->commands;
        bool ok=myy_flac_successor_prepare(src,e,info,head,out);
        assert(reads==before&&st->commands==commands&&live(st)==1);
        if(ok){assert(!myy_flac_successor_need(src,e,&need));return requests;}
        if(!myy_flac_successor_need(src,e,&need))return 0;
        assert(need<e->valid&&need!=prev);if(prev!=UINT64_MAX&&need>prev+32768u)(*skipped)++;
        fs_entry other=*e;other.first++;uint64_t invalid;assert(!myy_flac_successor_need(src,&other,&invalid));
        uint64_t base;unsigned n;assert(st_ahead_plan_entry_at(st,e,need,&base,&n));
        assert(n<=32u&&blocks(0,base,n,ahead+ST_LINE_BYTES));
        st->ahead[1]=(st_line){base,n,true};requests++;prev=need;
    }
    assert(!"unbounded retry");return 0;
}
int main(int argc,char **argv){assert(argc==4);reset();exboot(0);
    unsigned na=load(argv[1],filebuf,sizeof filebuf);fs_entry ea=store(10,"A.FLAC",na);
    unsigned nb=load(argv[2],filebuf,sizeof filebuf);fs_entry eb=store(600,"B.FLAC",nb);
    unsigned fo=4;for(;;){unsigned last=filebuf[fo]&128u;unsigned n=((unsigned)filebuf[fo+1]<<16)|((unsigned)filebuf[fo+2]<<8)|filebuf[fo+3];fo+=4+n;if(last)break;}
    assert(fo>65536&&fo<nb);unsigned len=load(argv[3],ref,sizeof ref);
    st_service st={0};myy_wav_source s={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));st_ahead_attach(&st,ahead);
    assert(!myy_wav_open_entry(&s,&st,&ea));wav_info info;uint8_t head[1536];uint32_t out[512];unsigned skip=0;
    unsigned requests=prepare(&st,&s,&eb,&info,head,out,&skip);
    assert(requests>=3&&skip>=1&&info.offset==fo&&info.align==6&&s.frames==0&&!memcmp(head,ref,1536));
    assert(!myy_flac_successor_take(&s,&eb,256,head));
    unsigned got;do{assert(!myy_wav_read(&s,raw,words,&got));}while(got);assert(s.flac_md5_status==2u);
    assert(myy_flac_successor_take(&s,&eb,256,head));assert(live(&st)==1);
    unsigned pos=1536;do{assert(!myy_wav_read(&s,raw,words,&got));assert(pos+got*6u<=len&&!memcmp(ref+pos,raw,got*6u));pos+=got*6u;}while(got);
    assert(pos==len&&s.flac_md5_status==2u);myy_wav_close(&s);assert(!live(&st));
    printf("PASS targeted FLAC first_audio_offset=%u asynchronous_windows=%u skipped_large_ranges=%u PCM_BYTES=%u MD5=PASS\n",fo,requests,skip,pos);
    /* Fault/cancel invalidates staged offset; corruption must never offer PCM. */
    filebuf[fo]^=1;store(600,"B.FLAC",nb);assert(!st_mount(&st,0,capacity,blocks,cache,32));st_ahead_attach(&st,ahead);
    assert(!myy_wav_open_entry(&s,&st,&ea));skip=0;assert(!prepare(&st,&s,&eb,&info,head,out,&skip));
    uint64_t off;assert(!myy_flac_successor_need(&s,&eb,&off));myy_flac_successor_cancel();assert(!myy_flac_successor_need(&s,&eb,&off));
    myy_wav_close(&s);assert(!live(&st));puts("PASS corrupted first frame, stale identity, early take and cancellation rejection; no speculative disk reads");
    assert(!st_mount(&st,0,capacity,blocks,cache,32));st_ahead_attach(&st,ahead);
    assert(!myy_wav_open_entry(&s,&st,&ea));unsigned before=reads;
    assert(!myy_flac_successor_prepare(&s,&eb,&info,head,out)&&myy_flac_successor_need(&s,&eb,&off));
    for(unsigned i=0;i<8;i++)assert(!myy_flac_successor_prepare(&s,&eb,&info,head,out));
    assert(!myy_flac_successor_need(&s,&eb,&off)&&reads==before&&live(&st)==1);
    myy_flac_successor_cancel();assert(!myy_flac_successor_prepare(&s,&eb,&info,head,out)&&myy_flac_successor_need(&s,&eb,&off));
    myy_wav_close(&s);assert(!myy_flac_successor_need(&s,&eb,&off)&&!live(&st));puts("PASS bounded stalled-window retry, cancel/rearm and owner-close cleanup");
}
