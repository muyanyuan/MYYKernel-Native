#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "storage_ro.h"
static uint8_t cache[ST_LINES*ST_LINE_BYTES],prime[ST_PRIME_LINES*ST_LINE_BYTES],ahead[ST_AHEAD_LINES*ST_LINE_BYTES];
static st_service st;
static st_window window;
static bool blocks(void *p,uint64_t l,unsigned n,uint8_t *out){
    for(unsigned i=0;i<n;i++){if(!rd(p,l+i,out+512u*i))return false;}return true;
}
static void clear_main(void){for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;st.volume.cache_ok=false;}
int main(void){
    reset();exboot(0);
    /* Separate physical lines, deliberately not adjacent to the FAT/root. */
    for(unsigned i=0;i<48u;i++){
        memset(at(800u+i),(int)(i+1u),512);
        memset(at(960u+i),(int)(i+80u),512);
    }
    assert(!st_mount(&st,0,capacity,blocks,cache,32));st_prime_attach(&st,prime);
    fs_entry a={.first=202,.size=48u*512u,.valid=48u*512u,.contiguous=true,.name="a.mp3"};
    fs_entry b={.first=362,.size=48u*512u,.valid=48u*512u,.contiguous=true,.name="b.flac"};
    clear_main();unsigned before=st.commands;
    assert(st_prime_entry(&st,0,&a)==ST_PRIME_READ&&st.commands==before+1u);
    assert(st_prime_entry(&st,1,&b)==ST_PRIME_READ&&st.commands==before+2u);
    assert(st_prime_entry(&st,0,&a)==ST_PRIME_SAME&&st.commands==before+2u);
    for(unsigned i=0;i<ST_LINES;i++)assert(!st.line[i].valid);
    uint32_t h,j;unsigned got;
    assert(!st_open(&st,&a,&h)&&!st_open(&st,&b,&j));
    assert(!st_read(&st,h,buf,512,&got)&&got==512&&buf[0]==1&&buf[511]==1&&st.prime_hits==1);
    assert(st.commands==before+2u);
    /* Real 4KiB read window: one fill + repeated frame-like accesses. */
    unsigned hits=st.window_hits,demands=st.window_demands;
    for(unsigned i=0;i<1024u;i++){
        unsigned off=i*4u;assert(st_window_read(&st,h,&window,off,buf,4));
        for(unsigned k=0;k<4;k++)assert(buf[k]==off/512u+1u);
    }
    assert(st.window_hits-hits==1023u&&st.window_demands==demands&&st.commands==before+2u);
    assert(st_window_read(&st,j,&window,0,buf,4)&&buf[0]==80);
    assert(st_window_read(&st,h,&window,0,buf,4)&&buf[0]==1);
    /* Hot input window survives main LRU eviction, but not invalid handles. */
    clear_main();assert(st_window_read(&st,h,&window,500,buf,24));
    for(unsigned k=0;k<24;k++)assert(buf[k]==(k<12?1:2));
    assert(!st_close(&st,h)&&!st_window_read(&st,h,&window,0,buf,4));
    assert(!st_open(&st,&b,&h)&&st_window_read(&st,h,&window,0,buf,4)&&buf[0]==80);
    assert(!st_window_read(&st,h,&window,b.size-2u,buf,4));
    assert(!st_close(&st,h)&&!st_close(&st,j));
    printf("PASS two retained prefixes: 2 idle backend commands, no active LRU eviction; 1024 logical reads = 1 fill + 1023 window hits, 0 new commands\n");
    /* Noncontiguous file: never assume physical adjacency at a cluster boundary. */
    reset();ex_case(0);assert(!st_mount(&st,0,capacity,blocks,cache,32));
    assert(!st.prime_cache&&!st.prime[0].valid&&!st.prime[1].valid);
    fs_entry frag={.first=5,.size=900,.valid=700,.name="frag.flac"};
    assert(!st_open(&st,&frag,&h));
    st_ahead_attach(&st,ahead);clear_main();uint64_t base;unsigned n;
    unsigned calls=st.commands;
    assert(st_ahead_plan_file(&st,h,&base,&n)&&base==((st.volume.heap+3u*st.volume.spc)/32u)*32u);
    assert(st.commands==calls&&st.slot[h&3u].file.pos==0);
    assert(!st_seek(&st,h,513));assert(!st_ahead_plan_file(&st,h,&base,&n));
    assert(st.commands==calls&&st.slot[h&3u].file.index==0);
    assert(!st_seek(&st,h,700));assert(!st_ahead_plan_file(&st,h,&base,&n));
    assert(!st_seek(&st,h,0));
    puts("PASS runtime ahead planner: no speculative FAT walk, no cursor movement, no valid-data tail fetch");
    assert(st_window_read(&st,h,&window,500,buf,40));
    for(unsigned i=0;i<40;i++)assert(buf[i]==(i<12?0x12:0x34));
    assert(st_window_read(&st,h,&window,690,buf,20));
    for(unsigned i=0;i<20;i++)assert(buf[i]==(i<10?0x34:0));
    assert(st_window_read(&st,h,&window,0,buf,1)&&buf[0]==0x12);
    /* Malformed chain is still rejected instead of pretending adjacent sectors. */
    assert(!st_close(&st,h));w32(at(24)+20,5);clear_main();assert(!st_open(&st,&frag,&h));
    assert(!st_window_read(&st,h,&window,500,buf,40));assert(!st_close(&st,h));
    st_prime_attach(&st,prime);fail_lba=800;assert(st_prime_entry(&st,0,&a)==ST_PRIME_FAIL);
    assert(!st.online&&st.fault&&!st.prime_cache&&!st.ahead_cache&&!st_window_read(&st,h,&window,0,buf,4));
    puts("PASS fragmented chain, exact valid-data zero tail, range and generation checks, offline invalidation, fail-closed prefetch");
    return 0;
}
