#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "storage_ro.h"
#include "pcm_engine.h"
static uint8_t cache[ST_LINES*ST_LINE_BYTES];
static st_service st;
static bool blocks(void *p,uint64_t l,unsigned n,uint8_t *out){
    for(unsigned i=0;i<n;i++){if(!rd(p,l+i,out+512u*i))return false;}
    return true;
}
static void invalidate_lines(void){
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    st.volume.cache_ok=false;
}
int main(void){
    reset();exboot(0);assert(!st_mount(&st,0,capacity,blocks,cache,1));
    invalidate_lines();unsigned before=st.commands;
    for(unsigned i=0;i<4;i++){assert(st.volume.dev.read(&st,800+i,buf));}
    assert(st.volume.dev.read(&st,800,buf));
    assert(st.volume.dev.read(&st,804,buf));
    assert(st.volume.dev.read(&st,800,buf));
    assert(st.commands-before==5); /* FIFO would need six. */
    assert(st.volume.dev.read(&st,801,buf)&&st.commands-before==6);
    puts("PASS LRU cache: 5 backend commands vs 6 FIFO on hot-sector fixture; oldest cold line evicted");
    reset();exboot(0);
    for(unsigned i=0;i<96;i++){
        uint32_t c=128u*(i+1u);
        w32(at(24u+c/128u)+(c%128u)*4u,i==95?0xffffffffu:c+128u);
        memset(at(600u+c-2u),(int)i,512);
    }
    assert(!st_mount(&st,0,capacity,blocks,cache,1));
    fs_entry file={.first=128,.size=96u*512u,.valid=96u*512u,.name="fragmented.wav"};
    uint32_t h;unsigned got;
    assert(!st_open(&st,&file,&h));
    for(unsigned i=0;i<96;i++){
        assert(!st_read(&st,h,buf,512,&got)&&got==512&&buf[0]==i&&buf[511]==i);
    }
    unsigned slot=h&3u;assert(st.slot[slot].seek_used);
    invalidate_lines();before=st.commands;
    assert(!st_seek(&st,h,65u*512u+7u));
    assert(!st_read(&st,h,buf,10,&got)&&got==10&&buf[0]==65&&buf[9]==65);
    unsigned fast=st.commands-before;assert(st.seek_reuses==1&&fast==2);
    assert(!st_close(&st,h));assert(!st_open(&st,&file,&h));assert(!st.slot[h&3u].seek_used);
    invalidate_lines();before=st.commands;
    assert(!st_seek(&st,h,65u*512u+7u));
    assert(!st_read(&st,h,buf,10,&got)&&got==10&&buf[0]==65);
    unsigned cold=st.commands-before;assert(cold==66);
    printf("PASS fragmented exFAT backward seek: %u vs %u backend commands; exact bytes, handle reopen clears points\n",fast,cold);
    /* A malformed chain still fails closed and cannot acquire a checkpoint. */
    assert(!st_close(&st,h));reset();exboot(0);w32(at(25),128u);
    assert(!st_mount(&st,0,capacity,blocks,cache,1));assert(!st_open(&st,&file,&h));
    assert(!st_seek(&st,h,64u*512u));assert(st_read(&st,h,buf,1,&got)==FS_CHAIN&&!got&&!st.slot[h&3u].seek_used);
    assert(!st_close(&st,h));
    /* Verify wrap-safe admission and all boundaries. */
    assert(!myy_pcm_refill_yield(1,28,0,0));
    assert(myy_pcm_refill_yield(4,28,0,0));
    assert(!myy_pcm_refill_yield(4,16,0,0));
    assert(myy_pcm_refill_yield(8,16,0,0));
    assert(myy_pcm_refill_yield(1,16,0,640000));
    assert(!myy_pcm_refill_yield(1,16,0,639999));
    assert(myy_pcm_refill_yield(4,12,UINT32_MAX-15u,0));
    puts("PASS refill budget: low reserve up to 8, near-full 4, 2ms soft cap, counter wrap");
    return 0;
}
