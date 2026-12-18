/* Actual dependency test, not a mock. Build only after prepare_minimp3.py. */
#include "mp3_decoder.h"
#include <stdio.h>
#include <stdlib.h>
static bool rd(void *p,uint64_t off,uint8_t *buf,unsigned n){FILE *f=p;return off<=MYY_MP3_MAX_SCAN_BYTES&&!fseek(f,(long)off,SEEK_SET)&&fread(buf,1,n,f)==n;}
int main(int argc,char **argv){
    if(argc!=3)return 2;FILE *f=fopen(argv[1],"rb"),*out=fopen(argv[2],"wb");if(!f||!out)return 2;
    if(fseek(f,0,SEEK_END))return 2;
    long size=ftell(f);if(size<0)return 2;
    mp3_stream s,old;wav_info w,old_info;static uint8_t window[MYY_MP3_SCAN_WINDOW];mp3_scan_stats stats;
    if(mp3_scan(rd,f,(uint64_t)size,&old,&old_info)||mp3_scan_buffered(rd,f,(uint64_t)size,&s,&w,window,sizeof window,&stats))return 3;
    if(s.start!=old.start||s.end!=old.end||s.pos!=old.pos||s.count!=old.count||w.frames!=old_info.frames||w.rate!=old_info.rate||w.channels!=old_info.channels||stats.headers!=s.count)return 3;
    fprintf(stderr,"PASS buffered actual MP3 preflight headers=%u reads=%u\n",stats.headers,stats.reads);
    mp3_decoder_reset();uint8_t buf[MYY_MP3_MAX_FRAME_BYTES],raw[1536];uint32_t slots[512];unsigned frames=0;
    while(s.pos<s.end){mp3_header h;const float *pcm;if(mp3_read_frame(&s,rd,f,buf,&h)||mp3_decoder_frame(buf,&h,&pcm))return 4;
        for(unsigned i=0;i<h.samples;){unsigned n=h.samples-i;if(n>256)n=256;if(!mp3_pack24(pcm+i*h.channels,n,h.channels,raw,slots)||fwrite(raw,w.align,n,out)!=n)return 5;i+=n;frames+=n;}
    }
    fclose(f);if(fclose(out))return 5;
    fprintf(stderr,"rate=%u ch=%u frames=%u\n",(unsigned)w.rate,w.channels,frames);return frames==w.frames?0:6;
}
