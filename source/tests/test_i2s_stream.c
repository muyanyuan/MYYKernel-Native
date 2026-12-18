#include <assert.h>
#include <stdio.h>
#include "i2s_stream.h"
int main(void){
    myy_stream_ring r;myy_stream_init(&r);
    uint32_t buf[MYY_I2S_N][MYY_STREAM_WORDS];
    for(unsigned i=0;i<MYY_I2S_N;i++)for(unsigned w=0;w<MYY_STREAM_WORDS;w++)buf[i][w]=myy_stream_word(i,w);
    for(unsigned n=0;n<50000;n++){
        unsigned s=myy_stream_slot(&r);assert(s==n%MYY_I2S_N);
        assert(!myy_stream_recycle(&r,s,true));
        assert(!myy_stream_recycle(&r,(s+1)%MYY_I2S_N,false));
        assert(!myy_stream_recycle(&r,MYY_I2S_N,false));
        for(unsigned w=0;w<MYY_STREAM_WORDS;w++)assert(buf[s][w]==myy_stream_word(n,w));
        assert(myy_stream_recycle(&r,s,false));assert(r.completed==n+1);
        for(unsigned w=0;w<MYY_STREAM_WORDS;w++)buf[s][w]=myy_stream_word(n+MYY_I2S_N,w);
    }
    assert(myy_stream_count_ok(2812,MYY_STREAM_TICKS));
    assert(myy_stream_count_ok(2813,MYY_STREAM_TICKS));
    assert(!myy_stream_count_ok(2809,MYY_STREAM_TICKS));
    assert(!myy_stream_count_ok(2816,MYY_STREAM_TICKS));
    assert(!myy_stream_count_ok(2812,MYY_STREAM_TICKS-1));
    assert(!myy_stream_count_ok(2812,MYY_STREAM_TICKS+MYY_STREAM_GAP_TICKS+1));
    uint32_t start=0xffff0000u, end=start+MYY_STREAM_TICKS;
    assert(myy_stream_count_ok(2812,end-start));
    puts("PASS dynamic PCM model: 50000 recycle operations, 25600000 source words, owner/order rejection and duration/wrap");
}
