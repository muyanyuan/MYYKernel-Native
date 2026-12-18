/* Guarded FLAC source + actual storage map; synthetic SD timing only. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "wav_source.h"
#include "sd_native.h"
#define SECTORS 200000u
#define HEAP 2048u
#define SPC 64u
#define CLUSTERS ((SECTORS-HEAP)/SPC)
#define FAT 32u
#define RUN 17u
static uint8_t cache[ST_LINES*ST_LINE_BYTES],ahead[ST_AHEAD_LINES*ST_LINE_BYTES],raw[2048];
static uint32_t slots[512],chain[CLUSTERS],inverse[CLUSTERS+2],links[CLUSTERS+2];
static unsigned calls,frames,bits,align,cluster_count,submitted,completed;
static uint8_t *encoded,*expected; static unsigned encoded_n,expected_n;
static uint64_t size;
static bool pending;
static st_service st;
static myy_wav_source src;
static void put16(uint8_t *p,unsigned v){p[0]=v;p[1]=v>>8;}
static void put32(uint8_t *p,unsigned v){put16(p,v);put16(p+2,v>>16);}
static uint8_t byte_at(uint64_t i){return i<size?encoded[i]:0;}
static bool backend(void *ctx,uint64_t lba,unsigned n,uint8_t *out){
    (void)ctx;calls++;assert(lba+n<=SECTORS);
    for(unsigned s=0;s<n;s++,lba++,out+=512){
        if(lba>=FAT&&lba<FAT+(CLUSTERS+2u+127u)/128u){
            for(unsigned j=0;j<128;j++){unsigned k=(unsigned)(lba-FAT)*128u+j;put32(out+j*4,k<CLUSTERS+2u?links[k]:0);}
        }else if(lba>=HEAP){
            unsigned c=(unsigned)(lba-HEAP)/SPC+2u,idx=inverse[c];
            if(idx==UINT32_MAX)memset(out,0xcc,512);
            else {uint64_t off=((uint64_t)idx*SPC+(lba-HEAP)%SPC)*512u;for(unsigned j=0;j<512;j++)out[j]=byte_at(off+j);}
        }else memset(out,0,512);
    }
    return true;
}
static bool sector_cb(void *ctx,uint64_t lba,uint8_t *out){return backend(ctx,lba,1,out);}
static void setup(bool fragmented,unsigned kind,bool supported){
    size=encoded_n;cluster_count=(unsigned)((size+SPC*512u-1)/(SPC*512u));
    memset(inverse,0xff,sizeof inverse);memset(links,0,sizeof links);
    for(unsigned i=0;i<cluster_count;i++){
        unsigned c=fragmented?2u+((i/RUN*37u)%80u)*32u+i%RUN:2u+i;
        assert(c<CLUSTERS+2u&&inverse[c]==UINT32_MAX);chain[i]=c;inverse[c]=i;
        if(i)links[chain[i-1]]=c;
    }
    links[chain[cluster_count-1]]=0xffffffffu;
    st=(st_service){0};st.online=true;st.sectors=SECTORS;st.blocks=32;st.read=backend;st.cache=cache;
    st.volume=(fs_volume){.kind=kind,.spc=SPC,.clusters=CLUSTERS,.heap=HEAP,.fat=FAT,.dev={0,SECTORS,sector_cb}};
    for(unsigned i=0;i<ST_LINES;i++)st.recent[i]=(uint8_t)i;
    st_ahead_attach(&st,ahead);src=(myy_wav_source){0};calls=submitted=completed=0;pending=false;
    fs_entry e={.first=chain[0],.size=size,.valid=size,.contiguous=!fragmented};strcpy(e.name,"TEST.FLAC");
    assert(!myy_wav_open_entry(&src,&st,&e));assert(src.flac&&myy_wav_hires_flac_supported(&src)==supported);
    bits=src.info.bits;align=src.info.align;frames=(unsigned)src.info.frames;assert((uint64_t)frames*align==expected_n);
    assert(!supported&&!src.hires_cache_only);
}
static uint8_t *load(const char *path,unsigned *n){FILE *f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>0&&size<64000000);rewind(f);uint8_t *p=malloc((size_t)size);assert(p&&fread(p,1,(size_t)size,f)==(size_t)size);fclose(f);*n=(unsigned)size;return p;}
static void verify(unsigned start,unsigned n){
    assert(!memcmp(raw,expected+(uint64_t)start*align,n*align));
    for(unsigned i=0;i<n;i++)for(unsigned c=0;c<2;c++){
        const uint8_t *p=raw+i*align+(src.info.channels==1?0:c*bits/8u);uint32_t v=0;
        for(unsigned j=0;j<bits/8u;j++)v|=(uint32_t)p[j]<<(8u*j);
        assert(slots[2u*i+c]==v<<(32u-bits));
    }
}
static void run(bool fragmented,bool force_miss,unsigned offset,unsigned trailer){
    setup(fragmented,2,false);
    unsigned produced=0,got=0,nonaligned=0;
    if(offset){assert(!myy_wav_read_limit(&src,raw,slots,&got,offset)&&got==offset);verify(0,got);produced=got;}
    while(produced<frames){
        if(force_miss){for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;}
        unsigned old=calls,blocks=src.flac_blocks,fp=src.frame_pos,fc=src.frame_count,md5=src.flac_md5_status;
        uint64_t before=src.frames;
        bool primed=myy_wav_legacy_prime(&src);
        assert(calls==old&&src.frames==before&&src.flac_md5_status==md5);
        if(primed){assert(fc-fp<256&&src.frame_pos==0&&src.flac_blocks==blocks+1u&&src.flac_tail_count==fc-fp);if(fc!=fp)nonaligned++;}
        else{assert(src.frame_pos==fp&&src.frame_count==fc&&src.flac_blocks==blocks);}
        assert(!myy_wav_legacy_prime(&src));assert(calls==old);
        assert(!myy_wav_read(&src,raw,slots,&got)&&got>0);verify(produced,got);produced+=got;
    }
    assert(produced==frames&&src.flac_md5_status==2&&src.flac_prime_attempts>0&&src.flac_trailing_bytes==trailer);
    if(offset&&!force_miss&&src.flac_max_block==1024)assert(nonaligned>0);
    /* One normal-runtime prime opportunity, then immediate PCM demand.
     * This must finish synchronously or roll back, never leak a pending
     * transaction into the demand path. The small contiguous fixtures
     * are known to admit enough cached data to finish at least one frame. */
    assert(!src.flac_prime_pending&&src.flac_prime_slices==0&&src.flac_prime_demand==0);
    if(!force_miss&&!fragmented&&src.flac_max_block==1024)assert(src.flac_primed_blocks>0);
    printf("NONALIGNED=%u TRAILER=%u OFFSET=%u ",nonaligned,trailer,offset);
    printf("PASS legacy %u Hz %u-bit %s force_miss=%u frames=%u attempts=%u primed=%u cache_miss=%u rollback=%u MD5=PASS no speculative demand I/O\n",src.info.rate,bits,fragmented?"fragmented":"contiguous",force_miss,frames,src.flac_prime_attempts,src.flac_primed_blocks,src.flac_prime_cache_miss,src.flac_prime_rollback);
    assert(src.flac_primed_blocks+src.flac_prime_cache_miss+src.flac_prime_rollback==src.flac_prime_attempts);
    myy_wav_close(&src);
}
static void seek_run(void){
    setup(false,2,false);
    unsigned got=0;assert(!myy_wav_read(&src,raw,slots,&got)&&got);
    uint64_t target=src.info.frames/3u+1u;
    assert(!myy_wav_seek_index(&src,333,&target)&&src.frames<=target);
    while(src.frames<target)assert(!myy_wav_discard_frame(&src,target,raw));
    unsigned tries=src.flac_prime_attempts,success=src.flac_primed_blocks;
    unsigned produced=(unsigned)src.frames;
    bool discarded=false;
    while(produced<frames){
        unsigned old=calls;bool primed=myy_wav_legacy_prime(&src);assert(calls==old);
        /* Seek forward a few samples while a staged tail is live. */
        if(primed&&!discarded&&src.flac_tail_count>5u&&produced+5u<frames){
            uint64_t to=src.frames+5u;
            assert(!myy_wav_seek_index(&src,333,&to)&&to==src.frames+5u);
            assert(!myy_wav_discard_frame(&src,to,raw)&&src.frames==to);
            produced+=5u;discarded=true;
        }
        assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(produced,got);produced+=got;
    }
    assert(src.frames==frames&&src.flac_prime_attempts>tries);
    if(src.flac_max_block==1024)assert(src.flac_primed_blocks>success&&discarded);
    printf("PASS actual SEEK suffix PCM exact attempts=%u primed=%u live-tail-seek=%u MD5=%u\n",src.flac_prime_attempts-tries,src.flac_primed_blocks-success,discarded,src.flac_md5_status);
    myy_wav_close(&src);
}
static void cold_seek(bool fragmented,bool sparse){
    setup(fragmented,2,false);
    uint64_t target=src.info.frames*9u/10u;
    assert(!myy_wav_seek_index(&src,900,&target));
    assert(src.frames<=target&&src.frames>0&&target-src.frames<4u*src.flac_max_block);
    unsigned steps=0,got=0;
    while(src.frames<target){assert(!myy_wav_discard_frame_step(&src,target,raw));assert(++steps<1000u);}
    unsigned produced=(unsigned)src.frames;
    while(produced<frames){assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(produced,got);produced+=got;}
    assert(src.flac_md5_status==4u);
    printf("PASS cold %s resume fragmented=%u exact suffix steps=%u\n",sparse?"sparse-table":"no-table",fragmented,steps);
    myy_wav_close(&src);
}
static void corrupt_tail(void){
    encoded[encoded_n-129u]^=1u;setup(false,2,false);
    unsigned produced=0,got=0;wav_result e;
    do{(void)myy_wav_legacy_prime(&src);e=myy_wav_read(&src,raw,slots,&got);if(!e){assert(got);verify(produced,got);produced+=got;}}while(!e&&produced<frames);
    assert(e==WAV_FORMAT&&got==0&&produced<frames&&src.flac_error_stage==4u&&src.flac_trailing_bytes==0);
    printf("PASS corrupted final CRC rejected, no final PCM published STAGE=%u\n",src.flac_error_stage);
    myy_wav_close(&src);encoded[encoded_n-129u]^=1u;
}
/* Drive the actual firmware step API with different scheduling patterns.
 * A step may never issue backend I/O, publish partial PCM or move MD5/cursor. */
