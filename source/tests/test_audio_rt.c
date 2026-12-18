#include <assert.h>
#include <stdio.h>
#include "audio_rt.h"
int main(void){
    assert(MYY_AUDIO_CASES==(MYY_AUDIO_LONG_SOAK?10u:9u));
    assert(myy_audio_deadline(384000)==853333u);
    assert(myy_audio_deadline(48000)==6826666u);
    for(unsigned i=0;i<MYY_AUDIO_CASES;i++){
        unsigned hz=myy_audio_cases[i].rate,seconds=myy_audio_cases[i].seconds;
        uint64_t ticks=(uint64_t)seconds*MYY_I2S_REF_HZ;
        uint32_t blocks=(uint32_t)(ticks*hz/(MYY_I2S_REF_HZ*(uint64_t)MYY_I2S_FRAMES));
        assert(myy_audio_pace(hz,seconds,ticks,blocks));
        assert(myy_audio_pace(hz,seconds,ticks,blocks-3));
        assert(!myy_audio_pace(hz,seconds,ticks,blocks-4));
        assert(!myy_audio_pace(hz,seconds,ticks,blocks+4));
        assert(!myy_audio_pace(hz,seconds,ticks-1,blocks));
        assert(!myy_audio_pace(hz,seconds,ticks+1600001u,blocks));
    }
    myy_audio_time t;uint32_t now=0xffff0000u;myy_audio_time_init(&t,now);
    for(unsigned i=0;i<300000;i++){now+=16000;assert(myy_audio_time_step(&t,now)==16000);}
    assert(t.total==4800000000ull);assert(myy_audio_pace(384000,300,t.total,450000));
    myy_audio_time_init(&t,now);
    for(unsigned i=0;i<300000;i++){now+=320000;assert(myy_audio_time_step(&t,now)==320000);}
    assert(t.total==96000000000ull);
    puts("PASS audio RT timing: all rate cases, deadlines, 300s timer and CPU wrap, pace rejection");
}
