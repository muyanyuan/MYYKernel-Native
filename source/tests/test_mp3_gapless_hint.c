#include "mp3_stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned char buf[65536];
int main(int argc,char **argv){
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);unsigned n=fread(buf,1,sizeof buf,f);fclose(f);assert(n>=4);
    unsigned off=0;if(!memcmp(buf,"ID3",3)){assert(n>=10);off=10u+((unsigned)buf[6]<<21)+((unsigned)buf[7]<<14)+((unsigned)buf[8]<<7)+buf[9];if(buf[3]==4&&(buf[5]&16))off+=10;}
    mp3_header h;assert(off+4u<=n&&!mp3_parse_header(buf+off,&h));assert(h.bytes<=n-off);
    mp3_gapless_hint g;assert(mp3_parse_gapless_hint(buf+off,h.bytes,&g)&&g.valid&&g.delay==576u&&g.padding>0u);
    assert((uint64_t)g.encoded_frames*1152u-g.delay-g.padding==44100u); // 1 second real LAME source
    printf("PASS real LAME metadata: frames=%u delay=%u padding=%u\n",g.encoded_frames,g.delay,g.padding);
    for(unsigned i=0;i<h.bytes;i++){assert(!mp3_parse_gapless_hint(buf+off,i,&g)&&!g.valid);}
    unsigned side=4u+((buf[off+1]&1u)?0u:2u)+(h.channels==1u?17u:32u);
    buf[off+side+4]|=128u;assert(!mp3_parse_gapless_hint(buf+off,h.bytes,&g)&&!g.valid);
    puts("PASS every truncated prefix and unsupported Xing flags rejected");
    return 0;
}
