#include <stdlib.h>
#define N 2048
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"

static uint8_t a[260000],b[260000],cache[ST_LINES*ST_LINE_BYTES],prime[ST_PRIME_LINES*ST_LINE_BYTES],raw[1536],baseline[2][320000];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned file(const char *p,uint8_t *d,unsigned cap){FILE *f=fopen(p,"rb");assert(f);unsigned n=fread(d,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static fs_entry load(unsigned first,const char *name,const uint8_t *p,unsigned n){fs_entry e={.first=first,.size=n,.valid=n,.contiguous=true};strcpy(e.name,name);for(unsigned i=0;i<n;i+=512)memcpy(at(600+first-2+i/512),p+i,n-i<512?n-i:512);return e;}
static unsigned collect(st_service *st,const fs_entry *e,uint8_t *out){myy_wav_source s={0};assert(!myy_wav_open_entry(&s,st,e));unsigned got,n=0;do{assert(!myy_wav_read(&s,raw,slots,&got));unsigned k=got*s.info.align;assert(n+k<320000);memcpy(out+n,raw,k);n+=k;}while(got);myy_wav_close(&s);return n;}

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
#include "cross_production.inc"
static unsigned handles(st_service *st){unsigned n=0;for(unsigned i=0;i<ST_HANDLES;i++)n+=st->slot[i].live;return n;}
static void setup(st_service *st,const fs_entry *ea,const fs_entry *eb,unsigned offset){
    assert(!st_mount(st,0,capacity,blocks,cache,32));st_prime_attach(st,prime);
    assert(st_prime_entry(st,1,eb)==ST_PRIME_READ);
    wav_src=(myy_wav_source){0};assert(!myy_wav_open_entry(&wav_src,st,ea));
    for(unsigned left=offset;left;){unsigned got,take=left>256u?256u:left;assert(!myy_wav_read_limit(&wav_src,raw,slots,&got,take)&&got==take);left-=got;}
    wav_mode=wav_analog=true;wav_prefix=wav_eof=source_tail_rejected=false;wav_error=irq_fault=0;source_offset=offset;source_generation=UINT32_MAX;
    wav_data_crc=wav_slot_crc=~0u;wav_end_block=pcm_ready=stream_ring.completed=0;source_seek_pending=false;myy_pcm_crc_init(crc_table);
    myy_source_init(&source_ctl);assert(myy_source_seed_track(&source_ctl,source_generation));cross_reset();
    unsigned before=reads,commands=st->commands;
    
    assert(myy_flac_successor_prepare(&wav_src,eb,&cross_next.info,cross_next.raw,cross_next.words));
    cross_next.service=st;cross_next.entry=*eb;cross_next.index=19;cross_next.flac=cross_next.ready=true;
    assert(reads==before&&st->commands==commands&&handles(st)==1&&wav_src.frames==offset);
    /* Attempting handoff before old EOF must preserve live A. */
    assert(!myy_flac_successor_take(&wav_src,eb,128,cross_next.raw)&&wav_src.frames==offset&&handles(st)==1);
}
static uint32_t packed(const uint8_t *p){unsigned b=wav_src.info.bits/8u;uint32_t v=0;for(unsigned j=0;j<b;j++)v|=(uint32_t)p[j]<<(8u*j);return v<<(32u-8u*b);}
static void run(st_service *st,const fs_entry *ea,const fs_entry *eb,unsigned la,unsigned lb,unsigned offset,bool invalidate){
    setup(st,ea,eb,offset);unsigned ch=wav_src.info.channels,align=wav_src.info.align;
    unsigned a_frames=la/align-offset,b_frames=lb/align,total=a_frames+(invalidate?0:b_frames);
    if(invalidate)cross_next.entry.first++;
    bool event=false;
    for(unsigned blk=0;blk<(total+255u)/256u;blk++){
        assert(pcm_fill(blk));assert(pcm_crc[blk%MYY_PCM_POOL]==myy_pcm_crc_block(crc_table,stream_buf[blk%MYY_PCM_POOL]));
        for(unsigned i=0;i<256u;i++){
            unsigned f=blk*256u+i;const uint8_t *p=f<a_frames?baseline[0]+(f+offset)*align:f<total?baseline[1]+(f-a_frames)*align:0;
            if(stream_buf[blk%MYY_PCM_POOL][i*2u]!=(p?packed(p):0)){fprintf(stderr,"mismatch off=%u blk=%u i=%u f=%u a=%u b=%u total=%u crossed=%u actual=%08x expected=%08x srcframes=%llu info=%llu\n",offset,blk,i,f,a_frames,b_frames,total,cross_used,stream_buf[blk%MYY_PCM_POOL][i*2u],p?packed(p):0,(unsigned long long)wav_src.frames,(unsigned long long)wav_src.info.frames);abort();}
            assert(stream_buf[blk%MYY_PCM_POOL][i*2u+1u]==(p?packed(p+(ch-1u)*(align/ch)):0));
        }
        stream_ring.completed=blk+1;unsigned index=99;uint64_t played;myy_track_cursor t;
        assert(myy_source_dma_snapshot(&source_ctl,blk+1,&played,&t));
        if(!invalidate&&played>a_frames){if(!event){assert(cross_notice&&myy_s31_source_cross_take(&index)&&index==19);event=true;}assert(t.generation==1&&t.frames==played-a_frames);}
        else assert(!myy_s31_source_cross_take(&index)&&t.generation==UINT32_MAX);
        assert(myy_source_retire(&source_ctl,blk));assert(check_account(4)==4);
    }
    assert(check_account(2)==2&&wav_eof&&source_ctl.produced==total&&source_ctl.retired==total);
    assert(event==!invalidate&&cross_used==!invalidate&&handles(st)==1);
    assert(wav_src.flac_md5_status==2u);
    myy_wav_close(&wav_src);assert(!handles(st));
}
/* Five tracks with an actual 32-block producer lead. Prime storage is
 * filled by the host fixture; only the decoder/crossing path is production. */
static void run_chain(st_service *st,const fs_entry *ea,const fs_entry *eb,unsigned la,unsigned lb,unsigned offset){
    const fs_entry *entries[]={ea,eb};unsigned lengths[2];
    setup(st,ea,eb,offset);unsigned ch=wav_src.info.channels,align=wav_src.info.align;
    lengths[0]=la/align;lengths[1]=lb/align;unsigned ends[5],total=0;
    cross_next.index=1u;
    for(unsigned j=0;j<5;j++){total+=lengths[j%2u]-(j?0u:offset);ends[j]=total;}
    unsigned visible=0,blocks=(total+255u)/256u,next_block=0;bool pending2=false;
    for(;next_block<MYY_PCM_POOL;next_block++)assert(pcm_fill(next_block));
    for(unsigned blk=0;blk<blocks;blk++){
        unsigned slot=MYY_PCM_INDEX(blk);assert(pcm_crc[slot]==myy_pcm_crc_block(crc_table,stream_buf[slot]));
        for(unsigned i=0;i<256u;i++){
            unsigned f=blk*256u+i,j=0;while(j<5u&&f>=ends[j])j++;
            unsigned pos=j?f-ends[j-1]:f+offset;
            const uint8_t *p=j<5u?baseline[j%2u]+pos*align:0;
            assert(stream_buf[slot][i*2u]==(p?packed(p):0u));
            assert(stream_buf[slot][i*2u+1u]==(p?packed(p+(ch-1u)*(align/ch)):0u));
        }
        stream_ring.completed=blk+1u;unsigned ix=99;uint64_t played;myy_track_cursor t;
        assert(myy_source_dma_snapshot(&source_ctl,blk+1u,&played,&t));
        unsigned j=0;while(j<4u&&played>ends[j])j++;
        assert(t.generation==(j?j:UINT32_MAX)&&t.frames==played-(j?ends[j-1u]:0u));
        bool event=myy_s31_source_cross_take(&ix);assert(event==(j!=visible));
        if(event){assert(ix==j%2u&&j==visible+1u&&!cross_can_join());visible=j;}
        if(cross_boundaries>=2u&&cross_notice){pending2=true;assert(!cross_can_join());}
        assert(myy_source_retire(&source_ctl,blk)&&check_account(4)==4);
        if(event){assert(cross_can_join());if(j<4u){
            unsigned id=(j+1u)%2u;const fs_entry *e=entries[id];
            unsigned fill=st_prime_entry(st,1,e);assert(fill==ST_PRIME_READ||fill==ST_PRIME_CACHED||fill==ST_PRIME_SAME);
            unsigned before=reads;
            
            assert(myy_flac_successor_prepare(&wav_src,e,&cross_next.info,cross_next.raw,cross_next.words));
            cross_next.service=st;cross_next.entry=*e;cross_next.index=id;cross_next.flac=cross_next.ready=true;
            assert(reads==before&&handles(st)==1);
        }}
        if(next_block<blocks){assert(pcm_fill(next_block));next_block++;}
    }
    assert(pending2&&visible==4u&&cross_boundaries==4u&&!cross_notice&&check_account(2)==2);
    assert(source_ctl.produced==total&&source_ctl.retired==total&&handles(st)==1&&wav_src.flac_md5_status==2u);
    myy_wav_close(&wav_src);assert(!handles(st));
}
int main(int argc,char **argv){assert(argc==7);unsigned na=file(argv[1],a,sizeof a),nb=file(argv[2],b,sizeof b);reset();exboot(0);
    fs_entry ea=load(10,"A.FLAC",a,na),eb=load(522,"B.FLAC",b,nb);st_service st={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));
    unsigned la=collect(&st,&ea,baseline[0]),lb=collect(&st,&eb,baseline[1]);
    static uint8_t ref[320000];assert(file(argv[5],ref,sizeof ref)==la&&!memcmp(ref,baseline[0],la));assert(file(argv[6],ref,sizeof ref)==lb&&!memcmp(ref,baseline[1],lb));
    /* Corrupt first frame CRC/header and verify preparation does not touch A.
     * FLAC fixtures have no padding, but parse metadata to locate the frame. */
    unsigned fo=4;while(1){unsigned last=b[fo]&128u;unsigned sz=((unsigned)b[fo+1]<<16)|((unsigned)b[fo+2]<<8)|b[fo+3];fo+=4+sz;if(last)break;}
    assert(fo<nb);b[fo]^=1;load(522,"B.FLAC",b,nb);
    wav_src=(myy_wav_source){0};assert(!st_mount(&st,0,capacity,blocks,cache,32));st_prime_attach(&st,prime);
    assert(!myy_wav_open_entry(&wav_src,&st,&ea));assert(st_prime_entry(&st,1,&eb)==ST_PRIME_READ);
    unsigned before=reads;assert(!myy_flac_successor_prepare(&wav_src,&eb,&cross_next.info,cross_next.raw,cross_next.words));assert(reads==before&&handles(&st)==1&&wav_src.frames==0);
    unsigned got;assert(!myy_wav_read(&wav_src,raw,slots,&got)&&got==256u&&!memcmp(raw,baseline[0],got*wav_src.info.align));
    myy_wav_close(&wav_src);b[fo]^=1;load(522,"B.FLAC",b,nb);
    assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open_entry(&wav_src,&st,&ea));before=reads;
    assert(!myy_flac_successor_prepare(&wav_src,&eb,&cross_next.info,cross_next.raw,cross_next.words));assert(reads==before&&handles(&st)==1);myy_wav_close(&wav_src);
    /* The next track's MD5 must restart at its first emitted sample. A bad
     * STREAMINFO MD5 can pass first-frame CRC, but may not finish as PASS. */
    b[26]^=1;load(522,"B.FLAC",b,nb);setup(&st,&ea,&eb,1024u);
    unsigned total=la/wav_src.info.align-1024u+lb/wav_src.info.align;
    bool failed=false;for(unsigned blk=0;blk<(total+255u)/256u;blk++){
        if(!pcm_fill(blk)){failed=true;break;}
        stream_ring.completed=blk+1u;unsigned ix;(void)myy_s31_source_cross_take(&ix);
        assert(myy_source_retire(&source_ctl,blk));
    }
    assert(failed&&cross_boundaries==1u&&wav_error==WAV_FORMAT&&wav_src.flac_md5_status==3u&&handles(&st)==1);
    myy_wav_close(&wav_src);b[26]^=1;load(522,"B.FLAC",b,nb);
    /* Full PCM path with every partial block split, plus invalidated identity. */
    for(unsigned off=0;off<256u;off++)run(&st,&ea,&eb,la,lb,1024u+off,false);
    run(&st,&ea,&eb,la,lb,1031u,true);
    for(unsigned off=0;off<256u;off+=17u)run_chain(&st,&ea,&eb,la,lb,1024u+off);
    puts("PASS 16 five-track FLAC chains with 32-block producer lead, 4 boundaries, exact PCM and cancellation accounting");
    printf("PASS rate=%s channels=%s: 256 production FLAC boundary offsets, raw reference PCM/CRC/MD5, DMA event, sample accounts, early handoff rejection and identity mismatch fallback\n",argv[3],argv[4]);
}
