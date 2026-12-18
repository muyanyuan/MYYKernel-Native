#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "storage_ro.h"
static uint8_t cache[ST_LINES*ST_LINE_BYTES];
static bool blocks(void *p,uint64_t l,unsigned n,uint8_t *out){for(unsigned i=0;i<n;i++)if(!rd(p,l+i,out+512u*i))return false;return true;}
int main(void){
    reset();ex_case(0);st_service st={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));
    fs_dir dir;fs_entry file;assert(!fs_root(&st.volume,&dir));assert(!fs_next(&dir,&file)&&file.dir);assert(!fs_next(&dir,&file)&&!file.dir&&!file.contiguous);
    uint32_t h;unsigned got;assert(!st_open(&st,&file,&h));assert(!st_read(&st,h,buf,700,&got)&&got==700);assert(!st_close(&st,h));assert(!st_open(&st,&file,&h));
    unsigned before=reads,commands=st.commands,slot=h&3u;fs_file saved=st.slot[slot].file;fs_volume vol=st.volume;
    assert(st_read_cached_at(&st,h,500,buf,200));for(unsigned i=0;i<200;i++)assert(buf[i]==(i<12?0x12:0x34));
    assert(reads==before&&st.commands==commands&&!memcmp(&saved,&st.slot[slot].file,sizeof saved)&&!memcmp(&vol,&st.volume,sizeof vol));
    assert(!st_read_cached_at(&st,h,699,buf,2));assert(!st_read_cached_at(&st,h,0,buf,4097));
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    st.volume.cache_ok=false;
    assert(!st_read_cached_at(&st,h,500,buf,200)&&st.online&&!st.fault&&reads==before&&st.commands==commands);
    assert(!st_close(&st,h));assert(!st_read_cached_at(&st,h,0,buf,1));
    /* Simulate a fragmented chain with a loop. No backend call is allowed
     * even when the candidate cursor is resumed through a fresh handle. */
    reset();exboot(0);
    w32(at(24)+12,5);w32(at(24)+20,3);
    fs_entry bad={.first=3,.valid=4096,.size=4096};
    static uint8_t ahead[ST_AHEAD_LINES*ST_LINE_BYTES];
    assert(!st_mount(&st,0,capacity,blocks,cache,32));
    st_ahead_attach(&st,ahead);
    assert(blocks(NULL,576,32,ahead+ST_LINE_BYTES));
    st.ahead[1]=(st_line){576,32,true};
    before=reads;
    for(unsigned i=0;i<4;i++){
        assert(!st_open(&st,&bad,&h));
        assert(st_successor_cached(&st,h,512u*i,buf,4)==(i<3));
        assert(!st_close(&st,h));
    }
    assert(reads==before&&st.online&&!st.fault&&st.fat_valid);
    assert(!st_mount(&st,0,capacity,blocks,cache,32));
    assert(!st.fat_valid&&!st.missing&&!st.candidate.v);
    puts("PASS speculative FAT cycle rejection and remount invalidation");
    puts("PASS cache-only chained exFAT read: exact bytes, no backend calls, unchanged cursor/cache, miss/invalid/closed handle harmless");return 0;
}
