#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
static uint8_t encoded[160000],expected[600000],cache[ST_LINES*ST_LINE_BYTES],raw[1536];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned read_file(const char *path,uint8_t *p,unsigned cap){FILE *f=fopen(path,"rb");assert(f);unsigned n=(unsigned)fread(p,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static void media(unsigned n){reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','M','P','3'};exset(at(600),marker,11,3,n,n,3,false);for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),encoded+i,n-i<512?n-i:512);}
int main(int argc,char **argv){assert(argc==3);unsigned bytes=read_file(argv[1],encoded,sizeof encoded),n=read_file(argv[2],expected,sizeof expected);
    media(bytes);st_service st={0};myy_wav_source s={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));
    for(unsigned test=0;test<5;test++){
        assert(!myy_wav_open(&s,&st)&&s.mp3&&s.info.frames*s.info.align==n);
        uint64_t target=test==0?0:test==1?777:test==2?1153:test==3?s.info.frames/2:s.info.frames-1;
        unsigned got;assert(myy_wav_seek_pcm(&s,target)==WAV_RANGE);
        if(target>500){assert(!myy_wav_read_limit(&s,raw,slots,&got,137)&&got==137&&!memcmp(raw,expected,137*s.info.align));}
        unsigned steps=0;
        while(s.frames<target){uint64_t before=s.frames;
            assert(!myy_wav_discard_frame(&s,target,raw)&&s.frames>before&&s.frames<=target);steps++;}
        assert(steps<=(target+1151u)/1152u);
        assert(s.frames==target);
        do{uint64_t before=s.frames;assert(!myy_wav_read(&s,raw,slots,&got));assert(!memcmp(raw,expected+before*s.info.align,got*s.info.align));}while(got);
        assert(s.frames==s.info.frames);myy_wav_close(&s);
    }
    puts("PASS actual minimp3 exFAT seek: 0, intra-frame, cross-frame, midpoint and last frame; every suffix byte matches sequential decode");
}
