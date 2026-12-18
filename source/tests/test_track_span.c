#include <assert.h>
#include <stdio.h>
#include "source_control.h"

static void check(myy_source_control *c,uint32_t completed,uint32_t generation,uint64_t frames,uint64_t total){
    uint64_t got=UINT64_MAX;myy_track_cursor track={0};
    assert(myy_source_dma_snapshot(c,completed,&got,&track));
    assert(got==total&&track.generation==generation&&track.frames==frames);
}
int main(void){
    unsigned cases=0;
    uint32_t a[MYY_STREAM_WORDS],b[MYY_STREAM_WORDS],out[MYY_STREAM_WORDS];
    for(unsigned i=0;i<MYY_STREAM_WORDS;i++){a[i]=0x80000000u+i;b[i]=0x7fffffffu-i;}
    for(unsigned na=0;na<=MYY_I2S_FRAMES;na++)
        for(unsigned nb=0;nb<=MYY_I2S_FRAMES-na;nb++){
            if(!na&&nb){assert(!myy_track_splice(out,a,na,b,nb));continue;}
            assert(myy_track_splice(out,a,na,b,nb));
            for(unsigned i=0;i<MYY_STREAM_WORDS;i++)
                assert(out[i]==(i<2u*na?a[i]:i<2u*(na+nb)?b[i-2u*na]:0u));
            cases++;
        }
    unsigned splits=0;
    for(unsigned wrap=0;wrap<2;wrap++)for(unsigned split=1;split<MYY_I2S_FRAMES;split++){
        myy_source_control c;myy_source_init(&c);
        uint32_t g=wrap?UINT32_MAX:17u,next=myy_track_next(g);
        uint32_t base=wrap?UINT32_MAX-15u:0u;
        c.published_blocks=c.retired_blocks=base;
        assert(myy_source_seed_track(&c,g));
        for(unsigned i=0;i<30;i++)assert(myy_source_publish(&c,base+i,256));
        assert(myy_source_publish_spans(&c,base+30,(myy_track_span){g,split,256-split}));
        assert(myy_source_publish(&c,base+31,256));
        check(&c,base+30,g,30u*256,30u*256);
        check(&c,base+31,next,256-split,31u*256);
        check(&c,base+32,next,512-split,32u*256);
        for(unsigned i=0;i<32;i++){
            assert(myy_source_retire(&c,base+i));
            check(&c,base+32,next,512-split,32u*256);
        }
        assert(c.retired_track.generation==next&&c.retired_track.frames==512-split);
        assert(myy_source_publish(&c,base+32,0)); /* silence doesn't switch */
        check(&c,base+33,next,512-split,32u*256);
        assert(myy_source_retire(&c,base+32));
        assert(myy_source_publish_spans(&c,base+33,(myy_track_span){myy_track_next(next),7,0}));
        check(&c,base+34,myy_track_next(next),7,32u*256+7);
        assert(myy_source_retire(&c,base+33));
        splits++;
    }
    /* Faults must reject atomically and never advance retired samples. */
    myy_source_control c;
    myy_source_init(&c);
    assert(!myy_source_seed_track(&c,0));
    assert(myy_source_publish(&c,0,256));
    assert(!myy_source_seed_track(&c,2));
    assert(!myy_source_publish_spans(&c,1,(myy_track_span){3,1,0}));
    assert(c.account_fault&&c.produced==256&&c.published_blocks==1);
    myy_source_init(&c);assert(!myy_source_publish_spans(&c,0,(myy_track_span){1,0,1}));
    myy_source_init(&c);assert(!myy_source_publish_spans(&c,0,(myy_track_span){1,255,2}));
    myy_source_init(&c);assert(!myy_source_publish_spans(&c,0,(myy_track_span){2,1,0}));
    myy_source_init(&c);assert(myy_source_publish(&c,0,17));
    c.spans[0].first_frames=18;
    uint64_t n=9;assert(!myy_source_dma_samples(&c,1,&n)&&n==9);
    assert(!myy_source_retire(&c,0)&&c.retired==0&&c.retired_blocks==0);
    myy_source_init(&c);assert(myy_source_publish(&c,0,17));
    c.spans[0].first_generation=3;
    assert(!myy_source_retire(&c,0)&&c.retired==0);
    myy_source_init(&c);c.produced=UINT64_MAX;
    assert(!myy_source_publish(&c,0,1)&&c.produced==UINT64_MAX);
    assert(!myy_track_splice(out,0,1,b,1));
    assert(!myy_track_splice(out,a,255,b,2));
    printf("PASS %u exact PCM splice cases, %u cross-generation queue/retire cases, generation and block wrap, silence, invalid spans/overflow rejected\n",cases,splits);
}
