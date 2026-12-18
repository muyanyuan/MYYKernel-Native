#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
static uint8_t encoded[160000],expected_pcm[160000],cache[ST_LINES*ST_LINE_BYTES],raw_pcm[1536];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned read_file(const char *path,uint8_t *p,unsigned cap){FILE *f=fopen(path,"rb");assert(f);unsigned n=(unsigned)fread(p,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static void media(unsigned n){reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','F','L','A','C'};exset(at(600),marker,12,3,n,n,3,false);for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),encoded+i,n-i<512?n-i:512);}
static void test(unsigned n,unsigned raw_n,unsigned mode){
    st_service st={0};myy_wav_source src={0};media(n);assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&src,&st)&&src.flac);
    assert(src.info.frames*src.info.align==raw_n);
    unsigned b=src.info.bits/8u,ch=src.info.channels,align=src.info.align;
#ifndef MYY_FLAC_FAST_SRAM
#define MYY_FLAC_FAST_SRAM 1
#endif
    assert(src.flac_fast==(MYY_FLAC_FAST_SRAM&&src.flac_max_block<=1024u));
    unsigned pos=0,got;wav_result r;
    uint64_t target=src.info.frames>777?777:src.info.frames-1;
    /* Cancel a partially decoded frame by changing the seek request. Old
     * descriptor must be restored; no samples or MD5 were committed. */
    assert(!myy_wav_discard_frame_step(&src,target,raw_pcm)&&src.flac_slice_pending&&src.frames==0);
    uint64_t new_target=0;assert(!myy_wav_seek_index(&src,1,&new_target));
    assert(!src.flac_slice_pending&&src.frames==0);
    while(src.frames<target){
        assert(!myy_wav_discard_frame_step(&src,target,raw_pcm));
        assert(src.flac_slice_steps<100000u);
    }
    assert(!src.flac_slice_pending&&src.flac_slice_steps>1u);
    pos=(unsigned)(src.frames*align);
    do{unsigned seek=777u*align;unsigned remaining=pos<seek?(seek-pos)/align:256u;
        r=myy_wav_read_limit(&src,raw_pcm,slots,&got,remaining<137u?remaining:pos<seek?137u:256u);if(r)break;
        if(pos<seek)assert(pos+got*align<=seek);
        assert(pos+got*align<=raw_n&&!memcmp(raw_pcm,expected_pcm+pos,got*align));
        for(unsigned i=0;i<got;i++)for(unsigned c=0;c<2;c++){
            const uint8_t *p=raw_pcm+i*align+(ch==1?0:c*b);uint32_t v=0;
            for(unsigned j=0;j<b;j++)v|=(uint32_t)p[j]<<(8u*j);
            assert(slots[2*i+c]==(v<<(32-src.info.bits)));
        }pos+=got*align;
    }while(got);
    if(mode==3)assert(r==WAV_FORMAT&&src.flac_md5_status==3&&got==0&&pos<raw_n);
    else assert(!r&&pos==raw_n&&src.flac_md5_status==mode);
    myy_wav_close(&src);assert(!src.live);
}
int main(int argc,char **argv){assert(argc==3);unsigned n=read_file(argv[1],encoded,sizeof encoded),r=read_file(argv[2],expected_pcm,sizeof expected_pcm);assert(n>42);
    test(n,r,2);encoded[26]^=1;test(n,r,3);encoded[26]^=1;memset(encoded+26,0,16);test(n,r,0);
    puts("PASS exFAT resident FLAC source: raw and slot bytes, exact 777-frame preroll boundary, MD5 pass/mismatch/absent, final block not published on mismatch");return 0;}
