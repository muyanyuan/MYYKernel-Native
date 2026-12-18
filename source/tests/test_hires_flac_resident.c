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
static uint64_t size,ready_at,base;
static unsigned slot,count;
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
    if(fragmented)assert(!st_hires_supported(&st,src.handle));
    assert(!st_hires_prepare(&st,src.handle)&&st_hires_supported(&st,src.handle));
    assert(st.hires_runs==(fragmented?(cluster_count+RUN-1u)/RUN:0));
    assert(myy_wav_hires_begin(&src)==supported);
}
static void complete(void){assert(pending);backend(0,base,count,ahead+slot*ST_LINE_BYTES);st.ahead[slot]=(st_line){base,count,true};pending=false;completed++;}
static void pump(uint64_t now,unsigned delay){
    if(pending&&now>=ready_at)complete();
    if(!pending&&st_hires_plan(&st,src.handle,&slot,&base,&count)){
        assert(slot>=ST_AHEAD_NORMAL_LINES&&slot<ST_AHEAD_LINES);st.ahead[slot].valid=false;pending=true;ready_at=now+delay;submitted++;
    }
}
static void prefill(void){for(unsigned i=0;i<ST_HIRES_LINES;i++){pump(0,0);if(pending)complete();}}

static uint8_t *load(const char *path,unsigned *n){FILE *f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>0&&size<64000000);rewind(f);uint8_t *p=malloc((size_t)size);assert(p&&fread(p,1,(size_t)size,f)==(size_t)size);fclose(f);*n=(unsigned)size;return p;}
static void verify(unsigned start,unsigned n){
    assert(!memcmp(raw,expected+(uint64_t)start*align,n*align));
    for(unsigned i=0;i<n;i++)for(unsigned c=0;c<2;c++){
        const uint8_t *p=raw+i*align+(src.info.channels==1?0:c*bits/8u);uint32_t v=0;
        for(unsigned j=0;j<bits/8u;j++)v|=(uint32_t)p[j]<<(8u*j);
        assert(slots[2u*i+c]==v<<(32u-bits));
    }
}
static void run(bool fragmented,unsigned kind){
    setup(fragmented,kind,true);
    /* Clear both ordinary and ahead lines to force a miss, without moving the input cursor. */
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    for(unsigned i=0;i<ST_AHEAD_LINES;i++)st.ahead[i].valid=false;
    unsigned old=calls,got=99;uint64_t pos=st.slot[src.handle&3].file.pos;
    assert(!myy_wav_hires_ready(&src,256));
    if(bits==32u){bool primed=true;assert(!myy_wav_hires_prime(&src,&primed)&&!primed&&!src.frames&&calls==old);}
    assert(myy_wav_read(&src,raw,slots,&got)==WAV_IO&&got==0);
    assert(!src.frames&&st.slot[src.handle&3].file.pos==pos&&calls==old);
    prefill();
    if(bits==32u){
        bool ready=false;unsigned before=calls;
        assert(!myy_wav_hires_wide_step(&src,256,&ready));
        assert(!src.frames&&calls==before);
        if(!ready){
            assert(src.flac_wide_pending);
            /* Interrupted decode cannot be consumed or leave an invalid descriptor. */
            assert(myy_wav_read(&src,raw,slots,&got)==WAV_IO&&got==0);
            myy_wav_hires_end(&src);assert(!src.flac_wide_pending);
            assert(myy_wav_hires_begin(&src));prefill();
        }
    }
    unsigned initial=calls,initial_completed=completed,produced=0;uint32_t dcrc=~0u,scrc=~0u;
    while(produced<frames){
        uint64_t t=(uint64_t)produced*1000000u/src.info.rate;
        pump(t,submitted==23u?20000u:3500u);
        unsigned n=frames-produced>256u?256u:frames-produced;
        assert(myy_wav_hires_ready(&src,n));
        if(bits==32u){
            bool ready=false;unsigned before=calls,steps=0;
            do{
                assert(!myy_wav_hires_wide_step(&src,n,&ready));
                assert(src.frames==produced&&calls==before);
                assert(++steps<=256u);
            }while(!ready);
        }
        assert(!myy_wav_read(&src,raw,slots,&got)&&got==n);verify(produced,n);
        dcrc=sd_crc32_update(dcrc,raw,n*align);
        for(unsigned i=0;i<n*2u;i++){uint8_t word[4];put32(word,slots[i]);scrc=sd_crc32_update(scrc,word,4);}
        produced+=n;
    }
    if(pending)complete();
    if(bits==32u){bool primed=true;assert(!myy_wav_hires_prime(&src,&primed)&&!primed&&src.flac_primed_blocks>0&&src.flac_wide_steps>0&&!src.flac_wide_pending);}
    assert(src.frames==frames&&calls-initial==completed-initial_completed&&src.flac_md5_status==2);
    printf("PASS %u Hz %u-bit %u-channel %s frames=%u windows=%u DATA_CRC=%08x SLOT_CRC=%08x MD5=PASS demand=0\n",src.info.rate,bits,src.info.channels,fragmented?"mapped":"contiguous",frames,completed,(unsigned)~dcrc,(unsigned)~scrc);
    myy_wav_hires_end(&src);assert(!src.hires_cache_only);myy_wav_close(&src);
}
static void negative(void){
    uint8_t saved[3];memcpy(saved,encoded+15,3);
    memset(encoded+15,0,3);setup(false,2,false);myy_wav_close(&src);
    encoded[15]=0;encoded[16]=128;encoded[17]=1;setup(false,2,false);myy_wav_close(&src);
    encoded[16]=0;encoded[17]=1;setup(false,2,true);prefill();
    unsigned got=99,old=calls;assert(myy_wav_hires_ready(&src,256));
    assert(myy_wav_read(&src,raw,slots,&got)==WAV_FORMAT&&got==0&&src.frames==0&&calls==old);
    myy_wav_close(&src);memcpy(encoded+15,saved,3);
    puts("PASS missing/oversized frame bound rejected; false tiny bound fails before publishing PCM");
}
int main(int argc,char **argv){assert(argc==3||argc==4);encoded=load(argv[1],&encoded_n);expected=load(argv[2],&expected_n);if(argc==4){myy_wav_flac32_card_authorize(true);}run(false,2);run(true,2);negative();free(encoded);free(expected);return 0;}
