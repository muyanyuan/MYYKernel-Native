#include <stdlib.h>
#define N 4096
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
#include "mp3_decoder.h"

static uint8_t a[320000],cache[ST_LINES*ST_LINE_BYTES],prime[ST_PRIME_LINES*ST_LINE_BYTES],raw[1536],baseline[3][320000];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned file(const char *p,uint8_t *d,unsigned cap){FILE *f=fopen(p,"rb");assert(f);unsigned n=fread(d,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static fs_entry load(unsigned first,const char *name,const uint8_t *p,unsigned n){fs_entry e={.first=first,.size=n,.valid=n,.contiguous=true};strcpy(e.name,name);for(unsigned i=0;i<n;i+=512)memcpy(at(600+first-2+i/512),p+i,n-i<512?n-i:512);return e;}
static unsigned collect(st_service *st,const fs_entry *e,uint8_t *out){myy_wav_source s={0};assert(!myy_wav_open_entry(&s,st,e));unsigned got,n=0;assert(s.trim_active==(myy_source_format(e->name)==3));while(s.frames<myy_wav_begin(&s))assert(!myy_wav_discard_frame(&s,myy_wav_begin(&s),raw));while(s.frames<myy_wav_end(&s)){uint64_t left=myy_wav_end(&s)-s.frames;assert(!myy_wav_read_limit(&s,raw,slots,&got,left>256?256:(unsigned)left));unsigned k=got*s.info.align;assert(n+k<320000);memcpy(out+n,raw,k);n+=k;}myy_wav_close(&s);return n;}

#include "source_control.h"
#include "wav_successor.h"
#define MYY_WAV_PLAYER 1
#define MYY_WAV_CONTINUOUS 1
#define FENCE() ((void)0)
static volatile uint32_t stream_buf[MYY_PCM_POOL][MYY_STREAM_WORDS],pcm_ready,pcm_tag[MYY_PCM_POOL];
static uint32_t pcm_crc[MYY_PCM_POOL],crc_table[256];
static myy_wav_source wav_src;
static uint8_t wav_raw[MYY_I2S_FRAMES*6u];
static uint32_t wav_words[MYY_STREAM_WORDS],wav_data_crc,wav_slot_crc,wav_end_block;
static bool wav_mode,wav_prefix,wav_analog,wav_eof,source_tail_rejected;
static unsigned irq_fault,wav_error;
static myy_source_control source_ctl;
static uint32_t source_generation;
static uint64_t source_offset;
static struct {uint32_t completed;} stream_ring;
static bool source_seek_pending;
#define esp_rom_printf(...) ((void)0)
static unsigned stream_rate;
static uint32_t cyc(void){static uint32_t now;return now+=80000000u;}
static bool myy_s31_wav_active(void){return wav_mode;}
#include "cross_production.inc"
static unsigned handles(st_service *st){unsigned n=0;for(unsigned i=0;i<ST_HANDLES;i++)n+=st->slot[i].live;return n;}

static fs_entry entries[3];static unsigned lengths[3];
static uint32_t packed(const uint8_t *p,unsigned b){uint32_t v=0;for(unsigned j=0;j<b;j++)v|=(uint32_t)p[j]<<(8u*j);return v<<(32u-8u*b);}
static void prepare(st_service *st,unsigned id){
    const fs_entry *e=&entries[id];unsigned fill=st_prime_entry(st,1,e);
    assert(fill==ST_PRIME_READ||fill==ST_PRIME_CACHED||fill==ST_PRIME_SAME);
    unsigned before=reads,commands=st->commands;
    if(id==2){for(unsigned i=0;i<4;i++)assert(myy_wav_prime_next_mp3(st,e)==1u);}
    /* Execute real offer function with a full PCM reserve. No storage reads
     * permitted after the fixture fills the next-track cache. */
    assert(pcm_ready-stream_ring.completed==MYY_PCM_POOL);
    myy_s31_source_cross_offer(e,id);
    if(!cross_next.ready)myy_s31_source_cross_offer(e,id); /* timer wraps between independent sessions */
    if(!cross_next.ready)fprintf(stderr,"prepare fail from=%u to=%u frame=%llu rate=%u ready=%u done=%u can=%u notice=%u eof=%u hold=%u paused=%u\n",wav_src.mp3?3:wav_src.flac?2:1,id+1,(unsigned long long)wav_src.frames,stream_rate,pcm_ready,stream_ring.completed,cross_can_join(),cross_notice,wav_eof,source_ctl.hold,source_ctl.paused);
    assert(cross_next.ready&&cross_next.index==id&&cross_next.mp3==(id==2)&&cross_next.flac==(id==1));
    assert(reads==before&&commands==st->commands&&handles(st)==1);
}
static void run(st_service *st,const unsigned *ids,unsigned count,unsigned offset,bool invalidate){
    mp3_decoder_prime_clear();assert(!st_mount(st,0,capacity,blocks,cache,32));st_prime_attach(st,prime);
    wav_src=(myy_wav_source){0};assert(!myy_wav_open_entry(&wav_src,st,&entries[ids[0]]));
    uint64_t begin=myy_wav_begin(&wav_src);while(wav_src.frames<begin)assert(!myy_wav_discard_frame(&wav_src,begin,raw));
    for(unsigned left=offset;left;){unsigned got,take=left>256u?256u:left;assert(!myy_wav_read_limit(&wav_src,raw,slots,&got,take)&&got==take);left-=got;}
    unsigned align=wav_src.info.align,ch=wav_src.info.channels,bits=wav_src.info.bits;
    stream_rate=wav_src.info.rate;assert(bits==24u);
    wav_mode=wav_analog=true;wav_prefix=wav_eof=source_tail_rejected=false;wav_error=irq_fault=0;source_offset=begin+offset;source_generation=UINT32_MAX;
    wav_data_crc=wav_slot_crc=~0u;wav_end_block=pcm_ready=stream_ring.completed=0;source_seek_pending=false;myy_pcm_crc_init(crc_table);
    myy_source_init(&source_ctl);assert(myy_source_seed_track(&source_ctl,source_generation));cross_reset();
    unsigned ends[5],total=0;for(unsigned j=0;j<count;j++){total+=lengths[ids[j]]/align-(j?0u:offset);ends[j]=total;}
    if(invalidate){count=1;total=ends[0];}
    unsigned blocks=(total+255u)/256u,next_block=0,visible=0;
    for(;next_block<MYY_PCM_POOL;next_block++)assert(pcm_fill(next_block));
    prepare(st,ids[1]);
    if(invalidate){/* A stale candidate is refused before ownership transfer. */cross_next.info.rate++;}
    for(unsigned blk=0;blk<blocks;blk++){
        unsigned slot=MYY_PCM_INDEX(blk);assert(pcm_crc[slot]==myy_pcm_crc_block(crc_table,stream_buf[slot]));
        for(unsigned i=0;i<256u;i++){
            unsigned f=blk*256u+i,j=0;while(j<count&&f>=ends[j])j++;
            unsigned pos=j?f-ends[j-1u]:f+offset;
            const uint8_t *p=j<count?baseline[ids[j]]+pos*align:0;
            assert(stream_buf[slot][i*2u]==(p?packed(p,bits/8u):0u));
            assert(stream_buf[slot][i*2u+1u]==(p?packed(p+(ch-1u)*(bits/8u),bits/8u):0u));
        }
        stream_ring.completed=blk+1;unsigned ix=99;uint64_t played;myy_track_cursor t;
        assert(myy_source_dma_snapshot(&source_ctl,blk+1,&played,&t));
        unsigned j=0;while(j+1<count&&played>ends[j])j++;
        assert(t.generation==(j?j:UINT32_MAX)&&t.frames==played-(j?ends[j-1u]:0u));
        if(j==visible)assert(source_position()==t.frames+(j?0u:offset));
        bool event=myy_s31_source_cross_take(&ix);assert(event==(j!=visible));
        if(event){assert(source_position()==t.frames);assert(ix==ids[j]&&j==visible+1u&&!cross_can_join());assert(cross_from_format==ids[j-1u]+1u);if(ids[j-1u]==1u)assert(cross_from_md5==2u);visible=j;}
        assert(myy_source_retire(&source_ctl,blk)&&check_account(4)==4);
        if(next_block<blocks){assert(pcm_fill(next_block));next_block++;}
        if(event&&j+1u<count){assert(cross_can_join());prepare(st,ids[j+1u]);}
    }
    assert(visible==count-1u&&cross_boundaries==count-1u&&!cross_notice&&check_account(2)==2&&wav_eof);
    assert(source_ctl.produced==total&&source_ctl.retired==total&&handles(st)==1);
    if(ids[count-1u]==1u)assert(wav_src.flac_md5_status==2u);
    myy_wav_close(&wav_src);assert(!handles(st));
}
/* Negative admission checks must not mutate current playback or issue physical I/O. */
static void guard(st_service *st,const fs_entry *e,bool evict){
    mp3_decoder_prime_clear();assert(!st_mount(st,0,capacity,blocks,cache,32));st_prime_attach(st,prime);
    myy_wav_source live={0};assert(!myy_wav_open_entry(&live,st,&entries[0]));
    assert(st_prime_entry(st,1,e)!=ST_PRIME_FAIL);
    for(unsigned i=0;i<4;i++)assert(myy_wav_prime_next_mp3(st,e)==1u);
    if(evict){for(unsigned i=0;i<ST_LINES;i++)st->line[i].valid=false;for(unsigned i=0;i<ST_PRIME_LINES;i++)st->prime[i].valid=false;}
    unsigned old_reads=reads,old_commands=st->commands;uint32_t handle=live.handle;wav_info info;
    assert(!myy_mp3_successor_prepare(&live,e,&info,raw,slots));
    assert(live.live&&!live.mp3&&live.handle==handle&&!live.frames&&handles(st)==1&&reads==old_reads&&st->commands==old_commands);
    myy_wav_close(&live);assert(!handles(st));
}
int main(int argc,char **argv){assert(argc==6);reset();exboot(0);
    const char *names[]={"A.WAV","B.FLAC","C.MP3"};st_service st={0};
    for(unsigned i=0;i<3;i++){unsigned n=file(argv[i+1u],a,sizeof a);entries[i]=load(10+i*704,names[i],a,n);}
    assert(!st_mount(&st,0,capacity,blocks,cache,32));
    for(unsigned i=0;i<3;i++)lengths[i]=collect(&st,&entries[i],baseline[i]);
    for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)if(i!=j){unsigned ids[]={i,j};for(unsigned off=0;off<256u;off+=17u)run(&st,ids,2,1024u+off,false);run(&st,ids,2,1031u,true);}
    unsigned chain1[]={0,1,2,0,2},chain2[]={2,2,1,0,2};
    for(unsigned off=0;off<256u;off+=17u){run(&st,chain1,5,1024u+off,false);run(&st,chain2,5,1024u+off,false);}
    /* The real LAME file has a count field. Corrupt only its declared count. */
    unsigned n=file(argv[3],a,sizeof a);unsigned off=0;
    for(;off+12u<n;off++)if((!memcmp(a+off,"Xing",4)||!memcmp(a+off,"Info",4))&&(a[off+7]&1u))break;
    assert(off+12u<n);a[off+11]^=1u;fs_entry bad=load(2314,"BAD.MP3",a,n);guard(&st,&bad,false);
    guard(&st,&entries[2],true);
    a[off+11]^=1u;memset(a+n,0,16385u-n);fs_entry large=load(2602,"LONG.MP3",a,16385u);guard(&st,&large,false);
    printf("PASS 3 guarded fallback cases: wrong count, cache eviction, over-budget file; no backend I/O or ownership change\n");
    printf("PASS TRIM rate=%s ch=%s: 96 mixed pairs, 6 spec-mismatch fallbacks, 32 five-track mixed chains, 32-block lead, exact PCM/CRC/MD5, format and DMA events\n",argv[4],argv[5]);return 0;
}