static void sliced_run(unsigned policy){
    setup(policy==3,2,false);
    unsigned produced=0,got=0;bool cancelled=false;
    assert(!myy_wav_read_limit(&src,raw,slots,&got,137)&&got==137);verify(0,got);produced=got;
    while(produced<frames){
        unsigned old=calls,blocks=src.flac_blocks,fp=src.frame_pos,fc=src.frame_count,md5=src.flac_md5_status;
        bool primed=myy_wav_legacy_prime_step(&src);
        assert(calls==old&&src.frames==produced&&src.flac_md5_status==md5);
        if(src.flac_prime_pending){assert(!primed&&src.frame_pos==fp&&src.frame_count==fc&&src.flac_blocks==blocks);}
        if(policy==0||policy==3){
            unsigned steps=0;
            while(src.flac_prime_pending){
                if(policy==3&&steps==1)for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
                primed=myy_wav_legacy_prime_step(&src);assert(++steps<1000u&&calls==old&&src.frames==produced&&src.flac_md5_status==md5);
                if(src.flac_prime_pending)assert(!primed&&src.frame_pos==fp&&src.frame_count==fc&&src.flac_blocks==blocks);
            }
        }else if(policy==2&&src.flac_prime_pending&&!cancelled){
            unsigned c=src.flac_prime_cancelled;uint64_t to=produced;
            assert(!myy_wav_seek_index(&src,0,&to)&&to==produced&&!src.flac_prime_pending&&src.flac_prime_cancelled==c+1u);
            cancelled=true;
        }
        assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(produced,got);produced+=got;
        assert(!src.flac_prime_pending);
    }
    assert(src.flac_md5_status==2&&src.flac_prime_slices>0);
    if(policy==0&&src.flac_max_block==1024)assert(src.flac_primed_blocks>0);
    if(policy==1&&src.flac_max_block==1024)assert(src.flac_prime_demand>0);
    if(policy==2&&src.flac_max_block==1024)assert(cancelled&&src.flac_prime_cancelled==1u);
    assert(src.flac_prime_attempts==src.flac_primed_blocks+src.flac_prime_cache_miss+src.flac_prime_rollback+src.flac_prime_demand+src.flac_prime_cancelled);
    printf("PASS sliced prime policy=%u steps=%u primed=%u demand=%u cancel=%u miss=%u MD5=PASS\n",policy,src.flac_prime_slices,src.flac_primed_blocks,src.flac_prime_demand,src.flac_prime_cancelled,src.flac_prime_cache_miss);
    myy_wav_close(&src);
}
static void sliced_corrupt(void){
    encoded[encoded_n-129u]^=1u;setup(false,2,false);
    unsigned produced=0,got=0;wav_result e;
    do{(void)myy_wav_legacy_prime_step(&src);e=myy_wav_read(&src,raw,slots,&got);if(!e){assert(got);verify(produced,got);produced+=got;}}while(!e&&produced<frames);
    assert(e==WAV_FORMAT&&got==0&&produced<frames&&src.flac_error_stage==4u&&!src.flac_prime_pending);
    puts("PASS sliced demand corrupted final CRC rejected");
    myy_wav_close(&src);encoded[encoded_n-129u]^=1u;
}
/* Runtime-like cadence: bounded idle slices interleaved with DMA-sized
 * demand, no unlimited completion loop. Check both PCM banks at every slot. */
