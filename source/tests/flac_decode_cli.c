/* Host-only independent encoder/decoder comparison harness. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "flac_pcm.h"
static flac_decoder d;
static int32_t samples[2][FLAC_BLOCK_MAX];
static bool read_at(void *p,uint64_t off,uint8_t *buf,unsigned n){FILE *f=p;return !fseek(f,(long)off,SEEK_SET)&&fread(buf,1,n,f)==n;}
int main(int argc,char **argv){
    if(argc!=3)return 2;
    FILE *f=fopen(argv[1],"rb"),*o=fopen(argv[2],"wb");if(!f||!o)return 2;
    if(fseek(f,0,SEEK_END))return 2;
    long size=ftell(f);if(size<0)return 2;
    wav_info w;wav_result e=flac_open(&d,read_at,f,(uint64_t)size,samples,&w);unsigned n=0;uint64_t total=0;
    flac_slice z={0};unsigned step=0;bool sliced=getenv("MYY_TEST_SLICED")!=NULL;
    while(!e){
        if(sliced){bool done=false;uint64_t before=d.decoded;do{e=flac_frame_step(&d,&z,(step++%257u)+1u,&n,&done);if(!e&&!done&&(n||d.decoded!=before))return 3;}while(!e&&!done);}
        else e=flac_frame(&d,&n);
        if(e||!n)break;
        for(unsigned i=0;i<n;i++)for(unsigned c=0;c<w.channels;c++){
            uint32_t v=(uint32_t)d.sample[c][i];for(unsigned j=0;j<w.bits/8;j++)if(fputc((int)((v>>(8*j))&255u),o)==EOF)return 2;
        }total+=n;
    }
    if(e)fprintf(stderr,"FLAC error %u at %llu frames=%llu\n",(unsigned)e,(unsigned long long)d.pos,(unsigned long long)total);
    else if(total!=w.frames)e=WAV_FORMAT;
    fclose(f);fclose(o);return e?1:0;
}
