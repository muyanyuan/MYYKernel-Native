#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "flac_pcm.h"
static flac_decoder d;
static int32_t samples[2][FLAC_BLOCK_MAX];
static unsigned char compressed[4*1024*1024];
static size_t length;
static bool read_at(void *p,uint64_t off,uint8_t *buf,unsigned n){(void)p;if(off>length||n>length-off)return false;memcpy(buf,compressed+off,n);return true;}
int main(int argc,char **argv){if(argc!=2)return 2;FILE *f=fopen(argv[1],"rb");if(!f)return 2;length=fread(compressed,1,sizeof compressed,f);fclose(f);struct timespec a,b;clock_gettime(CLOCK_MONOTONIC,&a);uint64_t sum=0;for(unsigned rep=0;rep<20;rep++){wav_info w; if(flac_open(&d,read_at,0,length,samples,&w))return 1;unsigned n;uint64_t frames=0;do{if(flac_frame(&d,&n))return 1;frames+=n;for(unsigned i=0;i<n;i++)sum+=(uint32_t)d.sample[0][i]+(uint32_t)d.sample[1][i];}while(n);if(frames!=w.frames)return 1;}clock_gettime(CLOCK_MONOTONIC,&b);printf("20 decodes %.6f s checksum=%llu\n",(b.tv_sec-a.tv_sec)+(b.tv_nsec-a.tv_nsec)*1e-9,(unsigned long long)sum);}