static void early_run(unsigned policy,bool corrupt){
    if(corrupt)encoded[encoded_n-129u]^=1u;
    setup(policy==3,2,false);
    unsigned produced=0,got=0,verified=0;bool cancelled=false;wav_result e=WAV_OK;
    assert(!myy_wav_read_limit(&src,raw,slots,&got,137)&&got==137);verify(0,got);produced=got;
    while(produced<frames){
        /* Explicitly model a completed current-file prefetch at the same
         * logical cursor used by the production SD coordinator. The decoder
         * itself is checked separately for zero backend calls. */
        if(policy==0||policy==2){uint64_t base;unsigned n;
            if(st_ahead_plan_file(&st,src.handle,&base,&n)){
                assert(backend(0,base,n,ahead));st.ahead[0]=(st_line){base,n,true};
            }
        }
        unsigned old=calls,fp=src.frame_pos,fc=src.frame_count,blocks=src.flac_blocks,md5=src.flac_md5_status;
        unsigned steps=policy==1?1u:5u;
        for(unsigned i=0;i<steps;i++){
            if(policy==3&&i==1)for(unsigned j=0;j<ST_LINES;j++)st.line[j].valid=false;
            (void)myy_wav_early_prime_step(&src);
            assert(calls==old&&src.frames==produced&&src.frame_pos==fp&&src.frame_count==fc&&src.flac_blocks==blocks&&src.flac_md5_status==md5);
        }
        if(src.flac_early_count)verified++;
        if(policy==2&&!cancelled&&(src.flac_early_pending||src.flac_early_count)){
            uint64_t target=produced;unsigned drops=src.flac_early_drops;
            assert(!myy_wav_seek_index(&src,0,&target)&&target==produced);
            assert(!src.flac_early_pending&&!src.flac_early_count&&src.flac_early_drops==drops+1);cancelled=true;
        }
        (void)myy_wav_legacy_prime(&src);assert(calls==old);
        e=myy_wav_read(&src,raw,slots,&got);
        if(e)break;
        assert(got);verify(produced,got);produced+=got;
    }
    if(corrupt)assert(e==WAV_FORMAT&&got==0&&produced<frames&&src.flac_error_stage==4u);
    else assert(!e&&produced==frames&&src.flac_md5_status==2&&!src.flac_early_pending&&!src.flac_early_count);
    if(src.flac_max_block>=1152){assert(src.flac_early_attempts>0);if(policy==0&&!corrupt)assert(src.flac_early_hits>0&&verified>0);if(policy==2)assert(cancelled);}
    else assert(!src.flac_early_attempts);
    printf("PASS early private bank policy=%u corrupt=%u block=%u attempts=%u hits=%u misses=%u drops=%u steps=%u legacy_or_early=%u PCM=%s\n",policy,corrupt,src.flac_max_block,src.flac_early_attempts,src.flac_early_hits,src.flac_early_misses,src.flac_early_drops,src.flac_early_steps,src.flac_primed_blocks,corrupt?"CRC_REJECT":"MD5_PASS");
    myy_wav_close(&src);if(corrupt)encoded[encoded_n-129u]^=1u;
}
static void early_seek(void){
    setup(false,2,false);unsigned got=0;uint64_t target=0;bool staged=false;
    for(unsigned i=0;i<256u&&src.frames<frames;i++){
        assert(!myy_wav_read(&src,raw,slots,&got)&&got);
        uint64_t base;unsigned n;
        if(st_ahead_plan_file(&st,src.handle,&base,&n)){assert(backend(0,base,n,ahead));st.ahead[0]=(st_line){base,n,true};}
        for(unsigned j=0;j<5u;j++)(void)myy_wav_early_prime_step(&src);
        if(src.flac_early_count){staged=true;break;}
    }
    if(src.flac_max_block>=1152u)assert(staged);
    unsigned drops=src.flac_early_drops;target=frames*8ull/10ull;
    assert(!myy_wav_seek_index(&src,800,&target)&&src.frames<=target&&!src.flac_early_count&&!src.flac_early_pending);
    if(staged)assert(src.flac_early_drops==drops+1);
    while(src.frames<target)assert(!myy_wav_discard_frame_step(&src,target,raw));
    while(src.frames<frames){unsigned at=(unsigned)src.frames;assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(at,got);}
    assert(src.frames==frames&&(src.flac_md5_status==2u||src.flac_md5_status==4u));
    printf("PASS early bank far seek cancellation block=%u staged=%u suffix PCM exact\n",src.flac_max_block,staged);
    myy_wav_close(&src);
}
int main(int argc,char **argv){assert(argc==3||argc==4);encoded=load(argv[1],&encoded_n);expected=load(argv[2],&expected_n);if(argc==4){cold_seek(false,true);cold_seek(true,true);free(encoded);free(expected);return 0;}run(false,false,0,0);run(true,false,0,0);run(false,true,0,0);run(true,true,0,0);run(false,false,137,0);run(true,false,137,0);run(false,true,137,0);run(true,true,137,0);seek_run();cold_seek(false,false);cold_seek(true,false);for(unsigned p=0;p<4;p++)sliced_run(p);
    encoded=realloc(encoded,encoded_n+128);assert(encoded);memset(encoded+encoded_n,0x5a,128);encoded_n+=128;run(false,false,137,128);corrupt_tail();sliced_corrupt();for(unsigned p=0;p<4;p++)early_run(p,false);early_run(0,true);early_seek();free(encoded);free(expected);return 0;}
