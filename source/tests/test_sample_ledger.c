#include <assert.h>
#include <stdio.h>
#include "source_control.h"
int main(void){
    unsigned cases=0;
    for(unsigned wrap=0;wrap<2;wrap++)for(unsigned pattern=0;pattern<64;pattern++){
        myy_source_control c;myy_source_init(&c);
        uint32_t base=wrap?UINT32_MAX-15u:0u;
        c.published_blocks=c.retired_blocks=base;
        uint64_t total=0,retired=0;unsigned sizes[160];
        for(unsigned i=0;i<160;i++)sizes[i]=((i+pattern)%5==0)?0u:((i+pattern)%7==0)?17u:256u;
        for(unsigned i=0;i<160;i++){
            if(i>=MYY_PCM_POOL){assert(myy_source_retire(&c,base+i-MYY_PCM_POOL));retired+=sizes[i-MYY_PCM_POOL];}
            assert(myy_source_publish(&c,base+i,sizes[i]));total+=sizes[i];
            unsigned queued=i+1u-(i>=MYY_PCM_POOL?i+1u-MYY_PCM_POOL:0u);
            uint64_t expect=retired;
            for(unsigned j=0;j<=queued;j++){
                uint64_t got=UINT64_MAX;assert(myy_source_dma_samples(&c,c.retired_blocks+j,&got)&&got==expect);
                if(j<queued)expect+=sizes[i+1u-queued+j];cases++;
            }
            assert(!myy_source_dma_samples(&c,c.published_blocks+1u,&expect));
            assert(c.produced==total&&c.retired==retired);
        }
        while(c.retired_blocks!=c.published_blocks)assert(myy_source_retire(&c,c.retired_blocks));
        assert(c.retired==total);
    }
    myy_source_control c;myy_source_init(&c);
    assert(myy_source_publish(&c,0,17));c.tags[0]=99;uint64_t n;
    assert(!myy_source_dma_samples(&c,1,&n)&&!myy_source_retire(&c,0)&&c.account_fault);
    myy_source_init(&c);assert(!myy_source_publish(&c,0,257)&&c.account_fault);
    myy_source_init(&c);assert(!myy_source_retire(&c,0)&&c.account_fault);
    myy_source_init(&c);for(unsigned i=0;i<32;i++)assert(myy_source_publish(&c,i,256));
    assert(!myy_source_publish(&c,32,256)&&c.account_fault);
    printf("PASS %u DMA snapshot cases: wrap, partial/zero blocks, exact retirement, stale tag and overflow rejection\n",cases);
}
