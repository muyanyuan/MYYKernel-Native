#include <assert.h>
#include <stdio.h>
#include "i2s_rates.h"
#include "i2s_model.h"
int main(void){
    unsigned n=0;
    for(unsigned i=0;i<MYY_RATE_COUNT;i++){
        myy_rate_plan p=myy_rates[i]; myy_rate_div d=myy_rate_encode(p);
        assert(p.n>=2&&p.a<=511&&d.x<=511&&d.y<=511&&d.z<=511);
        unsigned a=(d.x+1)*d.z+d.y,b=d.yn1?a-d.z:d.z;
        assert(a==p.a&&b==p.b);
        uint64_t num=40000000ull*p.a,den=128ull*(p.n*p.a+p.b);
        assert(myy_rate_match((unsigned)((num+den/2)/den),p.hz,1));
        for(unsigned edges=10;edges<46;edges++){
            uint32_t ticks=(uint32_t)(((uint64_t)(edges-1)*256*16000000u+p.hz/2)/p.hz);
            assert(myy_rate_match(myy_i2s_rate(edges,256,ticks),p.hz,20));n++;
        }
        assert(!myy_rate_match(p.hz*15/16,p.hz,2));
    }
    unsigned high_checks=0;
    for(unsigned i=0;i<MYY_HIGH_COUNT;i++){
        myy_apll_plan p=myy_high_rates[i];
        myy_rate_div d=myy_rate_encode(p.rate);
        assert(d.x==0&&d.y==0&&d.z==0&&d.yn1==0);
        uint64_t vco=40000000ull*(4u*65536u+p.sdm);
        assert(vco>=350000000ull*65536u&&vco<=500000000ull*65536u);
        uint64_t target=(uint64_t)p.rate.hz*128u*p.rate.n*4u*65536u;
        uint64_t diff=vco>target?vco-target:target-vco;
        assert(diff*1000000ull<target); /* <1ppm coefficient quantization */
        assert(p.pll_hz==p.rate.hz*128u*p.rate.n);
        for(unsigned ticks=MYY_HIGH_WINDOW_TICKS;ticks<=MYY_HIGH_WINDOW_TICKS+16000u;ticks+=127u){
            unsigned edges=(unsigned)((uint64_t)p.rate.hz*ticks/16000000u);
            assert(edges+2u<32767u);
            for(int jitter=-2;jitter<=2;jitter++){
                unsigned m=myy_count_rate((unsigned)((int)edges+jitter),ticks);
                assert(myy_rate_match(m,p.rate.hz,2));
                assert(!myy_rate_match(m,p.rate.hz*15u/16u,2));high_checks+=2;
            }
        }
    }
    printf("PASS APLL coefficients, 60ms PCNT window, +/-2 edge uncertainty: %u checks; no hardware simulation\n",high_checks);
    for(uint32_t v=0;v<65536;v++){
        assert(myy_pcm_unslot(myy_pcm_slot(v,16),16)==v);n++;
    }
    uint32_t seed=1;
    for(unsigned i=0;i<100000;i++){
        seed=1664525u*seed+1013904223u;
        assert(myy_pcm_unslot(myy_pcm_slot(seed,24),24)==(seed&0xffffffu));
        assert(myy_pcm_unslot(myy_pcm_slot(seed,32),32)==seed);n+=2;
    }
    for(unsigned i=0;i<512;i+=2){
        assert(myy_pcm_pattern(i)!=myy_pcm_pattern(i+1));n++;
    }
    printf("PASS multi-rate and PCM model %u checks; 5 XTAL rates; no wire capture\n",n);
}
