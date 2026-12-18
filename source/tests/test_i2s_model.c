#include <assert.h>
#include <stdio.h>
#include "i2s_model.h"
int main(void){
    assert((MYY_I2S_CTRL&0xfff)==2048);
    assert(((MYY_I2S_CTRL>>12)&0xfff)==2048);
    assert((MYY_I2S_CTRL>>30)==3&&MYY_I2S_N==8);
    assert((40000000ull*96)==(6*96+49)*6144000ull);
    unsigned n=0;
    for(unsigned rate=45000;rate<=48000;rate+=3000){
        for(unsigned k=2;k<=24;k++){
            uint32_t dt=(uint32_t)(((uint64_t)(k-1)*256*MYY_I2S_REF_HZ+rate/2)/rate);
            unsigned measured=myy_i2s_rate(k,256,dt);
            assert(measured>=rate-1&&measured<=rate+1);
            uint32_t a=0xfffffff0u,b=a+dt;
            assert(myy_i2s_rate(k,256,b-a)==measured);
            assert(myy_i2s_rate_ok(measured)==(rate==48000));n+=2;
        }
        for(unsigned k=2;k<=5760;k++){
            uint32_t dt=(uint32_t)(((uint64_t)(k-1)*MYY_I2S_REF_HZ+rate/2)/rate);
            unsigned measured=myy_i2s_rate(k,1,dt);
            /* Quantization of a single interval can exceed 0.2%; real probe
               uses thousands of edges, not just two. */
            assert(measured>=rate-100&&measured<=rate+100);
            if(k>=10)assert(myy_i2s_lr_ok(measured)==(rate==48000));
            n++;
        }
    }
    for(unsigned mhz=40;mhz<=400;mhz+=20){
        assert(myy_i2s_cpu_hz(mhz*120000u,MYY_I2S_WINDOW_TICKS)==mhz*1000000u);n++;
    }
    assert(myy_i2s_cpu_hz(38400000u,1920000u)==320000000u);
    assert(myy_i2s_cpu_hz(36000000u,1920000u)==300000000u);
    assert(myy_i2s_cpu_hz(36000000u,1800000u)==320000000u);
    assert((uint64_t)48000*300/320==45000);
    assert(!myy_i2s_rate(0,256,0)&&!myy_i2s_rate(1,256,10)&&!myy_i2s_cpu_hz(0,0));
    assert(myy_i2s_lr_ok(47904)&&myy_i2s_lr_ok(48096));
    assert(!myy_i2s_lr_ok(47903)&&!myy_i2s_lr_ok(48097));
    printf("PASS I2S independent XTAL model %u clock/pace cases; 45k rejected; 300/320MHz distinguished\n",n);
}
