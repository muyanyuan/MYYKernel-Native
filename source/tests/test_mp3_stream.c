#include "mp3_stream.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <math.h>
static unsigned size;static uint8_t file[200000],buf[MYY_MP3_MAX_FRAME_BYTES];
static bool read_mem(void *ctx,uint64_t off,uint8_t *p,unsigned n){(void)ctx;if(off>size||n>size-off)return false;memcpy(p,file+off,n);return true;}
int main(int argc,char **argv){
    assert(argc>1);
    for(int a=1;a<argc;a++){
        FILE *f=fopen(argv[a],"rb");assert(f);size=(unsigned)fread(file,1,sizeof file,f);assert(feof(f));fclose(f);
        mp3_stream s;wav_info w;assert(mp3_scan(read_mem,0,size,&s,&w)==WAV_OK);
        unsigned n=0;mp3_header h;while(s.pos<s.end){assert(mp3_read_frame(&s,read_mem,0,buf,&h)==WAV_OK);assert(h.rate==w.rate&&h.channels==w.channels);n++;}
        assert(n==s.count&&w.frames==(uint64_t)n*1152u);
        printf("PASS real MP3 header scan %s: rate=%u ch=%u mpeg_frames=%u pcm_frames=%llu\n",argv[a],(unsigned)w.rate,w.channels,n,(unsigned long long)w.frames);
        assert(mp3_scan(read_mem,0,size-1,&s,&w)!=WAV_OK);
        uint8_t save=file[6];file[6]=255;assert(mp3_scan(read_mem,0,size,&s,&w)!=WAV_OK);file[6]=save;
        assert(mp3_scan(read_mem,0,size,&s,&w)==WAV_OK);file[s.start]=0;assert(mp3_scan(read_mem,0,size,&s,&w)!=WAV_OK);
    }
    const float sample[]={-1,1,0.5f,-0.5f,2,-2};uint8_t raw[18];uint32_t slots[6];
    assert(mp3_pack24(sample,3,2,raw,slots));assert(slots[0]==0x80000000u&&slots[1]==0x7fffff00u&&slots[2]==0x40000000u&&slots[3]==0xc0000000u&&slots[4]==0x7fffff00u&&slots[5]==0x80000000u);
    assert(mp3_pack24(sample+2,1,1,raw,slots)&&slots[0]==slots[1]);
    float bad=NAN;assert(!mp3_pack24(&bad,1,1,raw,slots));bad=INFINITY;assert(!mp3_pack24(&bad,1,1,raw,slots));
    const uint8_t mpeg2[]={0xff,0xf3,0x80,0};mp3_header h;assert(mp3_parse_header(mpeg2,&h)==WAV_UNSUPPORTED);
    puts("PASS pack24 clipping/mono/nonfinite and unsupported MPEG2");return 0;
}
