#include <assert.h>
#include <stdio.h>
#include "dma2d_policy.h"
int main(void){
    for(unsigned w=0;w<16;w++)for(unsigned r=0;r<16;r++)for(unsigned i=0;i<16;i++){
        uint32_t a=(w<<8)|(r<<4)|i;
        assert(myy_d2_rid(a)==i);
        assert(myy_d2_response_fault(a)==(r!=0||w!=0));
        assert(myy_d2_queues_empty(a));
    }
    for(unsigned i=12;i<=25;i++){
        uint32_t a=(1u<<i)|3u;
        assert(!myy_d2_queues_empty(a));
        assert(!myy_d2_response_fault(a));
    }
    assert(!myy_d2_response_fault(0x0000000a));
    assert(!myy_d2_response_fault(0x0000000f));
    assert(!myy_d2_queues_empty(0x00480004));
    puts("PASS DMA2D AXI policy: all 4096 error-field values + 14 queue bits");
}
