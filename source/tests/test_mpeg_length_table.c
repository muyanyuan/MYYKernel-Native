#include <assert.h>
#include <stdio.h>
#include "../kernel/mp3_stream.c"
int main(void){
    const unsigned kbps[]={0,32,40,48,56,64,80,96,112,128,160,192,224,256,320};
    const unsigned rates[]={44100,48000,32000};unsigned pass=0,reject=0;
    for(unsigned b=0;b<16;b++)for(unsigned r=0;r<4;r++)for(unsigned pad=0;pad<2;pad++)for(unsigned m=0;m<4;m++)for(unsigned em=0;em<4;em++){
        uint8_t h[]={255,251,(uint8_t)((b<<4)|(r<<2)|(pad<<1)),(uint8_t)((m<<6)|em)};mp3_header o;
        wav_result e=mp3_parse_header(h,&o);
        if(!b||b==15||r==3||em==2){assert(e==WAV_UNSUPPORTED);reject++;continue;}
        unsigned expected=144000u*kbps[b]/rates[r]+pad;
        if(expected>MYY_MP3_MAX_FRAME_BYTES){assert(e==WAV_FORMAT);reject++;continue;}
        assert(e==WAV_OK&&o.bytes==expected&&o.rate==rates[r]&&o.channels==(m==3?1u:2u)&&o.samples==1152u);pass++;
    }
    printf("PASS %u exact MPEG frame lengths, %u invalid headers\n",pass,reject);return 0;
}
