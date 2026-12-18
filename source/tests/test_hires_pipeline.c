/* Host qualification of the actual contiguous-file planner and WAV reader.
 * Time is a synthetic SD completion schedule, not a target benchmark. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "wav_source.h"
#include "sd_native.h"
#define FIRST 606u
#define SECTORS 350000u
static uint8_t cache[ST_LINES*ST_LINE_BYTES],ahead[ST_AHEAD_LINES*ST_LINE_BYTES];
static uint8_t header[44],raw[1536];
static uint32_t slots[512];
static unsigned calls,rate,frames;
static uint64_t file_size;
static const uint8_t *file_pcm;
static void put16(uint8_t *p,unsigned v){p[0]=v;p[1]=v>>8;}
static void put32(uint8_t *p,unsigned v){put16(p,v);put16(p+2,v>>16);}
static uint8_t payload(uint64_t i){return file_pcm?file_pcm[i]:(uint8_t)((i*41u)^(i>>8)^(i>>16)^0xa5u);}
static uint8_t disk_byte(uint64_t off){return off<44u?header[off]:off<file_size?payload(off-44u):0u;}
static bool backend(void *ctx,uint64_t lba,unsigned n,uint8_t *out){
    (void)ctx;calls++;assert(lba+n<=SECTORS);
    for(unsigned i=0;i<n*512u;i++){
        uint64_t addr=lba*512u+i;
        out[i]=addr>=FIRST*512u?disk_byte(addr-FIRST*512u):0;
    }
    return true;
}
static st_service st;
static myy_wav_source src;
static unsigned transfers,misses,submits;
static uint64_t ready_at;
static unsigned pending_slot,pending_count;
static uint64_t pending_base;
static bool pending;
static void complete(void){
    assert(pending);backend(0,pending_base,pending_count,ahead+pending_slot*ST_LINE_BYTES);
    st.ahead[pending_slot]=(st_line){pending_base,pending_count,true};pending=false;transfers++;
}
static void pump(uint64_t t,unsigned delay){
    if(pending&&t>=ready_at)complete();
    if(pending)return;
    if(st_hires_plan(&st,src.handle,&pending_slot,&pending_base,&pending_count)){
        assert(pending_slot>=ST_AHEAD_NORMAL_LINES&&pending_slot<ST_AHEAD_LINES);
        /* No eviction of unconsumed input in the current horizon. */
        if(st.ahead[pending_slot].valid){
            uint64_t cur=FIRST+st.slot[src.handle&3u].file.pos/512u;
            assert(st.ahead[pending_slot].base+st.ahead[pending_slot].count<=cur||st.ahead[pending_slot].base>cur+32u*(ST_HIRES_LINES-1u));
        }
        st.ahead[pending_slot].valid=false;pending=true;ready_at=t+delay;submits++;
    }
}
static void init(unsigned r,unsigned duration){
    rate=r;frames=r*duration+13u;file_size=44u+(uint64_t)frames*6u;
    assert(FIRST+(file_size+511u)/512u<SECTORS);
    memset(header,0,sizeof header);memcpy(header,"RIFF",4);put32(header+4,(unsigned)file_size-8u);memcpy(header+8,"WAVEfmt ",8);put32(header+16,16);put16(header+20,1);put16(header+22,2);put32(header+24,rate);put32(header+28,rate*6);put16(header+32,6);put16(header+34,24);memcpy(header+36,"data",4);put32(header+40,frames*6);
    st=(st_service){0};st.online=true;st.sectors=SECTORS;st.blocks=32;st.cache=cache;st.read=backend;st.volume=(fs_volume){.kind=2,.spc=1,.clusters=SECTORS-600,.heap=600,.dev={0,SECTORS,0}};
    /* Minimal read-only mounted-volume fixture. Mount I/O is covered by
     * test_storage_resident; open WAV via the real storage and parser here. */
    st.volume.dev.ctx=&st;
    for(unsigned i=0;i<ST_LINES;i++)st.recent[i]=(uint8_t)i;
    st_ahead_attach(&st,ahead);src=(myy_wav_source){0};calls=transfers=misses=submits=0;pending=false;
}
/* Sector callback for the actual fs_read path (header only). */
static bool sector_cb(void *ctx,uint64_t lba,uint8_t *out){(void)ctx;return backend(0,lba,1,out);}
static void open_wave(void){
    fs_entry e={.first=8,.size=file_size,.valid=file_size,.contiguous=true};strcpy(e.name,"HIRESTEST.WAV");
    st.volume.dev.read=sector_cb;
    assert(!myy_wav_open_entry(&src,&st,&e));assert(src.info.rate==rate&&src.info.frames==frames&&st_hires_supported(&st,src.handle));
    /* No legacy window is needed for this test; validate disjoint slots. */
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    src.hires_cache_only=true;
}
static void prefill(void){for(unsigned i=0;i<ST_HIRES_LINES;i++){pump(0,0);if(pending)complete();}}
static void run(unsigned r,const char *path,unsigned duration){
    init(r,duration);uint8_t *loaded=0;
    if(path){
        FILE *fp=fopen(path,"rb");assert(fp);assert(!fseek(fp,0,SEEK_END));long size=ftell(fp);assert(size>44&&size<20000000);rewind(fp);
        loaded=malloc((size_t)size);assert(loaded&&fread(loaded,1,(size_t)size,fp)==(size_t)size);fclose(fp);
        assert(!memcmp(loaded,"RIFF",4)&&!memcmp(loaded+36,"data",4));
        file_size=(uint64_t)size;frames=(unsigned)(size-44)/6u;assert(file_size==44u+frames*6u);
        memcpy(header,loaded,44);file_pcm=loaded+44;
    }
    open_wave();prefill();assert(transfers==ST_HIRES_LINES);
    unsigned produced=0,reads_at_start=calls,blocks=0;uint32_t crc=~0u,expect=~0u;
    while(produced<frames){
        uint64_t now=(uint64_t)produced*1000000u/r;
        /* one 30 ms outlier after the reserve has been primed; remaining
         * transfers take 6.6 ms (synthetic, not measured by this program). */
        pump(now,submits==23u?30000u:6600u);
        unsigned take=frames-produced>256u?256u:frames-produced;
        assert(st_hires_ready(&st,src.handle,take*6u));
        unsigned n=0,before=calls;
        assert(!myy_wav_read(&src,raw,slots,&n)&&n==take&&calls==before);
        for(unsigned i=0;i<n*6u;i++){uint8_t v=payload((uint64_t)produced*6u+i);assert(raw[i]==v);expect=sd_crc32_update(expect,&v,1);}
        for(unsigned i=0;i<n*2u;i++){unsigned j=i*3u;uint32_t v=((uint32_t)raw[j]<<8)|((uint32_t)raw[j+1]<<16)|((uint32_t)raw[j+2]<<24);assert(slots[i]==v);}
        crc=sd_crc32_update(crc,raw,n*6u);produced+=n;blocks++;
    }
    if(pending)complete();
    assert(crc==expect&&src.frames==frames&&calls-reads_at_start==transfers-ST_HIRES_LINES);
    printf("PASS %u Hz 24-bit stereo: %u frames %u PCM blocks %u async windows CRC=%08x; no demand reads, 6.6ms synthetic transfers + one 30ms outlier\n",r,frames,blocks,transfers,(unsigned)~crc);
    uint32_t handle=src.handle;myy_wav_close(&src);assert(!st_hires_ready(&st,handle,1));free(loaded);file_pcm=0;
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--long")){run(384000u,0,60);return 0;}
    run(352800u,0,5);run(384000u,0,5);
    if(argc==3){run(352800u,argv[1],5);run(384000u,argv[2],5);}
    init(384000u,1);open_wave();prefill();
    /* Seek beyond all buffered data; a miss must not modify destination or cursor. */
    assert(!myy_wav_seek_pcm(&src,100003));uint64_t pos=st.slot[src.handle&3u].file.pos;
    memset(raw,0x5a,sizeof raw);assert(!st_hires_ready(&st,src.handle,sizeof raw));assert(!st_hires_read(&st,src.handle,raw,sizeof raw));
    assert(st.slot[src.handle&3u].file.pos==pos);for(unsigned i=0;i<sizeof raw;i++)assert(raw[i]==0x5a);
    unsigned calls0=calls,n0=99;assert(myy_wav_read(&src,raw,slots,&n0)==WAV_IO&&n0==0&&calls==calls0&&src.frames==100003u);
    assert(st.slot[src.handle&3u].file.pos==pos);
    prefill();assert(st_hires_ready(&st,src.handle,sizeof raw));unsigned n;assert(!myy_wav_read(&src,raw,slots,&n)&&n==256);
    for(unsigned i=0;i<sizeof raw;i++)assert(raw[i]==payload(100003u*6u+i));
    st.slot[src.handle&3u].file.contiguous=false;unsigned slot,count;uint64_t base;
    assert(!st_hires_supported(&st,src.handle)&&!st_hires_plan(&st,src.handle,&slot,&base,&count));
    assert(!st_hires_read(&st,src.handle,raw,1));myy_wav_close(&src);
    puts("PASS seek, missing-window atomicity, stale handle, fragmented-file rejection");
    return 0;
}
