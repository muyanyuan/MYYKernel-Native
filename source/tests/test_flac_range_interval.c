#include <assert.h>
#include <stdio.h>
#include "../kernel/flac_pcm.c"
int main(void){unsigned n=0;uint64_t rng=0x151212;for(unsigned w=1;w<=33;w++){int64_t b=INT64_C(1)<<(w-1);int64_t edge[]={INT64_MIN,INT64_MAX,-b-1,-b,-b+1,-1,0,1,b-1,b,b+1};for(unsigned i=0;i<sizeof(edge)/sizeof(*edge);i++){assert(fits(edge[i],w)==(edge[i]>=-b&&edge[i]<b));n++;}for(unsigned i=0;i<4096;i++){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;int64_t v=(int64_t)rng;assert(fits(v,w)==(v>=-b&&v<b));n++;}}printf("PASS %u signed interval checks\n",n);return 0;}
