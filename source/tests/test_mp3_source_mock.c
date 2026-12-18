#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
#include "mp3_decoder.h"
static uint8_t encoded[160000],cache[ST_LINES*ST_LINE_BYTES],raw[1536];
static uint32_t slots[512];static float samples[2304];static unsigned decoded,fail_at;
void mp3_decoder_reset(void){decoded=0;}
wav_result mp3_decoder_frame(const uint8_t *p,const mp3_header *h,const float **out){
    assert(p[0]==255);if(++decoded==fail_at)return WAV_FORMAT;
    for(unsigned i=0;i<h->samples*h->channels;i++)samples[i]=(i&1u)?-0.5f:0.5f;
    *out=samples;return WAV_OK;
}
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static void media(unsigned n){reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','M','P','3'};exset(at(600),marker,11,3,n,n,3,false);for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),encoded+i,n-i<512?n-i:512);}
int main(int argc,char **argv){assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);unsigned n=(unsigned)fread(encoded,1,sizeof encoded,f);assert(feof(f));fclose(f);
    for(unsigned mode=0;mode<2;mode++){
        media(n);st_service st={0};myy_wav_source s={0};fail_at=mode?2:0;
        assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st)&&s.mp3&&!s.flac);
        unsigned got=0;uint64_t total=0;wav_result e;
        do{e=myy_wav_read(&s,raw,slots,&got);if(e)break;total+=got;for(unsigned j=0;j<got;j++){assert(slots[j*2]==0x40000000u&&slots[j*2+1]==0xc0000000u);}}while(got);
        if(mode)assert(e==WAV_FORMAT&&got==0&&total<s.info.frames);else assert(!e&&total==s.info.frames&&s.mp3_blocks*1152u==total);
        myy_wav_close(&s);assert(!s.live);
    }
    puts("PASS exFAT real compressed bytes + MOCK decoder PCM handoff, EOF and injected failure (NOT real MP3 decoding)");return 0;
}
