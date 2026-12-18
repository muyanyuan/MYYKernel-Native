/* Test the actual source, filesystem and slot path, not a standalone decoder.
 * Host simulates successful boot/DMA qualification; no physical timing claim. */
#define N 1024
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
static uint8_t encoded[200000],reference[200000],cache[ST_LINES*ST_LINE_BYTES];
#ifdef MYY_TEST_UNALIGNED
_Alignas(4) static uint8_t raw_backing[2052];
#define raw (raw_backing+1)
#else
static uint8_t raw[2048];
#endif
#define RAW_CAP 2048u
static uint32_t slots[512];
static st_service st;
static myy_wav_source src;
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned read_file(const char *path,uint8_t *p,unsigned cap){FILE *f=fopen(path,"rb");assert(f);unsigned n=(unsigned)fread(p,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static void mount_file(unsigned n){
    reset();exboot(0);w32(at(24)+8,0xffffffff);
    const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','F','L','A','C'};
    exset(at(600),marker,12,3,n,n,3,false);
    for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),encoded+i,n-i<512?n-i:512);
    st=(st_service){0};src=(myy_wav_source){0};assert(!st_mount(&st,0,capacity,blocks,cache,32));
}
static void check_pcm(unsigned at_sample,unsigned count){
    unsigned align=src.info.align;
    assert(!memcmp(raw,reference+(size_t)at_sample*align,count*align));
    for(unsigned i=0;i<count;i++)for(unsigned c=0;c<2;c++){
        const uint8_t *p=reference+(at_sample+i)*align+(src.info.channels==1?0:c*4u);
        uint32_t v=0;for(unsigned j=0;j<4;j++)v|=(uint32_t)p[j]<<(8*j);
        assert(slots[2*i+c]==v);
    }
}
static void read_all(unsigned mode){
    /* Independent STREAMINFO geometry oracle for the .29 wide hires admission. */
    unsigned min=(unsigned)encoded[8]*256u+encoded[9],max=(unsigned)encoded[10]*256u+encoded[11];
    unsigned bound=(unsigned)encoded[15]*65536u+(unsigned)encoded[16]*256u+encoded[17];
    bool hires=src.info.rate==384000u&&min==max&&max>=256u&&max<=1024u&&bound>0u&&bound<=MYY_HIRES_FLAC_FRAME_MAX;
    assert(src.info.bits==32u&&!src.flac_fast&&myy_wav_hires_flac_supported(&src)==hires);
    unsigned pos=(unsigned)src.frames;unsigned got=0;wav_result err;
    do {
        assert(!myy_wav_early_prime_ready(&src)&&!myy_wav_early_prime_step(&src));
        assert(!myy_wav_legacy_prime_ready(&src)&&!myy_wav_legacy_prime(&src)&&!myy_wav_legacy_prime_step(&src));
        memset(raw,0xa5,RAW_CAP);memset(slots,0x5a,sizeof slots);
        unsigned limit=pos%3u==0?137u:256u;
        err=myy_wav_read_limit(&src,raw,slots,&got,limit);
        if(err)break;
        check_pcm(pos,got);for(unsigned i=got*src.info.align;i<RAW_CAP;i++)assert(raw[i]==0xa5);
        pos+=got;
    }while(got);
    if(mode==3u)assert(err==WAV_FORMAT&&!got&&src.flac_md5_status==3u&&pos<src.info.frames);
    else assert(!err&&pos==src.info.frames&&src.flac_md5_status==mode);
    myy_wav_close(&src);assert(!src.live);
}
static void seek_to(unsigned permille){
    uint64_t target=myy_wav_target(&src,permille);assert(!myy_wav_seek_index(&src,permille,&target));
    unsigned steps=0;while(src.frames<target){wav_result err=myy_wav_discard_frame_step(&src,target,raw);if(err)fprintf(stderr,"SEEK err=%u target=%llu at=%llu stage=%u offset=%llu frame=%u/%u pending=%u\n",err,(unsigned long long)target,(unsigned long long)src.frames,src.flac_error_stage,(unsigned long long)src.flac_error_at,src.frame_pos,src.frame_count,src.flac_slice_pending);assert(!err);assert(++steps<200000u);}
    assert(src.frames==target&&!src.flac_slice_pending);
}
int main(int argc,char **argv){
#ifdef MYY_TEST_UNALIGNED
    assert(((uintptr_t)raw&3u)==1u);raw_backing[0]=0x71;raw_backing[2049]=0x72;
#endif
    assert(argc==3);unsigned n=read_file(argv[1],encoded,sizeof encoded),r=read_file(argv[2],reference,sizeof reference);
    assert(n>42);mount_file(n);
    uint32_t q[128];assert(myy_wav_flac32_qualify());assert(myy_wav_flac32_source_qualify(q,128u));
    myy_wav_flac32_source_authorize(false);assert(myy_wav_open(&src,&st)==WAV_UNSUPPORTED&&!src.live);
    myy_wav_flac32_source_authorize(true);assert(!myy_wav_open(&src,&st)&&src.flac&&src.info.frames*src.info.align==r);
    read_all(2);
    mount_file(n);assert(!myy_wav_open(&src,&st));
    /* Partial-frame transaction cancellation. */
    assert(!myy_wav_discard_frame_step(&src,1,raw)&&src.flac_slice_pending&&!src.frames);
    uint64_t target=0;assert(!myy_wav_seek_index(&src,0,&target)&&!src.flac_slice_pending&&!src.frames);
    seek_to(610);unsigned mode=src.flac_md5_status==4u?4u:2u;read_all(mode);
    mount_file(n);encoded[26]^=1;mount_file(n);assert(!myy_wav_open(&src,&st));read_all(3);encoded[26]^=1;
    mount_file(n);assert(!myy_wav_open(&src,&st));unsigned got=0;assert(!myy_wav_read_limit(&src,raw,slots,&got,1)&&got==1);seek_to(850);read_all(src.flac_md5_status==4u?4u:2u);
#ifdef MYY_TEST_UNALIGNED
    assert(raw_backing[0]==0x71&&raw_backing[2049]==0x72);
#endif
    puts("PASS wide source: exFAT open, exact raw and stereo slot words, guard bytes, MD5 pass/mismatch, sliced Seek/cancel, gate denial, no shared-side speculation");return 0;
}
