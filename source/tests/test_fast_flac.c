#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
static uint8_t encoded[160000],expected[1000000],cache[ST_LINES*ST_LINE_BYTES],raw[1536];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned read_file(const char *path,uint8_t *p,unsigned cap){FILE *f=fopen(path,"rb");assert(f);unsigned n=(unsigned)fread(p,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static void media(unsigned n){reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','F','L','A','C'};exset(at(600),marker,12,3,n,n,3,false);for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),encoded+i,n-i<512?n-i:512);}
int main(int argc,char **argv){assert(argc==3);unsigned bytes=read_file(argv[1],encoded,sizeof encoded),n=read_file(argv[2],expected,sizeof expected);media(bytes);
    st_service st={0};myy_wav_source s={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st)&&s.flac);
    unsigned first;assert(!myy_wav_read(&s,raw,slots,&first)&&first);
    for(unsigned i=0;i<3;i++){
        unsigned pos=i==0?800:i==1?400:950;uint64_t target=s.info.frames*pos/1000;
        assert(!myy_wav_seek_index(&s,pos,&target)&&s.frames>0&&s.frames<=target&&s.flac_md5_status==4);
        unsigned steps=0,got;while(s.frames<target){assert(!myy_wav_discard_frame(&s,target,raw));steps++;}assert(steps<64);
        uint64_t before=s.frames;do{assert(!myy_wav_read(&s,raw,slots,&got));assert(before*s.info.align+got*s.info.align<=n);assert(!memcmp(raw,expected+before*s.info.align,got*s.info.align));before=s.frames;}while(got);
        assert(before*s.info.align==n&&s.flac_md5_status==4);printf("PASS FLAC indexed target=%u preroll_steps=%u exact suffix, MD5 skipped only after jump\n",(unsigned)target,steps);
    }
    myy_wav_close(&s);return 0;
}
