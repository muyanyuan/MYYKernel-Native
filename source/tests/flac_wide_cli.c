#include <stdio.h>
#include <stdlib.h>
#include "flac_pcm.h"
#include "flac_md5.h"
static flac_decoder d;
static int32_t samples[2][FLAC_BLOCK_MAX];
static int64_t wide[FLAC_BLOCK_MAX];
static bool rd(void *p,uint64_t off,uint8_t *buf,unsigned n){FILE *f=p;return !fseek(f,(long)off,SEEK_SET)&&fread(buf,1,n,f)==n;}
static bool fail_read(void *p,uint64_t off,uint8_t *buf,unsigned n){(void)p;(void)off;(void)buf;(void)n;return false;}
int main(int argc,char **argv){
    if(!flac_wide_selftest(&d))return 5;
    if(argc==1)return 0;
    if(argc!=3&&argc!=4)return 2;
    FILE *f=fopen(argv[1],"rb"),*o=fopen(argv[2],"wb");if(!f||!o||fseek(f,0,SEEK_END))return 2;
    long size=ftell(f);if(size<0)return 2;
    wav_info w;unsigned n=0;uint64_t total=0,skip=0;
    /* Verify regular PLAYER API keeps unsupported input disabled. */
    if(flac_open(&d,rd,f,(uint64_t)size,samples,&w)!=WAV_UNSUPPORTED)return 4;
    wav_result e=flac_open_wide(&d,rd,f,(uint64_t)size,samples[0],samples[1],wide,FLAC_BLOCK_MAX,&w);
    if(e||w.bits!=32)return 1;
    flac_slice z={0};bool done=false;
    bool sliced=getenv("MYY_TEST_WIDE_SLICED")!=NULL;unsigned step=0;
    if(sliced){
        /* The first frame owns scratch only; abandon an incomplete transaction,
         * restore the descriptor and start fresh. Also inject an input failure. */
        flac_decoder saved=d;
        for(unsigned j=0;j<7u;j++){
            if(flac_frame_step(&d,&z,1u,&n,&done)||done||n||d.decoded||d.frame_count)return 4;
        }
        d=saved;z=(flac_slice){0};d.read=fail_read;
        if(flac_frame_step(&d,&z,1u,&n,&done)!=WAV_IO||!done||n||d.decoded||d.frame_count)return 4;
        d=saved;z=(flac_slice){0};
    }
    flac_md5 m;flac_md5_init(&m);
    if(argc==4){skip=strtoull(argv[3],0,10);e=flac_seek_point(&d,skip,&n);if(e||!n||d.decoded-n>skip)return 4;total=d.decoded-n;}
    for(;;){
        if(!n){
            if(sliced){uint64_t before=d.decoded;unsigned fc=d.frame_count;done=false;do{e=flac_frame_step(&d,&z,(step++%257u)+1u,&n,&done);if(!done&&(n||d.decoded!=before||d.frame_count!=fc))return 4;}while(!e&&!done);if(e&&(n||d.decoded!=before))return 4;}
            else e=flac_frame(&d,&n);
        }
        if(e||!n)break;
        for(unsigned i=0;i<n;i++)for(unsigned c=0;c<w.channels;c++){
            uint32_t v=(uint32_t)d.sample[c][i];uint8_t b[4];for(unsigned j=0;j<4;j++)b[j]=(uint8_t)(v>>(8*j));
            if(total+i>=skip){if(fwrite(b,1,4,o)!=4)return 2;flac_md5_update(&m,b,4);}
        }
        total+=n;n=0;
    }
    uint8_t md5[16];flac_md5_final(&m,md5);
    if(!skip&&d.md5_present)for(unsigned i=0;i<16;i++)if(md5[i]!=d.md5[i])e=WAV_FORMAT;
    if(total!=w.frames)e=WAV_FORMAT;
    fclose(f);fclose(o);return e?1:0;
}
