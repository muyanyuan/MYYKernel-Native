/* Large demand windows must match the original sector-by-sector reader,
 * preserve the logical cursor, and fail closed on a missing physical read. */
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "storage_ro.h"
static uint8_t cache[ST_LINES*ST_LINE_BYTES],out[16384],ref[16384];
static bool backend(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+i*512u))return false;return true;}
static st_service svc;
static st_window win;
int main(void){
    reset();exboot(0);w32(at(24)+8,0xffffffff);
    const uint16_t filename[]={'S','C','A','N','.','M','P','3'};
    exset(at(600),filename,8,3,70000,65000,3,false);
    for(unsigned i=0;i<137;i++)for(unsigned j=0;j<512;j++)at(601+i)[j]=(uint8_t)(i*17u+j*7u);
    assert(!st_mount(&svc,0,capacity,backend,cache,32));
    fs_dir dir;fs_entry ent;assert(!fs_root(&svc.volume,&dir)&&!fs_next(&dir,&ent)&&ent.contiguous);
    uint32_t h1,h2;assert(!st_open(&svc,&ent,&h1)&&!st_open(&svc,&ent,&h2));
    unsigned cases=0;unsigned sizes[]={4097,8192,16384};
    for(unsigned off=0;off<48000;off+=3079)for(unsigned i=0;i<3;i++){
        unsigned n=sizes[i],got;assert(off+n<=65000);
        assert(st_window_read(&svc,h1,&win,off,out,n));
        assert(!st_seek(&svc,h2,off)&&!st_read(&svc,h2,ref,n,&got)&&got==n);
        assert(!memcmp(out,ref,n)&&svc.slot[h1&3u].file.pos==off+n);
        assert(svc.slot[h1&3u].file.index==svc.slot[h2&3u].file.index);
        cases++;
    }
    assert(st_window_read(&svc,h1,&win,62000,out,8000));
    assert(!st_seek(&svc,h2,62000));unsigned got;assert(!st_read(&svc,h2,ref,8000,&got)&&got==8000&&!memcmp(out,ref,8000));
    for(unsigned i=3000;i<8000;i++)assert(!out[i]);
    for(unsigned i=0;i<ST_LINES;i++)svc.line[i].valid=false;
    svc.volume.cache_ok=false;fail_lba=608;
    assert(!st_window_read(&svc,h1,&win,0,out,16384)&&!svc.online&&svc.fault&&!win.count);
    puts("PASS zero-tail fallback and backend failure invalidates storage");
    printf("PASS %u large contiguous windows exact bytes and cursor against sector reader\n",cases);
    return 0;
}
