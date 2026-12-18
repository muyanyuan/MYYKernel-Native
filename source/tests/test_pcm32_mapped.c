/* Actual WAV parser/storage path, synthetic SD schedule, no target timing claim. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "wav_source.h"
#include "sd_native.h"
#define SECTORS 200000u
#define HEAP 2048u
#define SPC 64u
#define CLUSTERS ((SECTORS-HEAP)/SPC)
#define FAT 32u
#define RUN 17u
static uint8_t cache[ST_LINES*ST_LINE_BYTES],ahead[ST_AHEAD_LINES*ST_LINE_BYTES],raw[2048],header[44];
static uint32_t slots[512],chain[CLUSTERS],inverse[CLUSTERS+2],links[CLUSTERS+2];
static unsigned calls,frames,bits,align,cluster_count,submitted,completed;
static uint64_t size,ready_at,base;
static unsigned slot,count;
static bool pending;
static st_service st;
static myy_wav_source src;
static void put16(uint8_t *p,unsigned v){p[0]=v;p[1]=v>>8;}
static void put32(uint8_t *p,unsigned v){put16(p,v);put16(p+2,v>>16);}
static uint8_t payload(uint64_t i){return (uint8_t)((i*71u)^(i>>7)^(i>>16)^0x9du);}
static uint8_t byte_at(uint64_t i){return i<44?header[i]:i<size?payload(i-44):0;}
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
static void setup(unsigned b,bool fragmented,unsigned kind){
    bits=b;align=2u*b/8u;frames=384000u*5u+13u;size=44u+(uint64_t)frames*align;
    cluster_count=(unsigned)((size+SPC*512u-1)/(SPC*512u));
    memset(header,0,sizeof header);memcpy(header,"RIFF",4);put32(header+4,(unsigned)size-8);memcpy(header+8,"WAVEfmt ",8);put32(header+16,16);put16(header+20,1);put16(header+22,2);put32(header+24,384000u);put32(header+28,384000u*align);put16(header+32,align);put16(header+34,bits);memcpy(header+36,"data",4);put32(header+40,frames*align);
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
    fs_entry e={.first=chain[0],.size=size,.valid=size,.contiguous=!fragmented};strcpy(e.name,"TEST.WAV");
    assert(!myy_wav_open_entry(&src,&st,&e));assert(src.info.bits==b&&src.info.frames==frames);
    if(fragmented)assert(!st_hires_supported(&st,src.handle));
    assert(!st_hires_prepare(&st,src.handle)&&st_hires_supported(&st,src.handle));
    assert(st.hires_runs==(fragmented?(cluster_count+RUN-1u)/RUN:0));
    src.hires_cache_only=true;
}
static void complete(void){assert(pending);backend(0,base,count,ahead+slot*ST_LINE_BYTES);st.ahead[slot]=(st_line){base,count,true};pending=false;completed++;}
static void pump(uint64_t now,unsigned delay){
    if(pending&&now>=ready_at)complete();
    if(!pending&&st_hires_plan(&st,src.handle,&slot,&base,&count)){
        assert(slot>=ST_AHEAD_NORMAL_LINES&&slot<ST_AHEAD_LINES);st.ahead[slot].valid=false;pending=true;ready_at=now+delay;submitted++;
    }
}
static void prefill(void){for(unsigned i=0;i<ST_HIRES_LINES;i++){pump(0,0);if(pending)complete();}}
static void verify(unsigned start,unsigned n){
    for(unsigned i=0;i<n*align;i++)assert(raw[i]==payload((uint64_t)start*align+i));
    for(unsigned i=0;i<n*2u;i++){uint32_t v=0;for(unsigned j=0;j<bits/8u;j++)v|=(uint32_t)raw[i*(bits/8u)+j]<<(8u*j);assert(slots[i]==v<<(32u-bits));}
}
static void run(unsigned b,bool fragmented,unsigned kind){
    setup(b,fragmented,kind);prefill();unsigned initial=calls,initial_completed=completed,produced=0;uint32_t dcrc=~0u,scrc=~0u;
    while(produced<frames){
        uint64_t t=(uint64_t)produced*1000000u/384000u;
        pump(t,submitted==23u?20000u:3500u);
        unsigned n=frames-produced>256u?256u:frames-produced,got=0;
        assert(st_hires_ready(&st,src.handle,n*align));assert(!myy_wav_read(&src,raw,slots,&got)&&got==n);verify(produced,n);
        dcrc=sd_crc32_update(dcrc,raw,n*align);
        for(unsigned i=0;i<n*2u;i++){uint8_t word[4];put32(word,slots[i]);scrc=sd_crc32_update(scrc,word,4);}
        produced+=n;
    }
    if(pending)complete();
    assert(src.frames==frames&&calls-initial==completed-initial_completed);
    printf("PASS %u-bit %s %s frames=%u runs=%u windows=%u DATA_CRC=%08x SLOT_CRC=%08x no demand reads (synthetic 3.5ms + 20ms delay)\n",b,fragmented?"mapped":"contiguous",kind==1?"FAT32":"exFAT",frames,st.hires_runs,completed,(unsigned)~dcrc,(unsigned)~scrc);
    assert(!myy_wav_seek_pcm(&src,131071));uint64_t pos=st.slot[src.handle&3].file.pos;memset(raw,0x5a,sizeof raw);
    assert(!st_hires_read(&st,src.handle,raw,256u*align));assert(st.slot[src.handle&3].file.pos==pos);for(unsigned i=0;i<sizeof raw;i++)assert(raw[i]==0x5a);
    prefill();unsigned got=0;assert(!myy_wav_read(&src,raw,slots,&got)&&got==256);verify(131071,got);
    uint32_t h=src.handle;myy_wav_close(&src);assert(!st_hires_supported(&st,h));
}
int main(void){
    run(32,false,2);run(32,true,2);run(24,true,1);
    setup(32,true,2);unsigned used=99;fs_run small[1];fs_file *f=&st.slot[src.handle&3].file;
    assert(fs_map_runs(f,small,1,ST_HIRES_MAX_CLUSTERS,&used)==FS_UNSUPPORTED&&used==0);
    assert(fs_map_runs(f,small,1,1,&used)==FS_UNSUPPORTED&&used==0);
    links[chain[0]]=chain[0];st.volume.cache_ok=false;
    assert(st_hires_prepare(&st,src.handle)==FS_CHAIN&&!st_hires_supported(&st,src.handle));
    links[chain[0]]=0xffffffffu;st.volume.cache_ok=false;
    assert(st_hires_prepare(&st,src.handle)==FS_CHAIN&&!st_hires_supported(&st,src.handle));
    puts("PASS seek atomicity, stale handle, map capacity, cluster limit, cycle and truncated chain rejection");return 0;
}
