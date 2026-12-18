#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
#include "mp3_decoder.h"
static uint8_t a[64000],b[64000],cache[ST_LINES*ST_LINE_BYTES],prime[ST_PRIME_LINES*ST_LINE_BYTES],raw[1536],baseline[2][320000];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned file(const char *p,uint8_t *d,unsigned cap){FILE *f=fopen(p,"rb");assert(f);unsigned n=fread(d,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static fs_entry load(unsigned first,const char *name,const uint8_t *p,unsigned n){fs_entry e={.first=first,.size=n,.valid=n,.contiguous=true};strcpy(e.name,name);for(unsigned i=0;i<n;i+=512)memcpy(at(600+first-2+i/512),p+i,n-i<512?n-i:512);return e;}
static unsigned collect(st_service *st,const fs_entry *e,uint8_t *out){myy_wav_source s={0};assert(!myy_wav_open_entry(&s,st,e));unsigned got,n=0;do{assert(!myy_wav_read(&s,raw,slots,&got));unsigned k=got*s.info.align;assert(n+k<320000);memcpy(out+n,raw,k);n+=k;}while(got);myy_wav_close(&s);return n;}
/* Deliberate mismatch at frame 2 after adopting frame 1. Check the
 * entire following sequence against uninterrupted decoding. */
static void mid_mismatch(const uint8_t *p,unsigned len){
    unsigned off=0;if(len>=10&&!memcmp(p,"ID3",3)){off=10u+((unsigned)p[6]<<21)+((unsigned)p[7]<<14)+((unsigned)p[8]<<7)+p[9];if(p[3]==4&&(p[5]&16))off+=10;}
    mp3_header h[5];const uint8_t *f[5];static float ref[5][2304];const float *pcm;
    mp3_decoder_prime_clear();mp3_decoder_reset();
    for(unsigned i=0;i<5;i++){assert(off+4u<=len&&!mp3_parse_header(p+off,&h[i]));f[i]=p+off;off+=h[i].bytes;assert(off<=len);assert(!mp3_decoder_frame(f[i],&h[i],&pcm));memcpy(ref[i],pcm,h[i].samples*h[i].channels*sizeof(float));}
    unsigned hits=mp3_decoder_prime_hits();
    assert(mp3_decoder_prime(f[0],&h[0]));uint8_t alt[MYY_MP3_MAX_FRAME_BYTES];memcpy(alt,f[1],h[1].bytes);alt[h[1].bytes-1]^=1u;
    assert(mp3_decoder_prime(alt,&h[1]));mp3_decoder_reset();
    for(unsigned i=0;i<5;i++){assert(!mp3_decoder_frame(f[i],&h[i],&pcm));assert(!memcmp(ref[i],pcm,h[i].samples*h[i].channels*sizeof(float)));}
    assert(mp3_decoder_prime_hits()==hits+1u&&!mp3_decoder_prime_count());
    /* An aborted partial adoption must not alter unread PCM or live state. */
    hits=mp3_decoder_prime_hits();for(unsigned i=0;i<4;i++)assert(mp3_decoder_prime(f[i],&h[i]));mp3_decoder_reset();
    assert(!mp3_decoder_frame(f[0],&h[0],&pcm));mp3_decoder_prime_clear();
    for(unsigned i=1;i<5;i++){assert(!mp3_decoder_frame(f[i],&h[i],&pcm));assert(!memcmp(ref[i],pcm,h[i].samples*h[i].channels*sizeof(float)));}
    assert(mp3_decoder_prime_hits()==hits+1u);
    puts("PASS partial adoption mismatch/abort; exact PCM and reservoir continuity");
}
/* Large ID3 artwork/padding plus a compressed frame split across two
 * 16 KiB physical windows. The successor window is overwritten on every
 * simulated async completion; all prefix reads must remain cache-only. */
static void targeted(st_service *st,const uint8_t *data,unsigned len){
    static uint8_t padded[64000],ahead[ST_AHEAD_LINES*ST_LINE_BYTES];
    unsigned off=0;
    if(len>=10&&!memcmp(data,"ID3",3)){
        off=10u+((unsigned)data[6]<<21)+((unsigned)data[7]<<14)+((unsigned)data[8]<<7)+data[9];
        if(data[3]==4&&(data[5]&16))off+=10;
    }
    const unsigned start=32760u,tag=start-10u;
    assert(off<len&&start+len-off<sizeof padded);
    memset(padded,0,sizeof padded);memcpy(padded,"ID3",3);padded[3]=3;
    padded[6]=(tag>>21)&127u;padded[7]=(tag>>14)&127u;padded[8]=(tag>>7)&127u;padded[9]=tag&127u;
    memcpy(padded+start,data+off,len-off);
    reset();exboot(0);
    fs_entry e=load(202,"LARGE.MP3",padded,start+len-off); /* LBA 800, aligned */
    assert(!st_mount(st,0,capacity,blocks,cache,32));
    st_ahead_attach(st,ahead);mp3_decoder_prime_clear();
    unsigned fetched=0,primed=0;
    bool saw_tag=false,saw_head=false,saw_cross=false;
    for(unsigned attempts=0;attempts<24&&primed<4;attempts++){
        unsigned before=reads,commands=st->commands;
        unsigned r=myy_wav_prime_next_mp3(st,&e);
        assert(reads==before&&st->commands==commands);
        if(r==1){primed++;continue;}
        assert(r==0);
        uint64_t need,base;unsigned n;
        assert(myy_wav_prime_need(st,&e,&need));
        if(need==0)saw_tag=true;
        if(need==start)saw_head=true;
        if(need==32768u)saw_cross=true;
        assert(st_ahead_plan_entry_at(st,&e,need,&base,&n));
        assert(reads==before&&st->commands==commands);
        assert(blocks(0,base,n,ahead+ST_LINE_BYTES));
        st->ahead[1]=(st_line){base,n,true};fetched++;
    }
    unsigned rate,ch,frames;
    assert(primed==4&&fetched==3&&saw_tag&&saw_head&&saw_cross);
    assert(myy_wav_prime_spec(st,&e,&rate,&ch,&frames)&&frames==4608u);
    fs_entry other=e;other.first++;
    uint64_t ignored;assert(!myy_wav_prime_need(st,&other,&ignored));
    assert(!myy_wav_prime_spec(st,&other,&rate,&ch,&frames));
    uint64_t base;unsigned n;unsigned before=reads;other=e;other.contiguous=false;
    assert(!st_ahead_plan_entry_at(st,&other,start,&base,&n));
    assert(!st_ahead_plan_entry_at(st,&e,e.valid,&base,&n)&&reads==before);
    for(unsigned i=0;i<ST_HANDLES;i++)assert(!st->slot[i].live);
    /* Actual selected source still verifies each complete compressed frame. */
    unsigned hits=myy_wav_prime_hits();
    unsigned size=collect(st,&e,baseline[0]);
    assert(size>0&&myy_wav_prime_hits()==hits+4u);
    puts("PASS large ID3 target and split-window staged frame; 3 async lines, 4 exact adoptions, no speculative I/O");
}
int main(int argc,char **argv){assert(argc==3);unsigned na=file(argv[1],a,sizeof a),nb=file(argv[2],b,sizeof b);mid_mismatch(b,nb);reset();exboot(0);
    fs_entry ea=load(64,"A.MP3",a,na),eb=load(192,"B.MP3",b,nb);st_service st={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));st_prime_attach(&st,prime);
    unsigned len_a=collect(&st,&ea,baseline[0]),len_b=collect(&st,&eb,baseline[1]);
    /* Mount clears caches. No physical I/O for absent speculative prefix. */
    assert(!st_mount(&st,0,capacity,blocks,cache,32));st_prime_attach(&st,prime);
    unsigned before=st.commands,physical=reads;assert(myy_wav_prime_next_mp3(&st,&eb)==0&&st.commands==before&&reads==physical);
    for(unsigned i=0;i<ST_HANDLES;i++)assert(!st.slot[i].live);
    assert(st_prime_entry(&st,1,&eb)==ST_PRIME_READ);
    myy_wav_source s={0};assert(!myy_wav_open_entry(&s,&st,&ea));unsigned got;assert(!myy_wav_read(&s,raw,slots,&got));assert(!memcmp(raw,baseline[0],got*s.info.align));unsigned n=got*s.info.align;
    before=st.commands;physical=reads;unsigned hits=myy_wav_prime_hits();uint64_t frames=s.frames;unsigned frame_pos=s.frame_pos;
    for(unsigned i=0;i<MYY_MP3_PRIME_MAX;i++){assert(myy_wav_prime_next_mp3(&st,&eb)==1);assert(myy_wav_prime_count()==i+1u);}assert(myy_wav_prime_next_mp3(&st,&eb)==2);assert(st.commands==before&&reads==physical&&s.frames==frames&&s.frame_pos==frame_pos);
    /* Verify unread samples and reservoir of A are unchanged through EOF. */
    do{assert(!myy_wav_read(&s,raw,slots,&got));assert(!memcmp(raw,baseline[0]+n,got*s.info.align));n+=got*s.info.align;}while(got);assert(n==len_a);myy_wav_close(&s);
    assert(!myy_wav_open_entry(&s,&st,&eb));n=0;do{assert(!myy_wav_read(&s,raw,slots,&got));assert(!memcmp(raw,baseline[1]+n,got*s.info.align));n+=got*s.info.align;}while(got);assert(n==len_b&&myy_wav_prime_hits()==hits+MYY_MP3_PRIME_MAX);myy_wav_close(&s);
    /* Wrong candidate falls back without PCM corruption, no false hit. */
    assert(myy_wav_prime_next_mp3(&st,&eb)==1);assert(!myy_wav_open_entry(&s,&st,&ea));n=0;do{assert(!myy_wav_read(&s,raw,slots,&got));assert(!memcmp(raw,baseline[0]+n,got*s.info.align));n+=got*s.info.align;}while(got);assert(n==len_a&&myy_wav_prime_hits()==hits+MYY_MP3_PRIME_MAX);myy_wav_close(&s);
    for(unsigned i=0;i<ST_HANDLES;i++)assert(!st.slot[i].live);
    puts("PASS cache miss no physical reads; independent A/B MP3 state; exact four-frame B adoption; wrong A fallback; all 24-bit samples match; no handle leak");
    targeted(&st,b,nb);
    return 0;
}
