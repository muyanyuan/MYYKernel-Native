#include <assert.h>
#include <stdio.h>
#include "i2s_soak.h"
int main(void){
    unsigned checks=0;
    for(unsigned eof=1490;eof<=1510;eof++)
        for(unsigned hz=382000;hz<=386000;hz+=100)
            for(unsigned j=0;j<5;j++){
                uint32_t ticks[]={15999999,16000000,16000001,16016000,16016001};
                unsigned d=hz>384000?hz-384000:384000-hz;
                bool want=eof>=1498&&eof<=1502&&d<=768&&j>=1&&j<=3;
                assert(myy_soak_valid(384000,hz,eof,ticks[j],true,0,0,false,0)==want);checks++;
            }
    for(unsigned raw=0;raw<128;raw++){
        assert(myy_soak_valid(384000,384000,1500,16000000,true,0,0,false,raw)==!(raw&0x74));checks++;
    }
    assert(!myy_soak_valid(384000,384000,1500,16000000,false,0,0,false,0));
    assert(!myy_soak_valid(384000,384000,1500,16000000,true,1,0,false,0));
    assert(!myy_soak_valid(384000,384000,1500,16000000,true,0,1,false,0));
    assert(!myy_soak_valid(384000,384000,1500,16000000,true,0,0,true,0));
    assert(!myy_soak_valid(384000,384000,0,16000000,true,0,0,false,0));
    printf("PASS DMA soak acceptance: %u checks (timer, pace, EOF, error flags)\\n",checks+5);
}
